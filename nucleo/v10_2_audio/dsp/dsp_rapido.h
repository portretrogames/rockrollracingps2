#ifndef RNR_DSP_RAPIDO_H
#define RNR_DSP_RAPIDO_H
/* DSP do SNES calculado uma amostra inteira por vez, voz por voz (ver dsp_rapido.c). */
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define DSPR_VOZES 8u
#define DSPR_FIFO_QUADROS 8192u
#define DSPR_LOTE 64u            /* amostras por lote por voz */ /* potencia de 2 (mascara no indice) */

typedef struct DsprVoz {
    int32_t envelope;
    int32_t envelope_anterior;      /* "previous_calculated_envelope" da referencia */
    uint32_t pos_interp;            /* posicao de interpolacao (14 bits + 0x4000 = proximo grupo) */
    uint16_t brr_endereco;
    uint16_t brr_offset;
    int16_t buffer[12];             /* amostras decodificadas (anel de 12) */
    uint8_t modo;                   /* 0 release, 1 attack, 2 decay, 3 sustain */
    uint8_t key_on_atraso;
    uint8_t buffer_pos;
    uint8_t ativa;
} DsprVoz;

/* v3r: o estado global de uma amostra (o que as vozes leem e o meio da amostra avanca).
 * Nao depende das vozes: no lote por voz ele e calculado antes para cada amostra. */
typedef struct DsprGlobal {
    uint16_t contador;              /* contador global do envelope */
    uint16_t ruido;                 /* LFSR do ruido */
    uint8_t dir;                    /* DIR (latch) */
    uint8_t ruido_on;               /* NON (latch) */
    uint8_t eon;                    /* EON (latch) */
    uint8_t pmon;                   /* PMON (latch; bit 0 sempre 0) */
    uint8_t key_on;
    uint8_t novo_key_on;
    uint8_t key_off;
    uint8_t cada_duas;              /* "every_other_sample" */
} DsprGlobal;

typedef struct DspRapido {
    uint8_t *aram;                  /* 64 KB da ARAM do SPC700 */
    uint8_t regs[128];
    DsprVoz voz[DSPR_VOZES];

    DsprGlobal g;
    int32_t saida_voz;              /* saida da ultima voz calculada (para PMON) */
    int32_t mix[2];                 /* soma das vozes (L,R) */
    int32_t eco_saida[2];           /* soma das vozes com EON + realimentacao */
    int16_t eco_hist[8][2];
    uint16_t eco_offset;
    uint16_t eco_tamanho;
    uint8_t eco_hist_pos;
    uint8_t esa_latch;
#ifdef RNRR_SOM_SPU2
    uint8_t spu2_vozes;             /* v4a: vozes que tocam no SPU2 (sem BRR, gaussiana nem mistura aqui) */
    uint32_t amostra;               /* v4a: amostras feitas (o tempo dos eventos do SPU2) */
#endif

    /* v3r: espaco de trabalho do lote por voz (dspr_amostras), fora da pilha */
    struct {
        DsprGlobal ctx[DSPR_LOTE + 1];   /* estado global antes de cada amostra (ctx[s]) e no fim */
        int32_t mix[DSPR_LOTE + 1][2], eco[DSPR_LOTE + 1][2];
        int32_t sa[DSPR_LOTE], sb[DSPR_LOTE];
    } lote;

    size_t fifo_le;
    size_t fifo_escreve;
    size_t fifo_n;
    int16_t fifo[DSPR_FIFO_QUADROS * 2u];
} DspRapido;

void dspr_liga(DspRapido *d, uint8_t *aram);              /* power-on */
void dspr_escreve(DspRapido *d, uint8_t reg, uint8_t v);  /* SPC700 escreve $F3 (reg 0-127) */
uint8_t dspr_le(const DspRapido *d, uint8_t reg);         /* SPC700 le $F3 (reg 0-127) */
void dspr_amostra(DspRapido *d);                          /* uma amostra (= 32 ciclos do DSP) */
void dspr_amostras(DspRapido *d, unsigned n);             /* v3r: n amostras (lote por voz quando da) */
size_t dspr_pcm_disponivel(const DspRapido *d);
#ifdef RNRR_SOM_SPU2
/* v4j: 1 se as amostras que faltam nao leem a ARAM nem dependem de quando rodam (veja dsp_rapido.c) */
int dspr_pode_atrasar(const DspRapido *d);
#endif
size_t dspr_pcm_le(DspRapido *d, int16_t *estereo, size_t max_quadros); /* L,R intercalados */

#ifdef __cplusplus
}
#endif
#endif
