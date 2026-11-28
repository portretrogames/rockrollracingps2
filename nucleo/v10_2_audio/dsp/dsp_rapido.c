/* PS2: DSP do SNES "rapido": uma amostra inteira por chamada, voz por voz.
 *
 * De onde vem: as contas (gaussiana, BRR, envelope, contador, ruido, eco/FIR, mistura, clamps)
 * sao copiadas de project_static_dsp.c (base de Junior-Jones, licenca zlib).
 *
 * O que difere do pipeline da referencia (32 fases por amostra, variaveis compartilhadas):
 *  - cada voz e calculada inteira (endereco, pitch, gaussiana, envelope, BRR, saida L e R,
 *    ENDX/OUTX/ENVX) numa unica funcao; os registradores $x8/$x9/$7C sao escritos direto;
 *  - a ordem das vozes e 1..7, depois eco/mistura, depois a voz 0 (a voz 0 da referencia
 *    termina no fim da amostra e so entra na mistura da amostra seguinte): mantida de
 *    proposito, assim o PMON, o contador do envelope e a mistura ficam como na referencia;
 *  - sem a contabilidade da prova (known, contadores, paradas); a ARAM e toda conhecida;
 *  - FIFO cheia descarta o quadro mais novo (a referencia parava com erro).
 */
#include <string.h>
#include "dsp_rapido.h"
#include "gaussian_table_v10_32.inc"
#include "perfil.h"

static int16_t clamp16(int32_t x) {
    if (x > INT16_MAX) return INT16_MAX;
    if (x < INT16_MIN) return INT16_MIN;
    return (int16_t)x;
}
static int16_t even16(int32_t x) { return (int16_t)(clamp16(x) & (int16_t)~1); }

/* ---- contador do envelope: periodo = 2^k * m (m = 1, 3 ou 5); taxa 0 nunca dispara ---- */
static const uint8_t k_[32] = {0,11,9,8,10,8,7,9,7,6,8,6,5,7,5,4,6,4,3,5,3,2,4,2,1,3,1,0,2,0,1,0};
static const uint8_t m_[32] = {0,1,3,5,1,3,5,1,3,5,1,3,5,1,3,5,1,3,5,1,3,5,1,3,5,1,3,5,1,3,1,1};
static const uint16_t o_[32] = {
    1u,0u,1040u,536u,0u,1040u,536u,0u,1040u,536u,0u,1040u,536u,0u,1040u,536u,
    0u,1040u,536u,0u,1040u,536u,0u,1040u,536u,0u,1040u,536u,0u,1040u,0u,0u
};
static int confere_contador(const DspRapido *d, unsigned taxa) {
    unsigned x, k;
    taxa &= 31u;
    if (!taxa) return 0;
    x = (unsigned)d->contador + o_[taxa];
    k = k_[taxa];
    if (x & ((1u << k) - 1u)) return 0;
    x >>= k;
    return m_[taxa] == 1u ? 1 : m_[taxa] == 3u ? (x % 3u) == 0u : (x % 5u) == 0u;
}

static int16_t gaussiana4(const int16_t *buf, uint8_t pos, uint32_t interp) {
    uint8_t off = (uint8_t)((interp >> 4u) & 0xffu);
    /* pos < 12 e interp <= 0x7fff: pos + (interp >> 12) < 19 */
    unsigned s0 = (unsigned)pos + (unsigned)(interp >> 12u), s1, s2, s3;
    int32_t out;
    if (s0 >= 12u) s0 -= 12u;
    s1 = s0 + 1u; if (s1 >= 12u) s1 -= 12u;
    s2 = s1 + 1u; if (s2 >= 12u) s2 -= 12u;
    s3 = s2 + 1u; if (s3 >= 12u) s3 -= 12u;
    out = ((int32_t)js_v10_32_gaussian_table[255u - off] * buf[s0]) >> 11;
    out += ((int32_t)js_v10_32_gaussian_table[511u - off] * buf[s1]) >> 11;
    out += ((int32_t)js_v10_32_gaussian_table[256u + off] * buf[s2]) >> 11;
    out = (int16_t)out;
    out += ((int32_t)js_v10_32_gaussian_table[off] * buf[s3]) >> 11;
    return even16(out);
}

/* decodifica 4 amostras BRR (um meio bloco): data = byte em brr_endereco+brr_offset */
static void decodifica_brr(DsprVoz *v, uint8_t header, uint8_t data, uint8_t next) {
    int16_t n[4];
    int32_t prev1, prev2;
    unsigned i, shift = header >> 4u, filter = header & 0x0cu;
    n[0] = (int16_t)((int16_t)((uint16_t)(data & 0xf0u) << 8u) >> 12u);
    n[1] = (int16_t)((int16_t)((uint16_t)(data & 0x0fu) << 12u) >> 12u);
    n[2] = (int16_t)((int16_t)((uint16_t)(next & 0xf0u) << 8u) >> 12u);
    n[3] = (int16_t)((int16_t)((uint16_t)(next & 0x0fu) << 12u) >> 12u);
    prev1 = v->buffer[v->buffer_pos ? (unsigned)v->buffer_pos - 1u : 11u] >> 1;
    prev2 = v->buffer[v->buffer_pos > 1u ? (unsigned)v->buffer_pos - 2u : 10u] >> 1;
    for (i = 0u; i < 4u; ++i) {
        int32_t s = ((int32_t)n[i] << shift) >> 1;
        if (shift >= 13u) s = s < 0 ? -0x800 : 0;
        switch (filter) {
            case 0x00u: break;
            case 0x04u: s += prev1 + ((-prev1) >> 4); break;
            case 0x08u: s += (prev1 << 1) + ((-((prev1 << 1) + prev1)) >> 5) - prev2 + (prev2 >> 4); break;
            default: s += (prev1 << 1) + ((-(prev1 + (prev1 << 2) + (prev1 << 3))) >> 6) - prev2 + (((prev2 << 1) + prev2) >> 4); break;
        }
        v->buffer[(unsigned)v->buffer_pos + i] = (int16_t)(clamp16(s) * 2);
        prev2 = prev1;
        prev1 = v->buffer[(unsigned)v->buffer_pos + i] >> 1;
    }
    v->buffer_pos = v->buffer_pos <= 4u ? (uint8_t)(v->buffer_pos + 4u) : 0u;
}

/* envelope: adsr1 = registrador $x5; r = registradores da voz ($x0..$xF) */
static void processa_envelope(const DspRapido *d, DsprVoz *v, const uint8_t *r, uint8_t adsr1) {
    int32_t env = v->envelope;
    unsigned rate = 0u;
    uint8_t sustain;
    if (v->modo == 0u) { /* release */
        env -= 8;
        v->envelope = env < 0 ? 0 : env;
        return;
    }
    if (adsr1 & 0x80u) {
        uint8_t adsr2 = r[6];
        sustain = adsr2;
        if (v->modo == 1u) { /* attack */
            if ((adsr1 & 0x0fu) == 0x0fu) { rate = 31u; env += 1024; }
            else { rate = ((unsigned)(adsr1 & 0x0fu) << 1u) | 1u; env += 32; }
        } else if (v->modo == 2u) { /* decay */
            env -= ((env - 1) >> 8) + 1;
            rate = ((unsigned)(adsr1 >> 3u) & 0x0eu) | 0x10u;
        } else {
            env -= ((env - 1) >> 8) + 1;
            rate = adsr2 & 0x1fu;
        }
    } else {
        uint8_t gain = r[7];
        sustain = gain;
        if (gain & 0x80u) {
            rate = gain & 0x1fu;
            switch (gain & 0x60u) {
                case 0x00u: env -= 32; break;
                case 0x20u: env -= ((env - 1) >> 8) + 1; break;
                case 0x40u: env += 32; break;
                default: env += ((uint16_t)v->envelope_anterior < 0x600u) ? 32 : 8; break;
            }
        } else {
            env = (uint16_t)gain << 4u;
            rate = 31u;
        }
    }
    if (v->modo == 2u && (env >> 8) == (sustain >> 5u)) v->modo = 3u;
    v->envelope_anterior = env;
    if (env < 0 || env > 0x7ff) {
        env = env < 0 ? 0 : 0x7ff;
        if (v->modo == 1u) v->modo = 2u;
    }
    if (confere_contador(d, rate)) v->envelope = env;
}

/* uma voz inteira, uma amostra (fases step1..step9 da referencia) */
/* v3q: em linha no laco do dspr_amostra (um so lugar chama) */
static inline __attribute__((always_inline)) void calcula_voz(DspRapido *d, unsigned i) {
    DsprVoz *v = &d->voz[i];
    const uint8_t *aram = d->aram;
    uint8_t *r = d->regs + (i << 4u);
    uint8_t bit = (uint8_t)(1u << i);
    uint8_t header, data = 0u, data_lido = 0u, adsr1, looped = 0u;
    uint16_t a, prox_end, pitch;
    int32_t out, x;

    /* endereco no diretorio: entrada 0 = inicio, entrada 1 (+2) = loop. O endereco seguinte
     * e o byte de dados so sao lidos onde sao usados (key-on, fim de bloco com loop, BRR):
     * a ARAM nao muda dentro desta funcao, entao o resultado e o mesmo, com menos acessos. */
    a = (uint16_t)(((uint16_t)d->dir_latch << 8u) + (uint16_t)r[4] * 4u);
    if (v->key_on_atraso == 0u) a = (uint16_t)(a + 2u);
    adsr1 = r[5];
    pitch = (uint16_t)(r[2] | ((r[3] & 0x3fu) << 8u));
    header = aram[v->brr_endereco];

    /* PMON: usa a saida da voz anterior (voz 0 nao modula) */
    if ((d->pmon_latch & bit) && i != 0u)
        pitch = (uint16_t)(((int32_t)pitch + (((d->saida_voz >> 5) * (int32_t)pitch) >> 10)) & 0x7fff);
    if (v->key_on_atraso) {
        if (v->key_on_atraso == 5u) {
            /* o byte de dados e o do endereco antigo (lido antes da troca, como a referencia) */
            data = aram[(uint16_t)(v->brr_endereco + v->brr_offset)];
            data_lido = 1u;
            prox_end = (uint16_t)((uint16_t)aram[a] | ((uint16_t)aram[(uint16_t)(a + 1u)] << 8u));
            v->brr_endereco = prox_end;
            v->brr_offset = 1u;
            v->buffer_pos = 0u;
            header = 0u;
            v->ativa = 1u;
        }
        v->envelope = 0;
        v->envelope_anterior = 0;
        v->key_on_atraso--;
        v->pos_interp = (v->key_on_atraso & 3u) ? 0x4000u : 0u;
        pitch = 0u;
    }
#ifdef RNRR_CONTA_DSP
    { extern unsigned long g_cd[8]; g_cd[0]++; if (!v->envelope) g_cd[1]++; }
#endif
    /* v3m: com envelope 0 a saida e 0 qualquer que seja a interpolacao (sem efeito colateral) */
    if (v->envelope) {
        out = gaussiana4(v->buffer, v->buffer_pos, v->pos_interp);
        if (d->ruido_latch & bit) out = (int16_t)(d->ruido * 2u);
        d->saida_voz = (out * v->envelope) >> 11;
        d->saida_voz &= ~1;
    } else d->saida_voz = 0;
    r[8] = (uint8_t)(v->envelope >> 4u);               /* ENVX */
    r[9] = (uint8_t)((uint32_t)d->saida_voz >> 8u);    /* OUTX */
    /* FLG bit 7 (reset) ou fim de bloco sem loop: release com envelope 0 */
    if ((d->regs[0x6c] & 0x80u) || (header & 3u) == 1u) {
        v->modo = 0u;
        v->envelope = 0;
    }
    if (d->cada_duas) {
        if (d->key_off & bit) v->modo = 0u;
        if (d->key_on & bit) { v->key_on_atraso = 5u; v->modo = 1u; }
    }
    if (!v->key_on_atraso) processa_envelope(d, v, r, adsr1);
#ifdef RNRR_CONTA_DSP
    { extern unsigned long g_cd[8]; if (v->envelope || v->modo) g_cd[6]++; }
#endif

    /* BRR: proximo grupo quando a posicao passa de 0x4000 */
    if (v->pos_interp >= 0x4000u && v->ativa) {
        uint8_t next = aram[(uint16_t)(v->brr_endereco + v->brr_offset + 1u)];
        if (!data_lido) data = aram[(uint16_t)(v->brr_endereco + v->brr_offset)];
#ifdef RNRR_CONTA_DSP
        { extern unsigned long g_cd[8]; g_cd[4]++; if (!v->envelope && !v->modo) g_cd[5]++; }
#endif
        decodifica_brr(v, header, data, next);
        if (v->brr_offset >= 7u) {
            if (header & 1u) {
                prox_end = (uint16_t)((uint16_t)aram[a] | ((uint16_t)aram[(uint16_t)(a + 1u)] << 8u));
                v->brr_endereco = prox_end;
                looped = bit;
            } else v->brr_endereco = (uint16_t)(v->brr_endereco + 9u);
            v->brr_offset = 1u;
        } else v->brr_offset = (uint16_t)(v->brr_offset + 2u);
    }
    v->pos_interp = (v->pos_interp & 0x3fffu) + pitch;
    if (v->pos_interp > 0x7fffu) v->pos_interp = 0x7fffu;

    /* saida L e R com o volume da voz; EON soma no eco (saida 0: as somas nao mudam nada,
     * mix e eco_saida ja estao na faixa de 16 bits) */
    if (d->saida_voz) {
    x = (d->saida_voz * (int8_t)r[0]) >> 7;
    d->mix[0] = clamp16(d->mix[0] + x);
    if (d->eon_latch & bit) d->eco_saida[0] = clamp16(d->eco_saida[0] + x);
    x = (d->saida_voz * (int8_t)r[1]) >> 7;
    d->mix[1] = clamp16(d->mix[1] + x);
    if (d->eon_latch & bit) d->eco_saida[1] = clamp16(d->eco_saida[1] + x);
    }

    /* ENDX */
    {
        uint8_t e = (uint8_t)(d->regs[0x7c] | looped);
        if (v->key_on_atraso == 5u) e &= (uint8_t)~bit;
        d->regs[0x7c] = e;
    }
}

static void empurra_pcm(DspRapido *d, int16_t l, int16_t r) {
    if (d->fifo_n >= DSPR_FIFO_QUADROS) return; /* cheia: descarta o mais novo */
    d->fifo[d->fifo_escreve * 2u] = l;
    d->fifo[d->fifo_escreve * 2u + 1u] = r;
    d->fifo_escreve = (d->fifo_escreve + 1u) & (DSPR_FIFO_QUADROS - 1u);
    d->fifo_n++;
}

static void escreve_palavra(uint8_t *aram, uint16_t a, int32_t x) {
    int16_t e = (int16_t)(clamp16(x) & ~1);
    aram[a] = (uint8_t)e;
    aram[(uint16_t)(a + 1u)] = (uint8_t)((uint16_t)e >> 8u);
}

/* eco (leitura, FIR, EFB), mistura final com PCM, escrita do eco e tamanho (fases 22-30) */
static void eco_e_mistura(DspRapido *d) {
    uint8_t *aram = d->aram;
    const uint8_t *r = d->regs;
    uint16_t p;
    unsigned t, ch, hp;
    int32_t in[2], mv, ev, efb, l, rr;
    uint8_t flg = r[0x6c];

    /* leitura do buffer de eco em ESA + offset (L e R) */
    d->eco_hist_pos = (uint8_t)((d->eco_hist_pos + 1u) & 7u);
    p = (uint16_t)(((uint16_t)d->esa_latch << 8u) + d->eco_offset);
    d->eco_hist[d->eco_hist_pos][0] = (int16_t)((int16_t)((uint16_t)aram[p] | ((uint16_t)aram[(uint16_t)(p + 1u)] << 8u)) >> 1u);
    d->eco_hist[d->eco_hist_pos][1] = (int16_t)((int16_t)((uint16_t)aram[(uint16_t)(p + 2u)] | ((uint16_t)aram[(uint16_t)(p + 3u)] << 8u)) >> 1u);

    /* FIR de 8 taps: taps 0..5 somam sem truncar, o 6 trunca em 16 bits, o 7 fecha com even16.
     * v3m: com EVOL L, EVOL R e EFB em 0 o resultado so entra multiplicado por 0: pula. */
    in[0] = in[1] = 0;
    if (r[0x2c] || r[0x3c] || r[0x0d])
    for (ch = 0u; ch < 2u; ++ch) {
        int32_t s = 0;
        for (t = 0u; t < 6u; ++t) {
            hp = (d->eco_hist_pos + t + 1u) & 7u;
            s += ((int32_t)d->eco_hist[hp][ch] * (int8_t)r[0x0fu + t * 0x10u]) >> 6;
        }
        hp = (d->eco_hist_pos + 7u) & 7u;
        s = (int16_t)(s + (((int32_t)d->eco_hist[hp][ch] * (int8_t)r[0x6fu]) >> 6));
        hp = d->eco_hist_pos;
        s = even16(s + (int16_t)(((int32_t)d->eco_hist[hp][ch] * (int8_t)r[0x7fu]) >> 6));
        in[ch] = s;
    }

    /* mistura: volume principal e de eco; EFB realimenta o eco */
#ifdef RNRR_CONTA_DSP
    { extern unsigned long g_cd[8]; g_cd[2]++; if (!r[0x2c] && !r[0x3c] && !r[0x0d]) g_cd[3]++; }
#endif
    mv = (int8_t)r[0x0c]; ev = (int8_t)r[0x2c]; efb = (int8_t)r[0x0d];
    l = clamp16(((d->mix[0] * mv) >> 7) + ((in[0] * ev) >> 7));
    d->eco_saida[0] = even16(d->eco_saida[0] + ((in[0] * efb) >> 7));
    d->eco_saida[1] = even16(d->eco_saida[1] + ((in[1] * efb) >> 7));
    mv = (int8_t)r[0x1c]; ev = (int8_t)r[0x3c];
    rr = clamp16(((d->mix[1] * mv) >> 7) + ((in[1] * ev) >> 7));
    if (flg & 0x40u) { l = 0; rr = 0; } /* mudo */
    empurra_pcm(d, clamp16(l), clamp16(rr));
    d->mix[0] = 0;
    d->mix[1] = 0;

    /* tamanho do eco (EDL lido quando o offset volta a 0) e escrita (FLG bit 5 = 0) */
    if (d->eco_offset == 0u) d->eco_tamanho = (uint16_t)((r[0x7d] & 0x0fu) << 11u);
    d->eco_offset = (uint16_t)(d->eco_offset + 4u);
    if (d->eco_offset >= d->eco_tamanho) d->eco_offset = 0u;
    if (!(flg & 0x20u)) {
        escreve_palavra(aram, p, d->eco_saida[0]);
        escreve_palavra(aram, (uint16_t)(p + 2u), d->eco_saida[1]);
    }
    d->eco_saida[0] = 0;
    d->eco_saida[1] = 0;
    d->esa_latch = r[0x6d];
}

void dspr_liga(DspRapido *d, uint8_t *aram) {
    if (!d) return;
    memset(d, 0, sizeof(*d));
    d->aram = aram;
    d->ruido = 0x4000u;
    d->cada_duas = 1u;
    d->regs[0x6c] = 0xe0u;
    d->novo_key_on = d->regs[0x4c];
    d->dir_latch = d->regs[0x5d];
    d->esa_latch = d->regs[0x6d];
}

void dspr_escreve(DspRapido *d, uint8_t reg, uint8_t v) {
    reg &= 0x7fu;
    d->regs[reg] = v;
    if (reg == 0x4cu) d->novo_key_on = v;
    else if (reg == 0x7cu) d->regs[0x7c] = 0u; /* escrever ENDX zera */
}

uint8_t dspr_le(const DspRapido *d, uint8_t reg) { return d->regs[reg & 0x7fu]; }

/* o meio da amostra: entre a voz 7 e a voz 0 */
static void meio_da_amostra(DspRapido *d) {
    {
        PERFIL_INICIO(tec);
        eco_e_mistura(d);
        PERFIL_FIM(PERFIL_DSP_ECO, tec);
    }

    /* latches lidos a cada amostra (DIR so depois da voz 0, que ainda usa o anterior) */
    d->pmon_latch = (uint8_t)(d->regs[0x2d] & 0xfeu);
    d->ruido_latch = d->regs[0x3d];
    d->eon_latch = d->regs[0x4d];

    /* KON/KOFF a cada duas amostras */
    d->cada_duas ^= 1u;
    if (d->cada_duas) d->novo_key_on &= (uint8_t)~d->key_on;
    if (d->cada_duas) {
        d->key_on = d->novo_key_on;
        d->key_off = d->regs[0x5c];
    }

    /* contador global e ruido, uma vez por amostra */
    d->contador = d->contador ? (uint16_t)(d->contador - 1u) : 0x77ffu;
    if (confere_contador(d, d->regs[0x6c] & 0x1fu)) {
        uint16_t n = (uint16_t)(((d->ruido << 14u) ^ (d->ruido << 13u)) & 0x4000u);
        d->ruido = (uint16_t)(n ^ (d->ruido >> 1));
    }
}

void dspr_amostra(DspRapido *d) {
    unsigned k;
    PERFIL_INICIO(tam);
    /* v3q: um so lugar chama a voz (fica em linha, uma copia so do codigo): vozes 1..7, o meio
     * da amostra (eco e mistura, latches, KON/KOFF, contador e ruido) e a voz 0 no fim, que
     * termina no fim da amostra como na referencia. A ordem e a de antes. */
    for (k = 1u; k <= DSPR_VOZES; ++k) {
        const unsigned i = k & (DSPR_VOZES - 1u);
        if (!i) meio_da_amostra(d);
        calcula_voz(d, i);
    }
    d->dir_latch = d->regs[0x5d];
    PERFIL_FIM(PERFIL_DSP_VOZES, tam);
}

size_t dspr_pcm_disponivel(const DspRapido *d) { return d ? d->fifo_n : 0u; }

size_t dspr_pcm_le(DspRapido *d, int16_t *estereo, size_t max_quadros) {
    size_t n = 0u;
    if (!d || !estereo) return 0u;
    while (n < max_quadros && d->fifo_n) {
        estereo[n * 2u] = d->fifo[d->fifo_le * 2u];
        estereo[n * 2u + 1u] = d->fifo[d->fifo_le * 2u + 1u];
        d->fifo_le = (d->fifo_le + 1u) & (DSPR_FIFO_QUADROS - 1u);
        d->fifo_n--;
        n++;
    }
    return n;
}

#ifdef RNRR_CONTA_DSP
#include <stdio.h>
unsigned long g_cd[8];
void dspr_conta_imprime(void) { printf("DSP: %lu vozes-amostra, %lu com envelope 0; %lu amostras, %lu sem eco audivel; BRR %lu (%lu em vozes mudas); com envelope ou fora do release %lu\n", g_cd[0], g_cd[1], g_cd[2], g_cd[3], g_cd[4], g_cd[5], g_cd[6]); }
#endif
