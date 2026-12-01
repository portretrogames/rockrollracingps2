/* spu2_som.c - v4a: o som do SNES nas vozes do SPU2 (veja spu2_som.h). */
#include <string.h>
#ifdef RNRR_EVENTOS_ARQ
#include <stdio.h>
#include <stdlib.h>
#endif
#include "spu2_som.h"
#include "brr_adpcm.h"

Spu2Stats spu2_stats;

/* ---- paginas da ARAM escritas ha pouco (a amostra que o SPC700 escreve enquanto toca) ---- */
#define JANELA_ESCRITA 1100u   /* ~2 quadros de amostras de 32 kHz */
uint32_t spu2_agora;               /* v4h: globais (a escrita na ARAM e em linha no spu2_som.h) */
uint32_t spu2_pagina_escrita[256];
uint8_t spu2_pagina_ja[256];
#define g_agora spu2_agora
#define g_pagina_escrita spu2_pagina_escrita
#define g_pagina_ja spu2_pagina_ja

void spu2_som_tempo(uint32_t agora) { g_agora = agora; }
uint32_t spu2_som_agora(void) { return g_agora; }
/* v4h: spu2_som_aram_escrita em linha (spu2_som.h) */
static int pagina_recente(unsigned p) {
    return g_pagina_ja[p] && (uint32_t)(g_agora - g_pagina_escrita[p]) < JANELA_ESCRITA;
}

/* ---- amostras convertidas (cache por inicio, laco e conteudo) ---- */
#define MAX_AMOSTRAS 160u
typedef struct {
    uint16_t inicio, laco;
    uint32_t hash, bytes_brr;
    uint32_t endereco;   /* na RAM do SPU2 */
    uint8_t usado;
} Amostra;
static Amostra g_amostras[MAX_AMOSTRAS];
static unsigned g_n_amostras;
static uint32_t g_ram_livre = SPU2_RAM_INICIO;

/* dados convertidos esperando o envio ao IOP (a camada do PS2 manda no mesmo passo) */
#define STAGING_BYTES (256u * 1024u)
#define MAX_ENVIOS 64u
static uint8_t g_staging[STAGING_BYTES] __attribute__((aligned(64)));
static uint32_t g_staging_usado;
static Spu2Envio g_envios[MAX_ENVIOS];
static unsigned g_n_envios;
static uint8_t g_envios_lidos;   /* a camada ja leu: o staging pode ser reusado */

/* ---- fila de eventos ---- */
#define MAX_EVENTOS SPU2_MAX_EVENTOS
static Spu2Evento g_eventos[MAX_EVENTOS];
static unsigned g_ev_le, g_ev_n;

/* volume e pitch ja mandados por voz (para mandar so o que mudou) */
static int32_t g_vol_l[8], g_vol_r[8];
static int32_t g_pitch[8];
static uint8_t g_tocando;   /* vozes que tocam no SPU2 */
static int g_ativo;         /* o IOP ligou as vozes (sem ele, todas ficam no EE) */
void spu2_som_ativa(int ligado) { g_ativo = ligado; }

void spu2_som_liga(void) {
    memset(&spu2_stats, 0, sizeof(spu2_stats));
    memset(g_pagina_escrita, 0, sizeof(g_pagina_escrita));
    memset(g_pagina_ja, 0, sizeof(g_pagina_ja));
    memset(g_amostras, 0, sizeof(g_amostras));
    g_n_amostras = 0; g_ram_livre = SPU2_RAM_INICIO;
    g_staging_usado = 0; g_n_envios = 0; g_envios_lidos = 0;
    g_ev_le = g_ev_n = 0;
    g_tocando = 0;   /* g_ativo fica: e do IOP, nao do SNES */
    for (unsigned i = 0; i < 8u; i++) g_vol_l[i] = g_vol_r[i] = g_pitch[i] = -0x10000;
    g_agora = 0;
}

static void poe_evento(uint32_t tempo, uint8_t tipo, unsigned voz, uint16_t valor, uint32_t extra) {
    if (g_ev_n >= MAX_EVENTOS) { spu2_stats.descartados++; return; }
    Spu2Evento *e = &g_eventos[(g_ev_le + g_ev_n) & (MAX_EVENTOS - 1u)];
    e->tempo = tempo; e->tipo = tipo; e->voz = (uint8_t)voz; e->valor = valor; e->extra = extra;
    g_ev_n++;
    spu2_stats.eventos++;
#ifndef _EE
#ifdef RNRR_EVENTOS_ARQ
    {   /* diagnostico (PC): RNRR_EV=arquivo grava os eventos em texto */
        static FILE *f; static int aberto;
        if (!aberto) { const char *n = getenv("RNRR_EV"); aberto = 1; if (n && *n && !(f = fopen(n, "w"))) fprintf(stderr, "RNRR_EV: nao abriu %s\n", n); }
        if (f && fprintf(f, "%u %u %u %u %u\n", (unsigned)tempo, (unsigned)tipo, (unsigned)voz, (unsigned)valor, (unsigned)extra) < 0) {
            fprintf(stderr, "RNRR_EV: falha ao gravar; captura desligada\n"); fclose(f); f = 0;
        }
    }
#endif
#endif
}

/* le a amostra BRR do inicio ate o bloco com o bit de fim: tamanho em bytes e um hash do conteudo */
static int mede_brr(const uint8_t *aram, uint16_t inicio, uint16_t laco, uint32_t *bytes, uint32_t *hash) {
    uint32_t h = 2166136261u ^ laco;
    uint16_t a = inicio;
    for (uint32_t n = 0; n < 65536u / 9u; n++) {
        for (unsigned i = 0; i < 9u; i++) { h ^= aram[(uint16_t)(a + i)]; h *= 16777619u; }
        if (aram[a] & 1u) { *bytes = (n + 1u) * 9u; *hash = h; return 0; }
        a = (uint16_t)(a + 9u);
    }
    return -1;   /* sem bloco de fim: nao e uma amostra */
}

static int amostra_escrita_agora(uint16_t inicio, uint32_t bytes) {
    /* paginas de inicio ate o fim, dando a volta em 0xFFFF como o leitor BRR */
    const uint32_t paginas = ((uint32_t)(inicio & 0xffu) + bytes + 0xffu) >> 8;
    for (uint32_t k = 0; k < paginas && k < 256u; k++)
        if (pagina_recente(((inicio >> 8) + k) & 0xffu)) return 1;
    return 0;
}

static void esvazia_staging_se_lido(void) {
    if (g_envios_lidos && g_n_envios == 0) { g_staging_usado = 0; g_envios_lidos = 0; }
}

/* converte e reserva a amostra; devolve o endereco na RAM do SPU2 ou 0 (erro) */
static uint32_t prepara_amostra(const uint8_t *aram, uint16_t inicio, uint16_t laco, uint32_t bytes_brr, uint32_t hash) {
    for (unsigned i = 0; i < g_n_amostras; i++) {
        Amostra *s = &g_amostras[i];
        if (s->usado && s->inicio == inicio && s->laco == laco && s->hash == hash && s->bytes_brr == bytes_brr)
            return s->endereco;
    }
    esvazia_staging_se_lido();
    BrrAdpcmInfo info;
    uint8_t *destino = g_staging + g_staging_usado;
    const uint32_t livre_staging = STAGING_BYTES - g_staging_usado;
    if (brr_para_adpcm(aram, inicio, laco, destino, livre_staging, 28u * 256u, &info) < 0) {
        spu2_stats.erros++;
        return 0;
    }
    const uint32_t tam = (info.bytes + 63u) & ~63u;
    if (tam > livre_staging || g_n_envios >= MAX_ENVIOS) { spu2_stats.erros++; return 0; }
    if (tam != info.bytes) memset(destino + info.bytes, 0, tam - info.bytes);
    if (g_ram_livre + tam > SPU2_RAM_FIM || g_n_amostras >= MAX_AMOSTRAS) {
        /* RAM do SPU2 cheia (1,25 MB; a demonstracao inteira usa 55 KB): a amostra nova fica no
         * DSP do EE. Reaproveitar a RAM sobrescreveria por DMA, na hora, amostras que vozes ainda
         * tocam (o KOFF delas so chegaria depois). */
        spu2_stats.ram_cheia++;
        return 0;
    }
    Amostra *s = &g_amostras[g_n_amostras++];
    s->inicio = inicio; s->laco = laco; s->hash = hash; s->bytes_brr = bytes_brr;
    s->endereco = g_ram_livre; s->usado = 1u;
    g_ram_livre += tam;
    g_envios[g_n_envios].endereco = s->endereco;
    g_envios[g_n_envios].dados = destino;
    g_envios[g_n_envios].bytes = tam;
    g_n_envios++;
    g_staging_usado += tam;
    spu2_stats.amostras++;
    spu2_stats.bytes_adpcm += tam;
    return s->endereco;
}

int spu2_som_key_on(uint32_t tempo, unsigned voz, const uint8_t *aram, uint16_t inicio, uint16_t laco) {
    uint32_t bytes = 0, hash = 0, endereco = 0;
    voz &= 7u;
    if (g_ativo && mede_brr(aram, inicio, laco, &bytes, &hash) == 0 && !amostra_escrita_agora(inicio, bytes))
        endereco = prepara_amostra(aram, inicio, laco, bytes, hash);
    if (!endereco) {
        /* fica no DSP do EE: se a voz tocava no SPU2, para la */
        if (g_tocando & (1u << voz)) spu2_som_key_off(tempo, voz);
        spu2_stats.key_ons_ee++;
        return 0;
    }
    g_tocando |= (uint8_t)(1u << voz);
    g_vol_l[voz] = g_vol_r[voz] = g_pitch[voz] = -0x10000;   /* o volume e o pitch vao de novo */
    poe_evento(tempo, SPU2_EV_KON, voz, 0u, endereco);
    spu2_stats.key_ons_spu2++;
    return 1;
}

void spu2_som_key_off(uint32_t tempo, unsigned voz) {
    voz &= 7u;
    if (!(g_tocando & (1u << voz))) return;
    g_tocando &= (uint8_t)~(1u << voz);
    poe_evento(tempo, SPU2_EV_KOFF, voz, 0u, 0u);
}

void spu2_som_volume(uint32_t tempo, unsigned voz, int16_t esquerdo, int16_t direito) {
    voz &= 7u;
    if (esquerdo == g_vol_l[voz] && direito == g_vol_r[voz]) return;
    g_vol_l[voz] = esquerdo; g_vol_r[voz] = direito;
    {
        const uint32_t a = (uint32_t)(esquerdo < 0 ? -esquerdo : esquerdo), b = (uint32_t)(direito < 0 ? -direito : direito);
        const uint32_t mx = a > b ? a : b;
        if (mx > spu2_stats.vol_max) spu2_stats.vol_max = mx;
        spu2_stats.vol_hist[(mx >> 11) & 7u]++;
    }
    poe_evento(tempo, SPU2_EV_VOL, voz, (uint16_t)esquerdo, (uint32_t)(uint16_t)direito);
}

void spu2_som_pitch(uint32_t tempo, unsigned voz, uint16_t pitch_snes) {
    /* SNES: 0x1000 = 32 kHz; SPU2: 0x1000 = 48 kHz */
    const int32_t p = (int32_t)(((uint32_t)pitch_snes * 2u + 1u) / 3u);
    voz &= 7u;
    if (p == g_pitch[voz]) return;
    g_pitch[voz] = p;
    poe_evento(tempo, SPU2_EV_PITCH, voz, (uint16_t)p, 0u);
}

unsigned spu2_som_envios(Spu2Envio *saida, unsigned max) {
    unsigned n = g_n_envios < max ? g_n_envios : max;
    memcpy(saida, g_envios, n * sizeof(*saida));
    if (n < g_n_envios) memmove(g_envios, g_envios + n, (g_n_envios - n) * sizeof(*g_envios));
    g_n_envios -= n;
    g_envios_lidos = 1u;
    return n;
}

unsigned spu2_som_eventos(Spu2Evento *saida, unsigned max) {
    unsigned n = 0;
    /* tudo de uma vez (max >= MAX_EVENTOS): a ordem por tempo vale para o lote inteiro */
    while (n < max && g_ev_n) {
        saida[n++] = g_eventos[g_ev_le];
        g_ev_le = (g_ev_le + 1u) & (MAX_EVENTOS - 1u);
        g_ev_n--;
    }
    /* no lote por voz do DSP (uma voz por vez, todas as amostras) os eventos saem fora da ordem
     * do tempo entre vozes: ordena (insercao, estavel: a ordem de cada voz fica) */
    for (unsigned i = 1; i < n; i++) {
        const Spu2Evento e = saida[i];
        unsigned j = i;
        while (j > 0 && (int32_t)(saida[j - 1].tempo - e.tempo) > 0) { saida[j] = saida[j - 1]; j--; }
        saida[j] = e;
    }
#ifndef _EE
    {   /* v4h: resumo dos eventos (so no PC: conferencia). v4j: na ordem em que saem (por tempo), nao
         * na ordem em que o lote por voz os poe na fila (que muda com o tamanho dos lotes) */
        unsigned q;
        for (q = 0; q < n; q++) {
            const uint32_t k[5] = {saida[q].tempo, saida[q].tipo, (uint32_t)saida[q].voz, saida[q].valor, saida[q].extra};
            uint32_t h = spu2_stats.hash ? spu2_stats.hash : 2166136261u;
            unsigned i, b;
            for (i = 0; i < 5u; i++) for (b = 0; b < 4u; b++) { h ^= (k[i] >> (8u * b)) & 0xffu; h *= 16777619u; }
            spu2_stats.hash = h;
        }
    }
#endif
    return n;
}
