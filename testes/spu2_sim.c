/* Simulador das vozes do SPU2 (so para o PC). Codigo proprio; ver spu2_sim.h. */
#include "spu2_sim.h"
#include <string.h>

#define RAM_BYTES (2u * 1024u * 1024u)
#define NVOZES 8
#define FILA_TAM 8192u /* potencia de 2 */

typedef struct {
    int ativa;
    uint32_t atual;      /* endereco (bytes) do PROXIMO bloco a decodificar */
    uint32_t laco;       /* endereco de laco */
    uint32_t pos;        /* posicao fracionaria, 12 bits */
    uint32_t pitch;
    int16_t volL, volR;  /* 15 bits com sinal; ganho = vol/32768 (medido no console, v4a) */
    int32_t old, older;  /* historico do preditor */
    int16_t h[4];        /* ultimas 4 amostras decodificadas (h[3] = a mais nova) */
    int16_t blk[28];     /* amostras do bloco decodificado */
    unsigned idx;        /* proxima amostra de blk a consumir (28 = precisa de bloco novo) */
    int parar_apos;      /* o bloco decodificado tinha fim sem repetir: para quando acabar */
} Voz;

static uint8_t g_ram[RAM_BYTES];
static Voz g_voz[NVOZES];
static Spu2Evento g_fila[FILA_TAM];
static uint32_t g_fila_ini, g_fila_n;
static uint64_t g_tempo48; /* amostras de 48 kHz desde o liga */

void spu2sim_liga(void) {
    memset(g_ram, 0, sizeof g_ram);
    memset(g_voz, 0, sizeof g_voz);
    g_fila_ini = g_fila_n = 0;
    g_tempo48 = 0;
}

void spu2sim_envio(uint32_t endereco, const uint8_t *dados, uint32_t bytes) {
    if (endereco >= RAM_BYTES || !dados) return;
    if (bytes > RAM_BYTES - endereco) bytes = RAM_BYTES - endereco;
    memcpy(g_ram + endereco, dados, bytes);
}

void spu2sim_evento(const Spu2Evento *e) {
    if (g_fila_n >= FILA_TAM) return; /* fila cheia: descarta o novo */
    g_fila[(g_fila_ini + g_fila_n) & (FILA_TAM - 1u)] = *e;
    g_fila_n++;
}

static void aplica(const Spu2Evento *e) {
    Voz *v;
    if (e->voz >= NVOZES) return;
    v = &g_voz[e->voz];
    switch (e->tipo) {
    case SPU2_EV_KON:
        v->atual = e->extra % RAM_BYTES;
        v->atual &= ~15u;
        v->laco = v->atual;
        v->pos = 0;
        v->old = v->older = 0;
        memset(v->h, 0, sizeof v->h);
        memset(v->blk, 0, sizeof v->blk);
        v->idx = 28; /* forca decodificar o primeiro bloco */
        v->parar_apos = 0;
        v->ativa = 1;
        break;
    case SPU2_EV_KOFF:
        v->ativa = 0;
        break;
    case SPU2_EV_VOL:
        v->volL = (int16_t)e->valor;
        v->volR = (int16_t)(e->extra & 0xFFFFu);
        break;
    case SPU2_EV_PITCH:
        v->pitch = e->valor;
        break;
    default:
        break;
    }
}

/* decodifica o bloco em v->atual para v->blk e acerta o proximo endereco */
static void decodifica_bloco(Voz *v) {
    static const int pos_f[5] = {0, 60, 115, 98, 122};
    static const int neg_f[5] = {0, 0, -52, -55, -60};
    const uint8_t *b = g_ram + (v->atual & (RAM_BYTES - 1u));
    unsigned filtro = (b[0] >> 4) & 15u, shift = b[0] & 15u, flags = b[1], i;
    int32_t old = v->old, older = v->older;

    if (filtro > 4) filtro = 4;
    if (flags & 4u) v->laco = v->atual; /* inicio do laco */
    for (i = 0; i < 28; i++) {
        unsigned byte = b[2 + i / 2];
        unsigned nib = (i & 1u) ? (byte >> 4) : (byte & 15u); /* o BAIXO primeiro */
        int32_t s = ((int16_t)(nib << 12)) >> shift;
        s += (old * pos_f[filtro] + older * neg_f[filtro] + 32) >> 6;
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;
        v->blk[i] = (int16_t)s;
        older = old;
        old = s;
    }
    v->old = old;
    v->older = older;
    v->idx = 0;
    if (flags & 1u) {
        if (flags & 2u) v->atual = v->laco; /* repete */
        else { v->parar_apos = 1; v->atual = (v->atual + 16u) % RAM_BYTES; }
    } else {
        v->atual = (v->atual + 16u) % RAM_BYTES;
    }
}

/* consome a proxima amostra decodificada (desativa a voz se acabou) */
static void consome(Voz *v) {
    if (v->idx >= 28) {
        if (v->parar_apos) { v->ativa = 0; return; }
        decodifica_bloco(v);
    }
    v->h[0] = v->h[1]; v->h[1] = v->h[2]; v->h[2] = v->h[3];
    v->h[3] = v->blk[v->idx++];
}

void spu2sim_gera(int16_t *estereo, unsigned n) {
    unsigned k, i;
    for (k = 0; k < n; k++) {
        int32_t l = 0, r = 0;
        /* relogio de 32 kHz derivado: floor(t48*2/3) em 32 bits (da a volta como o campo tempo) */
        uint32_t t32 = (uint32_t)((g_tempo48 * 2u) / 3u);
        while (g_fila_n) {
            const Spu2Evento *e = &g_fila[g_fila_ini];
            if ((int32_t)(t32 - e->tempo) < 0) break; /* ainda nao chegou */
            aplica(e);
            g_fila_ini = (g_fila_ini + 1u) & (FILA_TAM - 1u);
            g_fila_n--;
        }
        for (i = 0; i < NVOZES; i++) {
            Voz *v = &g_voz[i];
            int32_t a, b, s;
            if (!v->ativa) continue;
            v->pos += v->pitch;
            while (v->pos >= 0x1000u && v->ativa) {
                v->pos -= 0x1000u;
                consome(v);
            }
            if (!v->ativa) continue;
            /* interpolacao linear entre as duas ultimas (o SPU2 real usa gaussiana de 4 pontos) */
            a = v->h[2]; b = v->h[3];
            s = a + (((b - a) * (int32_t)(v->pos & 0xFFFu)) >> 12);
            l += (s * v->volL) >> 15;
            r += (s * v->volR) >> 15;
        }
        if (l > 32767) l = 32767;
        if (l < -32768) l = -32768;
        if (r > 32767) r = 32767;
        if (r < -32768) r = -32768;
        estereo[2u * k] = (int16_t)l;
        estereo[2u * k + 1u] = (int16_t)r;
        g_tempo48++;
    }
}
