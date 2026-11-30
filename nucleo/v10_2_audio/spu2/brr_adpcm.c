/*
 * brr_adpcm.c - conversor BRR (SNES) -> ADPCM do SPU2 (PS2). Codigo proprio.
 * Ver brr_adpcm.h para o formato e o contrato das funcoes.
 */
#include "brr_adpcm.h"

#include <stddef.h>

/* 64 KB / 9 bytes = 7281 blocos inteiros cabem na ARAM */
#define BRR_BLOCOS_MAX 7281u

/* coeficientes do SPU2 (filtros 0..4) */
static const int32_t k_pos[5] = { 0, 60, 115, 98, 122 };
static const int32_t k_neg[5] = { 0, 0, -52, -55, -60 };

static int32_t clamp16(int32_t x) {
    if (x > 32767) return 32767;
    if (x < -32768) return -32768;
    return x;
}

/* ------------------------------------------------------------------ */
/* Decodificador BRR em fluxo (mesma aritmetica do dsp_rapido.c)        */
/* ------------------------------------------------------------------ */
typedef struct {
    const uint8_t *aram;
    uint16_t addr;      /* endereco do proximo bloco */
    uint16_t laco;
    int32_t  p1, p2;    /* saidas anteriores >> 1 (prev1, prev2 do DSP) */
    int16_t  buf[16];   /* amostras do bloco atual (clamp16(s)*2) */
    uint8_t  pos;       /* proxima amostra de buf; 16 = precisa de bloco novo */
    uint8_t  fim;       /* 1 = amostra terminou sem laco */
} BrrFluxo;

static void fluxo_ini(BrrFluxo *f, const uint8_t *aram, uint16_t inicio, uint16_t laco) {
    f->aram = aram;
    f->addr = inicio;
    f->laco = laco;
    f->p1 = 0;
    f->p2 = 0;
    f->pos = 16u;
    f->fim = 0u;
}

static void fluxo_bloco(BrrFluxo *f) {
    uint8_t h = f->aram[f->addr];
    unsigned shift = (unsigned)(h >> 4);
    unsigned filtro = (unsigned)(h & 0x0cu);
    int32_t p1 = f->p1, p2 = f->p2;
    unsigned i;
    for (i = 0u; i < 16u; ++i) {
        uint8_t byte = f->aram[(uint16_t)(f->addr + 1u + (i >> 1))];
        int32_t n = (int32_t)((i & 1u) ? (byte & 0x0fu) : (byte >> 4));
        int32_t s;
        int32_t c;
        if (n >= 8) n -= 16;
        s = (n * (int32_t)(1u << shift)) >> 1;
        if (shift >= 13u) s = s < 0 ? -0x800 : 0;
        switch (filtro) {
            case 0x00u: break;
            case 0x04u: s += p1 + ((-p1) >> 4); break;
            case 0x08u: s += (p1 * 2) + ((-((p1 * 2) + p1)) >> 5) - p2 + (p2 >> 4); break;
            default:    s += (p1 * 2) + ((-(p1 + (p1 * 4) + (p1 * 8))) >> 6) - p2 + (((p2 * 2) + p2) >> 4); break;
        }
        c = clamp16(s);
        f->buf[i] = (int16_t)(c * 2); /* 15 bits uteis vezes 2 (pode dar a volta, como no original) */
        p2 = p1;
        p1 = (int32_t)f->buf[i] >> 1;
    }
    f->p1 = p1;
    f->p2 = p2;
    if (h & 1u) {
        if (h & 2u) f->addr = f->laco;
        else f->fim = 1u;
    } else {
        f->addr = (uint16_t)(f->addr + 9u);
    }
}

static int32_t fluxo_amostra(BrrFluxo *f) {
    if (f->pos >= 16u) {
        if (f->fim) return 0;
        fluxo_bloco(f);
        f->pos = 0u;
    }
    return (int32_t)f->buf[f->pos++];
}

int brr_decodifica(const uint8_t aram[65536], uint16_t inicio, uint16_t laco,
                   int16_t *saida, uint32_t n_amostras) {
    BrrFluxo f;
    uint32_t i;
    fluxo_ini(&f, aram, inicio, laco);
    for (i = 0u; i < n_amostras; ++i) saida[i] = (int16_t)fluxo_amostra(&f);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Decodificador ADPCM do SPU2                                          */
/* ------------------------------------------------------------------ */
void adpcm_decodifica(const uint8_t *adpcm, uint32_t n_blocos, int16_t *saida) {
    int32_t old = 0, older = 0;
    uint32_t b, i;
    for (b = 0u; b < n_blocos; ++b) {
        const uint8_t *blk = adpcm + (size_t)b * 16u;
        unsigned f = (unsigned)(blk[0] >> 4);
        unsigned sh = (unsigned)(blk[0] & 15u);
        if (f > 4u) f = 4u;
        for (i = 0u; i < 28u; ++i) {
            uint8_t byte = blk[2u + (i >> 1)];
            int32_t n = (int32_t)((i & 1u) ? (byte >> 4) : (byte & 0x0fu)); /* nibble baixo primeiro */
            int32_t s;
            if (n >= 8) n -= 16;
            s = (n * 4096) >> sh;
            s += (old * k_pos[f] + older * k_neg[f] + 32) >> 6;
            s = clamp16(s);
            older = old;
            old = s;
            saida[(size_t)b * 28u + i] = (int16_t)s;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Codificador de um bloco ADPCM (busca completa 5 filtros x 13 shifts)  */
/* ------------------------------------------------------------------ */
/*
 * x: 28 amostras alvo. old/older: reconstrucao do PROPRIO codificador (entram e
 * saem atualizados). blk: 16 bytes de saida (o byte de flags fica em zero).
 */
static void codifica_bloco(const int32_t x[28], int32_t *old, int32_t *older, uint8_t *blk) {
    uint64_t melhor = 0u;
    int tem = 0;
    int mf = 0, ms = 12;
    int f, sh;
    int32_t o, oo;
    unsigned i;

    for (f = 0; f < 5; ++f) {
        for (sh = 12; sh >= 0; --sh) {
            int32_t passo = (int32_t)(1u << (12 - sh));
            int32_t meio = passo >> 1;
            int desl = 12 - sh;
            uint64_t err = 0u;
            o = *old;
            oo = *older;
            for (i = 0u; i < 28u; ++i) {
                int32_t pred = (o * k_pos[f] + oo * k_neg[f] + 32) >> 6;
                int32_t d = x[i] - pred;
                int32_t n = (d + meio) >> desl; /* arredonda para o mais proximo */
                int32_t rec, e;
                if (n > 7) n = 7;
                if (n < -8) n = -8;
                rec = clamp16(pred + n * passo);
                e = x[i] - rec;
                err += (uint64_t)((int64_t)e * (int64_t)e);
                oo = o;
                o = rec;
                if (tem && err >= melhor) break; /* ja perdeu: desiste */
            }
            if (i == 28u && (!tem || err < melhor)) {
                melhor = err;
                tem = 1;
                mf = f;
                ms = sh;
            }
        }
    }

    /* refaz com o melhor par e grava os nibbles */
    {
        int32_t passo = (int32_t)(1u << (12 - ms));
        int32_t meio = passo >> 1;
        int desl = 12 - ms;
        o = *old;
        oo = *older;
        blk[0] = (uint8_t)((mf << 4) | ms);
        blk[1] = 0u;
        for (i = 0u; i < 14u; ++i) blk[2u + i] = 0u;
        for (i = 0u; i < 28u; ++i) {
            int32_t pred = (o * k_pos[mf] + oo * k_neg[mf] + 32) >> 6;
            int32_t d = x[i] - pred;
            int32_t n = (d + meio) >> desl;
            int32_t rec;
            if (n > 7) n = 7;
            if (n < -8) n = -8;
            rec = clamp16(pred + n * passo);
            blk[2u + (i >> 1)] |= (uint8_t)((i & 1u) ? ((n & 15) << 4) : (n & 15));
            oo = o;
            o = rec;
        }
        *old = o;
        *older = oo;
    }
}

/* ------------------------------------------------------------------ */
/* Conversao completa                                                   */
/* ------------------------------------------------------------------ */
static uint32_t mdc(uint32_t a, uint32_t b) {
    while (b) { uint32_t t = a % b; a = b; b = t; }
    return a;
}

int brr_para_adpcm(const uint8_t aram[65536], uint16_t inicio, uint16_t laco,
                   uint8_t *saida, uint32_t capacidade,
                   uint32_t max_amostras_laco, BrrAdpcmInfo *info) {
    uint32_t blocos = 0u, idx_laco = 0xFFFFFFFFu, n;
    int tem_laco = 0, aprox = 0;
    uint16_t a = inicio;
    uint32_t I = 0u, L = 0u, P = 0u, Lt = 0u, total, nb, b;
    BrrFluxo fl;
    int32_t old = 0, older = 0;

    if (max_amostras_laco == 0u) max_amostras_laco = BRR_ADPCM_LACO_MAX_PADRAO;
    if (max_amostras_laco < 28u) max_amostras_laco = 28u;

    /* 1) varre os blocos BRR ate o primeiro com o bit fim */
    for (n = 0u; n < BRR_BLOCOS_MAX; ++n) {
        uint8_t h;
        if (a == laco && idx_laco == 0xFFFFFFFFu) idx_laco = n;
        h = aram[a];
        if (h & 1u) {
            blocos = n + 1u;
            tem_laco = (h & 2u) != 0u;
            break;
        }
        a = (uint16_t)(a + 9u);
    }
    if (blocos == 0u) return -2;
    if (tem_laco && idx_laco >= blocos) return -3;

    /* 2) tamanhos em amostras */
    if (tem_laco) {
        I = idx_laco * 16u;
        L = (blocos - idx_laco) * 16u;
        P = (I + 27u) / 28u * 28u; /* menor multiplo de 28 >= I */
        {
            uint32_t g = mdc(L, 28u);
            uint64_t mmc = (uint64_t)(L / g) * 28u;
            if (mmc <= max_amostras_laco) {
                Lt = (uint32_t)mmc;
            } else if (L > max_amostras_laco) {
                Lt = max_amostras_laco / 28u * 28u;
                aprox = 1;
            } else {
                /* escolhe k*L cujo arredondamento para multiplo de 28 tem o menor erro relativo */
                uint32_t k, melhor_delta = 0u, melhor_lt = 0u;
                for (k = 1u; k * L <= max_amostras_laco; ++k) {
                    uint32_t kl = k * L;
                    uint32_t r = (kl + 14u) / 28u;
                    uint32_t lt, delta;
                    if (r == 0u) r = 1u;
                    if (r * 28u > max_amostras_laco && r > 1u) --r;
                    lt = r * 28u;
                    delta = kl > lt ? kl - lt : lt - kl;
                    if (melhor_lt == 0u ||
                        (uint64_t)delta * melhor_lt < (uint64_t)melhor_delta * lt) {
                        melhor_delta = delta;
                        melhor_lt = lt;
                    }
                }
                Lt = melhor_lt;
                aprox = 1;
            }
        }
        total = P + Lt;
    } else {
        total = blocos * 16u;
    }
    nb = (total + 27u) / 28u;
    if (nb * 16u > capacidade) return -1;

    /* 3) codifica em fluxo: 28 amostras BRR por bloco ADPCM */
    fluxo_ini(&fl, aram, inicio, laco);
    for (b = 0u; b < nb; ++b) {
        int32_t x[28];
        uint8_t *blk = saida + (size_t)b * 16u;
        unsigned i;
        for (i = 0u; i < 28u; ++i) x[i] = fluxo_amostra(&fl);
        codifica_bloco(x, &old, &older, blk);
        if (tem_laco) {
            if (b == P / 28u) blk[1] |= 0x04u;   /* inicio do laco */
            if (b == nb - 1u) blk[1] |= 0x03u;   /* fim + repetir */
        } else if (b == nb - 1u) {
            blk[1] |= 0x01u;                     /* so fim */
        }
    }

    if (info) {
        info->bytes = nb * 16u;
        info->amostras = nb * 28u;
        info->laco_bloco = tem_laco ? P / 28u : BRR_ADPCM_LACO_NENHUM;
        info->tem_laco = (uint8_t)tem_laco;
        info->laco_aproximado = (uint8_t)aprox;
        info->blocos_brr = (uint16_t)blocos;
    }
    return 0;
}
