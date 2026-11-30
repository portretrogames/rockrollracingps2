#ifndef RNRR_SPU2_SIM_H
#define RNRR_SPU2_SIM_H
/* Simulador (so para o PC) das 8 vozes do SPU2 do PS2, para comparar o som novo (vozes no SPU2)
 * com o DSP exato do SNES. Codigo proprio. Aproximacoes: interpolacao linear (o SPU2 real usa
 * uma gaussiana de 4 pontos), sem envelope e sem reverb. */
#include <stdint.h>
#include "../nucleo/v10_2_audio/spu2/spu2_som.h"
#ifdef __cplusplus
extern "C" {
#endif

/* zera a RAM do SPU2 (2 MB), as 8 vozes, a fila de eventos e o relogio */
void spu2sim_liga(void);
/* copia dados para a RAM do SPU2 (endereco em bytes; o que passar de 2 MB e descartado) */
void spu2sim_envio(uint32_t endereco, const uint8_t *dados, uint32_t bytes);
/* guarda o evento na fila (os eventos chegam em ordem de tempo; tempo em amostras de 32 kHz) */
void spu2sim_evento(const Spu2Evento *e);
/* gera n quadros estereo a 48 kHz (L,R intercalados), aplicando os eventos cujo tempo ja chegou */
void spu2sim_gera(int16_t *estereo, unsigned n);

#ifdef __cplusplus
}
#endif
#endif
