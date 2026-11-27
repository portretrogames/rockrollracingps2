#ifndef RNRR_QUADRO_H
#define RNRR_QUADRO_H
/* quadro.h - PS2 (reescrita em C, etapa 2): o "modo quadro" do Rock n' Roll Racing.
 *
 * Em vez do SNES ciclo a ciclo (v10_2_machine.c), o jogo roda instrucao por instrucao
 * (os mesmos corpos C gerados da base, as mesmas provas de sucessor) com o tempo
 * contado de forma aproximada: cada instrucao soma os ciclos do plano dela, e so nos
 * eventos do quadro (linha a desenhar, HDMA, IRQ por V, inicio do VBlank / NMI, fim do
 * quadro) o resto da maquina anda. Nao ha relogio por acesso nem agendador. O laco de
 * espera do quadro do jogo (80:BD06) pula direto para o proximo evento.
 *
 * Usa a mesma JSV10_2Machine (WRAM, ROM, CPU, PPU, APU) ligada por js_v10_2_power_on;
 * o agendador antigo fica parado. Menos exato: o CRC nao e o da base (decisao do
 * usuario, v3). Conferido contra o nucleo exato por imagem e pela WRAM. */
#include "v10_2_machine.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Depois de js_v10_2_power_on: passa a maquina para o modo quadro. */
int js_quadro_liga(JSV10_2Machine *m);
/* Roda ate o fim do proximo quadro (o quadro fica em m->published_framebuffer e
 * m->frame_ready = 1). desenhar = 0: o PPU nao desenha este quadro. Devolve 0 se o
 * jogo parou (s explica). */
int js_quadro_roda(JSV10_2Machine *m, int desenhar, JSV10_2Stop *s);
/* Contadores do ultimo quadro (para o bench). */
typedef struct {
    uint32_t instrucoes, saltos_espera, irqs, nmis, linhas, sincronizacoes_som;
} JSQuadroInfo;
const JSQuadroInfo *js_quadro_info(void);

#ifdef __cplusplus
}
#endif
#endif
