/* DMA e HDMA do SNES para o "modo quadro" (independente do agendador ciclo a ciclo). */
#ifndef QUADRO_DMA_H
#define QUADRO_DMA_H

#include <stdint.h>

typedef struct QuadroBarramento {
    void *ctx;
    uint8_t (*le_a)(void *ctx, uint32_t endereco24);
    void (*escreve_a)(void *ctx, uint32_t endereco24, uint8_t v);
    uint8_t (*le_b)(void *ctx, uint8_t registrador_b);   /* $2100 + registrador_b */
    void (*escreve_b)(void *ctx, uint8_t registrador_b, uint8_t v);
} QuadroBarramento;

/* Indices em reg[c][]: 0 DMAP, 1 BBAD, 2-3 A1T, 4 A1B, 5-6 DAS (no HDMA indireto
   guarda o endereco indireto), 7 DASB, 8-9 A2A, A NLTR, B/F livres. */
typedef struct QuadroDma {
    uint8_t reg[8][16];
    uint8_t hdma_terminado[8];   /* canal acabou a tabela neste quadro */
    uint8_t hdma_transfere[8];   /* a proxima linha faz transferencia */
} QuadroDma;

void quadro_dma_inicia(QuadroDma *d);
void quadro_dma_escreve(QuadroDma *d, uint16_t endereco, uint8_t v);
uint8_t quadro_dma_le(const QuadroDma *d, uint16_t endereco);

/* DMA geral ($420B). Devolve ciclos do relogio mestre gastos. */
uint32_t quadro_dma_geral(QuadroDma *d, uint8_t mascara, const QuadroBarramento *b);

/* HDMA: inicio do quadro (linha 0, antes de desenhar). */
void quadro_hdma_inicia_quadro(QuadroDma *d, uint8_t hdmaen, const QuadroBarramento *b);

/* HDMA de uma linha visivel; devolve ciclos gastos (aproximado). */
uint32_t quadro_hdma_linha(QuadroDma *d, uint8_t hdmaen, const QuadroBarramento *b);

#endif
