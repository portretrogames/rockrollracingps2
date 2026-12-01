#ifndef RNRR_SPU2_SOM_H
#define RNRR_SPU2_SOM_H
/* v4a: o som do SNES nas vozes de hardware do SPU2 do PS2 (-DRNRR_SOM_SPU2).
 *
 * O DSP do EE (dsp_rapido.c) continua com os registradores, o key-on/key-off e o envelope exatos,
 * mas nao decodifica nem mistura as vozes que tocam no SPU2: manda para ca eventos com tempo
 * (em amostras de 32 kHz do DSP emulado). Este modulo converte as amostras BRR para o ADPCM do
 * SPU2 (brr_adpcm.c), guarda onde cada uma ficou na RAM do SPU2 e junta os envios e os eventos
 * que a camada do PS2 manda ao IOP (ps2/audsrv) a cada passo do jogo.
 *
 * A voz cuja amostra o SPC700 esta escrevendo enquanto toca (o anel do locutor em 0x3900) fica no
 * DSP exato do EE e vai no fluxo PCM de sempre: spu2_som_key_on devolve 0 para ela.
 *
 * O driver do jogo nunca le de volta ENVX, OUTX nem ENDX (medido, 30/11/2026): o que muda aqui so
 * muda o som, nunca o comportamento do jogo nem a imagem. */
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum {
    SPU2_EV_KON = 1,   /* extra = endereco da amostra na RAM do SPU2 (bytes) */
    SPU2_EV_KOFF,      /* a voz do SPU2 para (o volume ja esta em 0) */
    SPU2_EV_VOL,       /* valor = volume esquerdo, extra = direito (15 bits com sinal do SPU2) */
    SPU2_EV_PITCH      /* valor = pitch do SPU2 (0x1000 = 48 kHz) */
};

typedef struct {
    uint32_t tempo;    /* amostras de 32 kHz do DSP emulado (da a volta) */
    uint8_t tipo, voz;
    uint16_t valor;
    uint32_t extra;
} Spu2Evento;

typedef struct {
    uint32_t endereco; /* na RAM do SPU2, multiplo de 64 */
    const uint8_t *dados;
    uint32_t bytes;    /* multiplo de 64 */
} Spu2Envio;

/* RAM do SPU2 usada pelas amostras (a parte de baixo e do sistema e do audsrv). */
#define SPU2_RAM_INICIO 0x80000u
#define SPU2_RAM_FIM    0x1C0000u

void spu2_som_liga(void);
/* o IOP confirmou as vozes (1) ou falhou (0): sem ele todas as vozes ficam no DSP do EE */
void spu2_som_ativa(int ligado);
#define SPU2_MAX_EVENTOS 4096u   /* a fila; spu2_som_eventos com max >= isto tira tudo ordenado */
/* tempo atual do DSP (para saber se uma pagina da ARAM foi escrita ha pouco) */
void spu2_som_tempo(uint32_t agora);
uint32_t spu2_som_agora(void);   /* o ultimo tempo passado (o fim do que o DSP ja fez) */
/* o SPC700 escreveu na ARAM (marca a pagina) */
/* v4h: em linha (o SPC700 chama a cada escrita): marca a pagina escrita agora */
extern uint32_t spu2_agora, spu2_pagina_escrita[256];
extern uint8_t spu2_pagina_ja[256];
static inline void spu2_som_aram_escrita(uint16_t endereco) {
    const unsigned p = endereco >> 8;
    spu2_pagina_escrita[p] = spu2_agora;
    spu2_pagina_ja[p] = 1u;
}
/* key-on de uma voz: 1 = toca no SPU2 (evento KON na fila), 0 = fica no DSP do EE */
int spu2_som_key_on(uint32_t tempo, unsigned voz, const uint8_t *aram, uint16_t inicio, uint16_t laco);
void spu2_som_key_off(uint32_t tempo, unsigned voz);
void spu2_som_volume(uint32_t tempo, unsigned voz, int16_t esquerdo, int16_t direito);
void spu2_som_pitch(uint32_t tempo, unsigned voz, uint16_t pitch_snes);

/* para a camada do PS2 (e o bench): tira da fila o que ja pode ir ao IOP. Os envios vem antes dos
 * eventos que os usam. Devolvem quantos copiaram. */
unsigned spu2_som_envios(Spu2Envio *saida, unsigned max);
unsigned spu2_som_eventos(Spu2Evento *saida, unsigned max);

typedef struct {
    uint32_t amostras, bytes_adpcm, key_ons_spu2, key_ons_ee, eventos, descartados, ram_cheia, erros;
    uint32_t vol_max;   /* maior volume mandado (para calibrar) */
    uint32_t vol_hist[8];   /* quantos eventos de volume por faixa de 0x800 */
    uint32_t hash;          /* v4h: resumo (FNV-1a) de todos os eventos com o instante, para conferir no PC */
} Spu2Stats;
extern Spu2Stats spu2_stats;

#ifdef __cplusplus
}
#endif
#endif
