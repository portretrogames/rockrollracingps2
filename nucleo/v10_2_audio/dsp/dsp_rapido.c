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
#include "medida.h"
#ifdef RNRR_SOM_SPU2
#include "../spu2/spu2_som.h"
#endif
/* v4l: a voz toca no SPU2? (no som exato, sem o SPU2, nunca) */
#ifdef RNRR_SOM_SPU2
#define DSPR_NO_SPU2(d, bit) (((d)->spu2_vozes & (bit)) != 0)
#else
#define DSPR_NO_SPU2(d, bit) 0
#endif
#ifdef RNRR_CONTA_DSP
unsigned long g_cd[24];   /* contadores do diagnostico (dspr_conta_imprime) */
#endif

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
static int confere_contador(uint16_t contador, unsigned taxa) {
    unsigned x, k;
    taxa &= 31u;
    if (!taxa) return 0;
    x = (unsigned)contador + o_[taxa];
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

/* envelope: adsr1 = registrador $x5; r = registradores da voz ($x0..$xF).
 * v4h: a conta separada da aplicacao (envelope_conta e pura): o processa_envelope e igual ao de
 * antes; o caminho curto usa a conta para saber quando nada muda. */
typedef struct { int32_t env, anterior; uint8_t modo; unsigned taxa; } EnvConta;
static inline __attribute__((always_inline)) void envelope_conta(const DsprVoz *v, const uint8_t *r, uint8_t adsr1, EnvConta *o) {
    int32_t env = v->envelope;
    unsigned rate = 0u;
    uint8_t sustain, modo = v->modo;
    if (adsr1 & 0x80u) {
        uint8_t adsr2 = r[6];
        sustain = adsr2;
        if (modo == 1u) { /* attack */
            if ((adsr1 & 0x0fu) == 0x0fu) { rate = 31u; env += 1024; }
            else { rate = ((unsigned)(adsr1 & 0x0fu) << 1u) | 1u; env += 32; }
        } else if (modo == 2u) { /* decay */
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
    if (modo == 2u && (env >> 8) == (sustain >> 5u)) modo = 3u;
    o->anterior = env;
    if (env < 0 || env > 0x7ff) {
        env = env < 0 ? 0 : 0x7ff;
        if (modo == 1u) modo = 2u;
    }
    o->env = env; o->modo = modo; o->taxa = rate;
}

/* v4h: amostras ate o contador disparar a taxa (0 = ja nesta), ou "nunca" (taxa 0). O contador anda
 * 1 para baixo por amostra e o periodo (2^k * m) divide 0x7800, entao a volta dele nao muda a conta. */
/* v4j: x mod (2^k * m) sem divisao por variavel: ((x >> k) mod m) << k | (x mod 2^k), m = 1, 3 ou 5 */
static inline __attribute__((always_inline)) unsigned mod_periodo(unsigned x, unsigned taxa) {
    const unsigned k = k_[taxa], m = m_[taxa];
    unsigned hi = x >> k;
    hi = m == 1u ? 0u : m == 3u ? hi % 3u : hi % 5u;
    return (hi << k) | (x & ((1u << k) - 1u));
}
static unsigned ate_disparo(uint16_t contador, unsigned taxa) {
    taxa &= 31u;
    if (!taxa) return 0xffffu;
    return mod_periodo((unsigned)contador + o_[taxa], taxa);
}

static void processa_envelope(uint16_t contador, DsprVoz *v, const uint8_t *r, uint8_t adsr1) {
    EnvConta o;
    if (v->modo == 0u) { /* release (v4l: o voz_ee_lote tem uma copia disto em linha: mudou um, mude o outro) */
        int32_t env = v->envelope - 8;
        v->envelope = env < 0 ? 0 : env;
        return;
    }
    envelope_conta(v, r, adsr1, &o);
    v->modo = o.modo;
    v->envelope_anterior = o.anterior;
    if (confere_contador(contador, o.taxa)) v->envelope = o.env;
}

#ifdef RNRR_SOM_SPU2
/* v4a: volume (volume da voz x envelope x volume principal) e pitch de uma voz que toca no SPU2,
 * a cada 16 amostras (so o que mudou); com o envelope em 0 no release ela para. No SPU2 o volume
 * da voz vai ate 0x3fff e vale metade da amplitude (medido no console: -6 dB contra o PCM do
 * audsrv): o ganho 1 do SNES vira 0x8000, por isso o >> 10 (o maior volume medido no jogo foi
 * 0x1be7 antes do dobro, entao o limite de 0x3fff nao corta nada na pratica). */
static inline __attribute__((always_inline)) void spu2_voz_eventos(DspRapido *d, unsigned i, const DsprVoz *v,
                                                                   const uint8_t *r, uint32_t t) {
    const uint8_t bit = (uint8_t)(1u << i);
    if (v->modo == 0u && v->envelope == 0 && !v->key_on_atraso) {
        spu2_som_key_off(t, i);
        d->spu2_vozes &= (uint8_t)~bit;
    } else if (!(t & 15u) || v->key_on_atraso == 4u) {
        int32_t l = 0, rr = 0;
        if (!(d->regs[0x6c] & 0x40u)) {
            l = (v->envelope * (int8_t)r[0] * (int8_t)d->regs[0x0c]) >> 10;
            rr = (v->envelope * (int8_t)r[1] * (int8_t)d->regs[0x1c]) >> 10;
            if (l > 0x3fff) l = 0x3fff; else if (l < -0x3fff) l = -0x3fff;
            if (rr > 0x3fff) rr = 0x3fff; else if (rr < -0x3fff) rr = -0x3fff;
        }
        spu2_som_volume(t, i, (int16_t)l, (int16_t)rr);
        spu2_som_pitch(t, i, (uint16_t)(r[2] | ((r[3] & 0x3fu) << 8u)));
    }
}
#endif
/* uma voz inteira, uma amostra (fases step1..step9 da referencia).
 * (v4j: voz_ee_lote, mais abaixo, tem uma copia disto para a voz do EE sem key-on: mudou um, mude o outro) */
/* Uma voz numa amostra. c = estado global que a voz ve nesta amostra; pmon_in = saida da voz
 * anterior (PMON); a saida vai para *saida e a voz soma em mix[0..1] e eco[0..1].
 * v3r: em linha num lugar so (dspr_amostras); calcula_voz_fora e a copia do caminho amostra a amostra. */
static inline __attribute__((always_inline)) void calcula_voz(DspRapido *d, unsigned i, const DsprGlobal *c,
                                                              int32_t pmon_in, int32_t *saida, int32_t *mix, int32_t *eco,
                                                              uint32_t t) {
    DsprVoz *v = &d->voz[i];
    const uint8_t *aram = d->aram;
    uint8_t *r = d->regs + (i << 4u);
    uint8_t bit = (uint8_t)(1u << i);
    uint8_t header, data = 0u, data_lido = 0u, adsr1, looped = 0u;
    uint16_t a, prox_end, pitch;
    int32_t out, x, sv;

    /* endereco no diretorio: entrada 0 = inicio, entrada 1 (+2) = loop. O endereco seguinte
     * e o byte de dados so sao lidos onde sao usados (key-on, fim de bloco com loop, BRR):
     * a ARAM nao muda dentro desta funcao, entao o resultado e o mesmo, com menos acessos. */
    a = (uint16_t)(((uint16_t)c->dir << 8u) + (uint16_t)r[4] * 4u);
    if (v->key_on_atraso == 0u) a = (uint16_t)(a + 2u);
    adsr1 = r[5];
    pitch = (uint16_t)(r[2] | ((r[3] & 0x3fu) << 8u));
    header = aram[v->brr_endereco];

    /* PMON: usa a saida da voz anterior (voz 0 nao modula) */
    if ((c->pmon & bit) && i != 0u)
        pitch = (uint16_t)(((int32_t)pitch + (((pmon_in >> 5) * (int32_t)pitch) >> 10)) & 0x7fff);
    if (v->key_on_atraso) {
        if (v->key_on_atraso == 5u) {
            /* o byte de dados e o do endereco antigo (lido antes da troca, como a referencia) */
            data = aram[(uint16_t)(v->brr_endereco + v->brr_offset)];
            data_lido = 1u;
            prox_end = (uint16_t)((uint16_t)aram[a] | ((uint16_t)aram[(uint16_t)(a + 1u)] << 8u));
            v->brr_endereco = prox_end;
#ifdef RNRR_SOM_SPU2
            /* v4a: a amostra nova toca no SPU2 (ou fica aqui, se o SPC700 a escreve agora) */
            {
                const uint16_t laco = (uint16_t)((uint16_t)aram[(uint16_t)(a + 2u)] | ((uint16_t)aram[(uint16_t)(a + 3u)] << 8u));
                /* ruido, modulacao de pitch (desta voz ou da seguinte, que usa a saida desta) e eco
                 * ligado ficam no EE: o SPU2 nao faz igual (o jogo nunca usa, medido) */
                const int so_ee = (d->regs[0x3d] & bit) || (d->regs[0x2d] & (uint8_t)((bit | (bit << 1)) & 0xfeu)) ||
                                  ((d->regs[0x4d] & bit) && !(d->regs[0x6c] & 0x20u));
                if (!so_ee && spu2_som_key_on(t, i, aram, prox_end, laco)) {
                    d->spu2_vozes |= bit;
                    spu2_som_pitch(t, i, (uint16_t)(r[2] | ((r[3] & 0x3fu) << 8u)));   /* junto do KON */
                } else {
                    if (d->spu2_vozes & bit) spu2_som_key_off(t, i);
                    d->spu2_vozes &= (uint8_t)~bit;
                }
            }
#endif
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
    { g_cd[0]++; if (!v->envelope) g_cd[1]++; }
#endif
    /* v3m: com envelope 0 a saida e 0 qualquer que seja a interpolacao (sem efeito colateral) */
#ifdef RNRR_SOM_SPU2
    if (v->envelope && !(d->spu2_vozes & bit)) {
#else
    if (v->envelope) {
#endif
        out = gaussiana4(v->buffer, v->buffer_pos, v->pos_interp);
        if (c->ruido_on & bit) out = (int16_t)(c->ruido * 2u);
        sv = (out * v->envelope) >> 11;
        sv &= ~1;
    } else sv = 0;
    *saida = sv;
    r[8] = (uint8_t)(v->envelope >> 4u);               /* ENVX */
    r[9] = (uint8_t)((uint32_t)sv >> 8u);              /* OUTX */
    /* FLG bit 7 (reset) ou fim de bloco sem loop: release com envelope 0 */
#ifdef RNRR_SOM_SPU2
    /* a voz no SPU2 acaba sozinha no bloco final do ADPCM (o EE nao corta antes) */
    if ((d->regs[0x6c] & 0x80u) || ((header & 3u) == 1u && !(d->spu2_vozes & bit))) {
#else
    if ((d->regs[0x6c] & 0x80u) || (header & 3u) == 1u) {
#endif
        v->modo = 0u;
        v->envelope = 0;
    }
    if (c->cada_duas) {
        if (c->key_off & bit) v->modo = 0u;
        if (c->key_on & bit) { v->key_on_atraso = 5u; v->modo = 1u; }
    }
    if (!v->key_on_atraso) processa_envelope(c->contador, v, r, adsr1);
#ifdef RNRR_SOM_SPU2
    /* v4a: a voz no SPU2 recebe o volume (volume da voz x envelope x volume principal) e o pitch a
     * cada 16 amostras (so o que mudou); com o envelope em 0 no release ela para. */
    if (d->spu2_vozes & bit) spu2_voz_eventos(d, i, v, r, t);
#endif
#ifdef RNRR_CONTA_DSP
    { if (v->envelope || v->modo) g_cd[6]++; }
#endif

    /* BRR: proximo grupo quando a posicao passa de 0x4000 */
    if (v->pos_interp >= 0x4000u && v->ativa) {
        uint8_t next = aram[(uint16_t)(v->brr_endereco + v->brr_offset + 1u)];
        if (!data_lido) data = aram[(uint16_t)(v->brr_endereco + v->brr_offset)];
#ifdef RNRR_CONTA_DSP
        { g_cd[4]++; if (!v->envelope && !v->modo) g_cd[5]++; }
#endif
#ifdef RNRR_SOM_SPU2
        if (!(d->spu2_vozes & bit))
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
    if (sv) {
    x = (sv * (int8_t)r[0]) >> 7;
    mix[0] = clamp16(mix[0] + x);
    if (c->eon & bit) eco[0] = clamp16(eco[0] + x);
    x = (sv * (int8_t)r[1]) >> 7;
    mix[1] = clamp16(mix[1] + x);
    if (c->eon & bit) eco[1] = clamp16(eco[1] + x);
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
    { g_cd[2]++; if (!r[0x2c] && !r[0x3c] && !r[0x0d]) g_cd[3]++; if (!(flg & 0x20u)) { g_cd[7]++; g_cd[8] = r[0x6d]; g_cd[9] = r[0x7d] & 15u; } }
#endif
    mv = (int8_t)r[0x0c]; ev = (int8_t)r[0x2c]; efb = (int8_t)r[0x0d];
    l = clamp16(((d->mix[0] * mv) >> 7) + ((in[0] * ev) >> 7));
    d->eco_saida[0] = even16(d->eco_saida[0] + ((in[0] * efb) >> 7));
    d->eco_saida[1] = even16(d->eco_saida[1] + ((in[1] * efb) >> 7));
    mv = (int8_t)r[0x1c]; ev = (int8_t)r[0x3c];
    rr = clamp16(((d->mix[1] * mv) >> 7) + ((in[1] * ev) >> 7));
    if (flg & 0x40u) { l = 0; rr = 0; } /* mudo */
    empurra_pcm(d, clamp16(l), clamp16(rr));
#ifdef RNRR_SOM_SPU2
    d->amostra++;
#endif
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
    d->g.ruido = 0x4000u;
    d->g.cada_duas = 1u;
    d->regs[0x6c] = 0xe0u;
    d->g.novo_key_on = d->regs[0x4c];
    d->g.dir = d->regs[0x5d];
    d->esa_latch = d->regs[0x6d];
#ifdef RNRR_SOM_SPU2
    spu2_som_liga();
#endif
}

void dspr_escreve(DspRapido *d, uint8_t reg, uint8_t v) {
    reg &= 0x7fu;
    d->regs[reg] = v;
    if (reg == 0x4cu) d->g.novo_key_on = v;
    else if (reg == 0x7cu) d->regs[0x7c] = 0u; /* escrever ENDX zera */
}

uint8_t dspr_le(const DspRapido *d, uint8_t reg) { return d->regs[reg & 0x7fu]; }

/* O estado global avancado no meio da amostra (entre a voz 7 e a voz 0): latches, KON/KOFF a
 * cada duas amostras, contador do envelope e ruido. Depende so dos registradores. */
/* (v4j: o lote tem uma copia disto sem a divisao, em dspr_lote: mudou um, mude o outro) */
static void avanca_global(DsprGlobal *g, const uint8_t *regs) {
    /* latches lidos a cada amostra (DIR so depois da voz 0, que ainda usa o anterior) */
    g->pmon = (uint8_t)(regs[0x2d] & 0xfeu);
    g->ruido_on = regs[0x3d];
    g->eon = regs[0x4d];

    /* KON/KOFF a cada duas amostras */
    g->cada_duas ^= 1u;
    if (g->cada_duas) g->novo_key_on &= (uint8_t)~g->key_on;
    if (g->cada_duas) {
        g->key_on = g->novo_key_on;
        g->key_off = regs[0x5c];
    }

    /* contador global e ruido, uma vez por amostra */
    g->contador = g->contador ? (uint16_t)(g->contador - 1u) : 0x77ffu;
    if (confere_contador(g->contador, regs[0x6c] & 0x1fu)) {
        uint16_t n = (uint16_t)(((g->ruido << 14u) ^ (g->ruido << 13u)) & 0x4000u);
        g->ruido = (uint16_t)(n ^ (g->ruido >> 1));
    }
}

/* o meio da amostra: eco e mistura (sai a amostra de PCM) e o estado global */
static void meio_da_amostra(DspRapido *d) {
    {
        PERFIL_INICIO(tec);
        eco_e_mistura(d);
        PERFIL_FIM(PERFIL_DSP_ECO, tec);
    }
    avanca_global(&d->g, d->regs);
}

/* a voz fora de linha, para o caminho amostra a amostra (pouco usado: so com a escrita do eco ligada) */
static __attribute__((noinline)) void calcula_voz_fora(DspRapido *d, unsigned i) {
#ifdef RNRR_SOM_SPU2
    calcula_voz(d, i, &d->g, d->saida_voz, &d->saida_voz, d->mix, d->eco_saida, d->amostra);
#else
    calcula_voz(d, i, &d->g, d->saida_voz, &d->saida_voz, d->mix, d->eco_saida, 0u);
#endif
}

void dspr_amostra(DspRapido *d) {
    unsigned k;
    /* vozes 1..7, o meio da amostra e a voz 0 no fim (termina no fim da amostra, como na referencia) */
    for (k = 1u; k <= DSPR_VOZES; ++k) {
        const unsigned i = k & (DSPR_VOZES - 1u);
        if (!i) meio_da_amostra(d);
        calcula_voz_fora(d, i);
    }
    d->g.dir = d->regs[0x5d];
}

#if !defined(RNRR_DSP_CTX_ANTIGO) && !defined(RNRR_DSP_VOZ_EE_ANTIGA)
#define RNRR_DSP_VOZ_EE 1
/* v4l: tambem no som exato (sem o SPU2), onde todas as vozes que tocam sao "do EE". */
/* v4j: a voz que toca no EE (o locutor) num lote sem nada que mude o caminho dela: sem key-on
 * pendente nem KON no lote (KOFF sim), sem o reset do FLG, fora do SPU2, sem ruido e sem modulacao de
 * pitch. E o calcula_voz com esses ramos tirados, o ENVX/OUTX/ENDX escritos no fim do lote (ninguem
 * le no meio) e o envelope como no caminho curto: com o estado parado, o processa_envelope so roda
 * na amostra em que o contador dispara a taxa (nas outras ele nao mudaria nada). Mesmo resultado.
 * -DRNRR_DSP_VOZ_EE_ANTIGA volta ao calcula_voz em toda amostra. */
static int voz_ee_estavel(const DspRapido *d, unsigned i, const DsprGlobal *ctx, uint8_t konmask) {
    const uint8_t bit = (uint8_t)(1u << i), *rg = d->regs;
    const DsprVoz *v = &d->voz[i];
    return !v->key_on_atraso && !(konmask & bit) && !(rg[0x6c] & 0x80u) && !DSPR_NO_SPU2(d, bit) &&
           !((ctx[0].ruido_on | rg[0x3d]) & bit) && (i == 0u || !((ctx[0].pmon | (rg[0x2d] & 0xfeu)) & bit));
}
static inline __attribute__((always_inline)) void voz_ee_lote(DspRapido *d, unsigned i, const DsprGlobal *ctx,
                                                              const DsprGlobal *pos0, unsigned m, int32_t *cur,
                                                              int32_t (*mix)[2], int32_t (*eco)[2], unsigned soma) {
    DsprVoz *v = &d->voz[i];
    const uint8_t *aram = d->aram;
    uint8_t *r = d->regs + (i << 4u);
    const uint8_t bit = (uint8_t)(1u << i), adsr1 = r[5];
    const uint16_t pitch = (uint16_t)(r[2] | ((r[3] & 0x3fu) << 8u));
    const int32_t vl = (int8_t)r[0], vr = (int8_t)r[1];
    const unsigned ativa = v->ativa;
    /* v4l: o estado da voz em variaveis locais. As leituras da ARAM (uint8_t, que pode apontar para
     * qualquer coisa) obrigavam o compilador a reler os campos da voz da memoria a cada amostra. A voz
     * so e lida/escrita pelas funcoes chamadas (envelope e BRR) com os campos postos em dia antes. */
    uint32_t pos = v->pos_interp;
    int32_t env = v->envelope;
    uint16_t brr_end = v->brr_endereco, brr_off = v->brr_offset;
    uint8_t modo = v->modo;
    uint8_t looped = 0u;
    int32_t sv = 0, envx = env;
    int valido = 0, estavel = 0;
    unsigned ate_c = 0u, s;
    for (s = 0; s < m; s++) {
        const DsprGlobal *c = i ? &ctx[s] : (s ? &ctx[s + 1] : pos0);
        const uint8_t header = aram[brr_end];
        envx = env;
#ifdef RNRR_CONTA_DSP
        { g_cd[0]++; if (!env) g_cd[1]++; }
#endif
        if (env) {
            const int32_t out = gaussiana4(v->buffer, v->buffer_pos, pos);
            sv = ((out * env) >> 11) & ~1;
        } else sv = 0;
        cur[s] = sv;
        if ((header & 3u) == 1u) { modo = 0u; env = 0; valido = 0; }
        if (c->cada_duas && (c->key_off & bit)) { modo = 0u; valido = 0; }   /* KOFF (KON nao ha no lote) */
        if (modo != 0u) {
            if (!valido) {
                EnvConta o;
                v->envelope = env; v->modo = modo;
                envelope_conta(v, r, adsr1, &o);
                estavel = o.modo == modo && o.anterior == v->envelope_anterior;
                if (estavel) ate_c = o.env == env ? 0xffffu : ate_disparo(c->contador, o.taxa);
                valido = 1;
            }
            if (estavel && ate_c != 0u) { if (ate_c != 0xffffu) ate_c--; }
            else {
                v->envelope = env; v->modo = modo;
                processa_envelope(c->contador, v, r, adsr1);
                env = v->envelope; modo = v->modo; valido = 0;
            }
        } else {   /* release: o mesmo do processa_envelope com modo 0 (mudou um, mude o outro) */
            const int32_t e = env - 8;
            env = e < 0 ? 0 : e;
        }
#ifdef RNRR_CONTA_DSP
        { if (env || modo) g_cd[6]++; }
#endif
        if (pos >= 0x4000u && ativa) {
            const uint8_t next = aram[(uint16_t)(brr_end + brr_off + 1u)];
            const uint8_t data = aram[(uint16_t)(brr_end + brr_off)];
#ifdef RNRR_CONTA_DSP
            { g_cd[4]++; if (!env && !modo) g_cd[5]++; }
#endif
            decodifica_brr(v, header, data, next);
            if (brr_off >= 7u) {
                if (header & 1u) {
                    const uint16_t a = (uint16_t)(((uint16_t)c->dir << 8u) + (uint16_t)r[4] * 4u + 2u);
                    brr_end = (uint16_t)((uint16_t)aram[a] | ((uint16_t)aram[(uint16_t)(a + 1u)] << 8u));
                    looped = bit;
                } else brr_end = (uint16_t)(brr_end + 9u);
                brr_off = 1u;
            } else brr_off = (uint16_t)(brr_off + 2u);
        }
        pos = (pos & 0x3fffu) + pitch;
        if (pos > 0x7fffu) pos = 0x7fffu;
        if (sv) {
            int32_t *mx = mix[s + soma], *ec = eco[s + soma];
            int32_t x = (sv * vl) >> 7;
            mx[0] = clamp16(mx[0] + x);
            if (c->eon & bit) ec[0] = clamp16(ec[0] + x);
            x = (sv * vr) >> 7;
            mx[1] = clamp16(mx[1] + x);
            if (c->eon & bit) ec[1] = clamp16(ec[1] + x);
        }
    }
    v->pos_interp = pos;
    v->envelope = env;
    v->modo = modo;
    v->brr_endereco = brr_end;
    v->brr_offset = brr_off;
    r[8] = (uint8_t)(envx >> 4u);
    r[9] = (uint8_t)((uint32_t)sv >> 8u);
    d->regs[0x7c] = (uint8_t)(d->regs[0x7c] | looped);
}
#endif

/* v3r: lote por voz. Com a escrita do eco desligada (FLG bit 5; o jogo nunca liga) a ARAM nao
 * muda durante o lote, os registradores tambem nao (o SPC700 esta parado), e o estado global de
 * cada amostra nao depende das vozes: ele e calculado antes. Cada voz roda todas as amostras
 * seguidas, na ordem 0, 1, ..., 7; a voz i usa a saida da voz i-1 da mesma amostra (PMON) e a
 * voz 1 a da voz 0 da amostra anterior. As somas da mistura e do eco de cada amostra ficam na
 * ordem de antes (voz 0 da amostra anterior, depois 1..7), e o eco e a mistura rodam no fim,
 * amostra por amostra. Resultado igual ao caminho amostra a amostra. */
static void dspr_lote(DspRapido *d, unsigned m) {
    DsprGlobal *ctx = d->lote.ctx, pos0;
#ifndef RNRR_DSP_CTX_ANTIGO
    uint8_t kmask;   /* KON/KOFF de ctx[0..m] (a voz com o bit nao vai pelo caminho curto) */
#ifdef RNRR_DSP_VOZ_EE
    uint8_t konmask; /* so os KON (a voz do EE estavel aceita KOFF) */
#endif
#endif
    int32_t (*mix)[2] = d->lote.mix, (*eco)[2] = d->lote.eco;
    int32_t *ant = d->lote.sa, *cur = d->lote.sb, *t, saida0_ultima = d->saida_voz;
    unsigned s, i;
    if (!m || m > DSPR_LOTE) return;
    MED_INI(tml);
    { MED_INI(tmx);
    /* ctx[s] = estado que as vozes 1..7 da amostra s veem; a voz 0 da amostra s ve ctx[s + 1]
     * (depois do meio da amostra), so que com o DIR ainda o anterior: isso so muda na amostra 0
     * (nas outras o DIR anterior ja e o do registrador), por isso a copia pos0. */
    ctx[0] = d->g;
#ifndef RNRR_DSP_CTX_ANTIGO
    {
        /* v4j: o mesmo do avanca_global amostra por amostra (mudou um, mude o outro), com os registradores parados no lote:
         * a taxa do ruido (FLG) e fixa, entao o disparo do contador vem de uma contagem regressiva
         * (contador + o_) mod periodo (o periodo divide 0x7800: a volta do contador nao muda nada),
         * sem a divisao por 3 ou 5 de toda amostra. kmask junta os KON/KOFF que as vozes veem. */
        const uint8_t *rg = d->regs;
        const unsigned taxa = rg[0x6c] & 0x1fu;
        const unsigned periodo = taxa ? (1u << k_[taxa]) * m_[taxa] : 0u;
        unsigned x = taxa ? mod_periodo((unsigned)ctx[0].contador + o_[taxa], taxa) : 0u;
        const uint8_t pmon = (uint8_t)(rg[0x2d] & 0xfeu), non = rg[0x3d], eon = rg[0x4d], kof = rg[0x5c], dir = rg[0x5d];
        DsprGlobal g = ctx[0];
        kmask = (uint8_t)(g.key_on | g.key_off);
#ifdef RNRR_DSP_VOZ_EE
        konmask = g.key_on;
#endif
        for (s = 0; s < m; s++) {
            g.pmon = pmon; g.ruido_on = non; g.eon = eon;
            g.cada_duas ^= 1u;
            if (g.cada_duas) {
                g.novo_key_on &= (uint8_t)~g.key_on;
                g.key_on = g.novo_key_on;
                g.key_off = kof;
                kmask |= (uint8_t)(g.key_on | g.key_off);
#ifdef RNRR_DSP_VOZ_EE
                konmask |= g.key_on;
#endif
            }
            g.contador = g.contador ? (uint16_t)(g.contador - 1u) : 0x77ffu;
            if (taxa) {
                x = x ? x - 1u : periodo - 1u;
                if (!x) {
                    const uint16_t n = (uint16_t)(((g.ruido << 14u) ^ (g.ruido << 13u)) & 0x4000u);
                    g.ruido = (uint16_t)(n ^ (g.ruido >> 1));
                }
            }
            if (!s) pos0 = g;
            g.dir = dir;
            ctx[s + 1] = g;
        }
    }
#else
    for (s = 0; s < m; s++) {
        ctx[s + 1] = ctx[s];
        avanca_global(&ctx[s + 1], d->regs);
        if (!s) pos0 = ctx[1];
        ctx[s + 1].dir = d->regs[0x5d];
    }
#endif
    mix[0][0] = d->mix[0]; mix[0][1] = d->mix[1];
    eco[0][0] = d->eco_saida[0]; eco[0][1] = d->eco_saida[1];
    for (s = 1; s <= m; s++) mix[s][0] = mix[s][1] = eco[s][0] = eco[s][1] = 0;
    MED_FIM(MED_DSP_CTX, tmx); }
    /* voz 0 (soma na amostra seguinte) e depois 1..7, num laco so: uma copia da voz em linha */
    for (i = 0; i < DSPR_VOZES; i++) {
        const unsigned soma = i ? 0u : 1u;
#ifdef RNRR_SOM_SPU2
        /* (v4l: no som exato a voz muda NAO pode vir por aqui: ela continua decodificando o BRR, e o
         * filtro do BRR do primeiro bloco depois do proximo key-on usa as 2 amostras anteriores do
         * buffer; pular muda o som. Conferido: o PCM da corrida por roteiro muda. No modo SPU2 o
         * atalho continua valendo tambem para a voz muda do EE: ali o som ja nao e o do SNES bit a
         * bit (v4a), e o resumo dos eventos e o CRC de referencia do SPU2 sao com ele.)
         * v4a: caminho curto para a voz que toca no SPU2 (aqui so o envelope e os eventos) e para a
         * voz muda (release com envelope 0: nada muda que se ouca ou que o jogo leia; o driver nunca
         * le ENVX, OUTX nem ENDX). So sem key-on/key-off da voz no lote e sem o reset do FLG. */
        {
            const uint8_t bit = (uint8_t)(1u << i);
            DsprVoz *v = &d->voz[i];
            int curta = !v->key_on_atraso && !(d->regs[0x6c] & 0x80u) &&
                        (DSPR_NO_SPU2(d, bit) || (v->envelope == 0 && v->modo == 0u));
#ifndef RNRR_DSP_CTX_ANTIGO
            if (kmask & bit) curta = 0;   /* (pos0 tem os KON/KOFF de ctx[1]) */
#else
            for (s = 0; curta && s <= m; s++)
                if ((ctx[s].key_on | ctx[s].key_off) & bit) curta = 0;
            if (!i && ((pos0.key_on | pos0.key_off) & bit)) curta = 0;   /* a voz 0 ve pos0 na amostra 0 */
#endif
            if (curta) {
                uint8_t *r = d->regs + (i << 4u);
                const int no_spu2 = DSPR_NO_SPU2(d, bit);
                MED_INI(tmc);
#ifndef RNRR_DSP_ENVELOPE_TODA_AMOSTRA
                /* v4h: o envelope so muda quando o contador dispara a taxa (ou o modo muda): com o
                 * estado igual antes e depois de uma amostra, as seguintes dao o mesmo resultado ate
                 * o proximo disparo. Os eventos do SPU2 saem nas amostras multiplas de 16 (e no
                 * desligamento): o salto para tambem nelas. Mesmo resultado amostra a amostra. */
                if (no_spu2) {
                    const uint8_t adsr1 = r[5];
                    /* v4j: a conta do envelope e a distancia ate o disparo valem enquanto o estado da voz
                     * nao muda (so o processa_envelope muda): guardadas, a distancia anda com as amostras
                     * (o contador desce 1 por amostra) e a amostra de evento sem disparo nao refaz a conta
                     * (o processa_envelope ali nao mudaria nada). Mesmo resultado. */
                    int valido = 0, estavel = 0;
                    unsigned ate_c = 0u;
                    s = 0;
                    while (s < m) {
                        const unsigned ate16 = (16u - ((d->amostra + s) & 15u)) & 15u;   /* 0 = esta amostra tem evento */
                        const int com_eventos = (d->spu2_vozes & bit) != 0;
                        unsigned pula = 0u;
                        if (m - s <= 1u) { /* revisao: a ultima amostra: nada a saltar */ }
                        else if (v->modo == 0u) {
                            /* release: -8 por amostra, sem contador; ate o envelope chegar a 0 nada mais acontece
                             * fora das amostras de evento */
                            if (v->envelope > 0) {
                                const unsigned ate0 = (unsigned)(v->envelope - 1) / 8u;   /* amostras com o envelope > 0 depois */
                                pula = com_eventos ? ate16 : m - s;
                                if (pula > ate0) pula = ate0;
                                if (pula > m - s) pula = m - s;
                                v->envelope -= 8 * (int32_t)pula;
                            } else pula = com_eventos ? 0u : m - s;   /* 0: fica 0 (com eventos: o desligamento sai nesta amostra) */
                        } else {
                            if (!valido) {
                                EnvConta o;
                                envelope_conta(v, r, adsr1, &o);
                                estavel = o.modo == v->modo && o.anterior == v->envelope_anterior;
                                if (estavel) {
                                    /* sem amostra de disparo nada muda; no disparo so muda se o envelope novo for outro */
                                    const DsprGlobal *cn = i ? &ctx[s] : &ctx[s + 1];   /* a voz 0: pos0 tem o mesmo contador de ctx[1] */
                                    ate_c = o.env == v->envelope ? 0xffffu : ate_disparo(cn->contador, o.taxa);
                                }
                                valido = 1;
                            }
                            if (estavel) pula = com_eventos && ate16 < ate_c ? ate16 : ate_c;
                        }
                        if (pula) {
                            const unsigned anda = pula < m - s ? pula : m - s;
                            s += anda;
                            if (valido && estavel && ate_c != 0xffffu) ate_c -= anda;
                            continue;
                        }
                        {
                            const DsprGlobal *c = i ? &ctx[s] : &ctx[s + 1];
                            if (v->modo != 0u && valido && estavel && ate_c != 0u) {
                                /* estado parado e sem disparo nesta amostra: o processa_envelope nao muda nada */
                                if (ate_c != 0xffffu) ate_c--;
                            } else {
#ifdef RNRR_CONTA_DSP
                                g_cd[13]++; g_cd[14 + (v->modo & 3u) / 2u]++;
#endif
                                processa_envelope(c->contador, v, r, adsr1);
                                valido = 0;
                            }
                            if (d->spu2_vozes & bit) spu2_voz_eventos(d, i, v, r, d->amostra + s);
                            s++;
                        }
                    }
                }
                memset(cur, 0, m * sizeof(cur[0]));
#else
                for (s = 0; s < m; s++) {
                    if (no_spu2) {
                        const DsprGlobal *c = i ? &ctx[s] : (s ? &ctx[s + 1] : &pos0);
                        processa_envelope(c->contador, v, r, r[5]);
                        if (d->spu2_vozes & bit) spu2_voz_eventos(d, i, v, r, d->amostra + s);
                    }
                    cur[s] = 0;
                }
#endif
                r[8] = (uint8_t)(v->envelope >> 4u);
                r[9] = 0u;
                MED_FIM(MED_DSP_CURTA, tmc);
                if (!i) saida0_ultima = 0;
                t = ant; ant = cur; cur = t;
                continue;
            }
        }
#endif
        { MED_INI(tmi);
#ifdef RNRR_CONTA_DSP
        {   /* v4h: por que a voz foi pelo caminho inteiro (por lote): 10 env 0 fora do release, 11 com som no EE, 12 key-on/off no lote */
            DsprVoz *v = &d->voz[i];
#ifdef RNRR_SOM_SPU2
            const uint8_t bit = (uint8_t)(1u << i);
            if (v->key_on_atraso || (d->spu2_vozes & bit)) g_cd[12] += m;
#else
            if (v->key_on_atraso) g_cd[12] += m;
#endif
            else if (v->envelope == 0) g_cd[10] += m; else g_cd[11] += m;
        }
#endif
#ifdef RNRR_DSP_VOZ_EE
        if (voz_ee_estavel(d, i, ctx, konmask)) {
#ifdef RNRR_CONTA_DSP
            g_cd[23] += m;
#endif
            voz_ee_lote(d, i, ctx, &pos0, m, cur, mix, eco, soma);
        }
        else
#endif
        for (s = 0; s < m; s++) {
            const DsprGlobal *c = i ? &ctx[s] : (s ? &ctx[s + 1] : &pos0);
            int32_t pin = i == 1u ? (s ? ant[s - 1] : d->saida_voz) : (i ? ant[s] : 0);
#ifdef RNRR_SOM_SPU2
            calcula_voz(d, i, c, pin, &cur[s], mix[s + soma], eco[s + soma], d->amostra + s);
#else
            calcula_voz(d, i, c, pin, &cur[s], mix[s + soma], eco[s + soma], 0u);
#endif
        }
        if (!i) saida0_ultima = cur[m - 1];
        t = ant; ant = cur; cur = t;
        MED_FIM(MED_DSP_INTEIRA, tmi); }
    }
    /* eco e mistura, amostra por amostra (o eco nao le nem muda o estado global) */
    MED_INI(tme);
#ifndef RNRR_CONTA_DSP
    if (!d->regs[0x2c] && !d->regs[0x3c] && !d->regs[0x0d] && (d->regs[0x6c] & 0x20u)) {
        /* v4h: sem eco audivel (EVOL L/R e EFB 0) e sem escrita do eco (o caso do jogo): o mesmo do
         * eco_e_mistura sem o FIR, e o historico do eco (so o FIR le) lido so nas 8 ultimas amostras */
        const uint8_t *rg = d->regs;
        const int32_t mvl = (int8_t)rg[0x0c], mvr = (int8_t)rg[0x1c];
        const int mudo = (rg[0x6c] & 0x40u) != 0;
        uint8_t *aram = d->aram;
        for (s = 0; s < m; s++) {
            int32_t l, rr;
            d->eco_hist_pos = (uint8_t)((d->eco_hist_pos + 1u) & 7u);
            if (s + 8u >= m) {
                const uint16_t p = (uint16_t)(((uint16_t)d->esa_latch << 8u) + d->eco_offset);
                d->eco_hist[d->eco_hist_pos][0] = (int16_t)((int16_t)((uint16_t)aram[p] | ((uint16_t)aram[(uint16_t)(p + 1u)] << 8u)) >> 1u);
                d->eco_hist[d->eco_hist_pos][1] = (int16_t)((int16_t)((uint16_t)aram[(uint16_t)(p + 2u)] | ((uint16_t)aram[(uint16_t)(p + 3u)] << 8u)) >> 1u);
            }
            l = clamp16((mix[s][0] * mvl) >> 7);
            rr = clamp16((mix[s][1] * mvr) >> 7);
            if (mudo) { l = 0; rr = 0; }
            empurra_pcm(d, (int16_t)l, (int16_t)rr);
#ifdef RNRR_SOM_SPU2
            d->amostra++;
#endif
            if (d->eco_offset == 0u) d->eco_tamanho = (uint16_t)((rg[0x7d] & 0x0fu) << 11u);
            d->eco_offset = (uint16_t)(d->eco_offset + 4u);
            if (d->eco_offset >= d->eco_tamanho) d->eco_offset = 0u;
            d->esa_latch = rg[0x6d];
        }
        /* (mix e eco_saida: o fim do lote poe os da amostra seguinte) */
    } else
#endif
    for (s = 0; s < m; s++) {
        d->mix[0] = mix[s][0]; d->mix[1] = mix[s][1];
        d->eco_saida[0] = eco[s][0]; d->eco_saida[1] = eco[s][1];
        {
            PERFIL_INICIO(tec);
            eco_e_mistura(d);
            PERFIL_FIM(PERFIL_DSP_ECO, tec);
        }
    }
    MED_FIM(MED_DSP_ECO, tme);
    d->g = ctx[m];
    d->mix[0] = mix[m][0]; d->mix[1] = mix[m][1];
    d->eco_saida[0] = eco[m][0]; d->eco_saida[1] = eco[m][1];
    d->saida_voz = saida0_ultima;
    MED_FIM(MED_DSP_LOTE, tml);
}

void dspr_amostras(DspRapido *d, unsigned n) {
    PERFIL_INICIO(tam);
#ifdef RNRR_SOM_SPU2
    spu2_som_tempo(d->amostra);
#endif
#ifndef RNRR_DSP_SEM_LOTE
    if (d->regs[0x6c] & 0x20u) {        /* escrita do eco desligada */
        /* v4h: tambem a amostra sozinha (o DSP anda de 1 em 1 quando o SPC700 mexe nos registradores:
         * no caminho amostra a amostra as 8 vozes iam pelo calculo inteiro, ~10% das amostras) */
#ifdef RNRR_DSP_LOTE_MIN2
        while (n >= 2u) {   /* o de antes (para comparar) */
#else
        while (n >= 1u) {
#endif
            const unsigned m = n < DSPR_LOTE ? n : DSPR_LOTE;
#ifdef RNRR_CONTA_DSP
            g_cd[16]++; g_cd[17] += m; if (m == 1u) g_cd[18]++;
#endif
            dspr_lote(d, m);
            n -= m;
        }
    }
#endif
    while (n--) dspr_amostra(d);
#ifdef RNRR_SOM_SPU2
    spu2_som_tempo(d->amostra);
#endif
    PERFIL_FIM(PERFIL_DSP_AMOSTRA, tam);
}

#ifdef RNRR_SOM_SPU2
/* v4j: o DSP pode ficar para depois (o SPC700 le um registrador que o DSP nao muda, ou escreve o
 * mesmo valor) sem mudar nada do que sai, se as amostras que faltam rodam igual em qualquer
 * momento: todas as vozes no SPU2 ou mudas pelo caminho curto (sem leitura da ARAM), sem KOFF (a
 * voz com KOFF vai pelo caminho inteiro, que le o cabecalho BRR e muda o ENDX), sem key-on
 * pendente (o key-on le a ARAM e as paginas recem-escritas), sem o reset do FLG, eco sem escrita e
 * sem som (EVOL/EFB 0). Qualquer mudanca disso passa por uma escrita com valor novo, que faz o DSP
 * andar antes. Unico ponto que nao fica igual: o historico do eco (8 amostras, lido da ARAM no fim
 * do lote) so entra no FIR se EVOL/EFB forem ligados; ligados, as 8 primeiras amostras do eco
 * podem ler a ARAM de outro instante (o jogo nunca liga o eco: medido). */
int dspr_pode_atrasar(const DspRapido *d) {
    const uint8_t *r = d->regs;
    unsigned i;
    if (!(r[0x6c] & 0x20u) || (r[0x6c] & 0x80u) || r[0x2c] || r[0x3c] || r[0x0d] || r[0x5c] ||
        d->g.novo_key_on || d->g.key_on || d->g.key_off) return 0;
    for (i = 0; i < DSPR_VOZES; i++) {
        const DsprVoz *v = &d->voz[i];
        if (v->key_on_atraso || (!(d->spu2_vozes & (1u << i)) && (v->envelope != 0 || v->modo != 0u))) return 0;
    }
    return 1;
}
#endif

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
void dspr_conta_imprime(void) { printf("DSP: %lu vozes-amostra, %lu com envelope 0; %lu amostras, %lu sem eco audivel; BRR %lu (%lu em vozes mudas); com envelope ou fora do release %lu; escrita do eco ligada %lu (ESA %02lX EDL %lu)\n", g_cd[0], g_cd[1], g_cd[2], g_cd[3], g_cd[4], g_cd[5], g_cd[6], g_cd[7], g_cd[8], g_cd[9]); printf("DSP caminho inteiro (vozes-amostra): env 0 fora do release %lu, com som no EE %lu, key-on/off no lote %lu; curto: %lu chamadas do envelope (release/ataque %lu, decay/sustain %lu)\n", g_cd[10], g_cd[11], g_cd[12], g_cd[13], g_cd[14], g_cd[15]); printf("DSP lotes: %lu com %lu amostras (%lu de 1 amostra); escritas nos registradores %lu (%lu com o mesmo valor, fora KON/ENDX); DSP deixado para depois %lu vezes; vozes-amostra pela voz do EE estavel %lu\n", g_cd[16], g_cd[17], g_cd[18], g_cd[20], g_cd[21], g_cd[22], g_cd[23]); }
#endif
