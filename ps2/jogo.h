#ifndef RNRR_JOGO_H
#define RNRR_JOGO_H
/* jogo.h - a ponte entre a camada do PS2 e o nucleo (nucleo/). E o papel do
   game.h do port do Mario: o main.c so fala com o jogo por aqui.

   Diferencas do Mario (que valem para o main.c):
   - o nucleo e o SNES inteiro, ciclo a ciclo: ele decide quantas amostras de
     som saem em cada quadro (533,3 em media a 32 kHz, as vezes o dobro). O main.c
     nao pede um numero de amostras; manda ao audsrv o que veio.
   - o jogo nao tem SRAM (o progresso e por senha): nao ha save de jogo.
   - nao ha tela larga: o quadro tem sempre 256 colunas. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* O tamanho vem do jogo_snes.h (desembaracar G, 03/12/2026; o jogo.c confere com o do nucleo). */
#include "jogo_snes.h"
#ifndef RNRR_ROM_BYTES
#define RNRR_ROM_BYTES JOGO_SNES_ROM_BYTES
#endif

enum {
  RNRR_LARGURA = 256,
  RNRR_ALTURA = 224,          /* linhas mostradas; com overscan (239) as de baixo ficam de fora */
  RNRR_AMOSTRAS = 534,        /* por quadro normal (533,3 em media a 32 kHz) */
  /* Buffer de som que o main.c passa, em pares. Alguns quadros trazem o dobro
     (ate 1067 nos 7200 quadros do teste de 27/11; causa ainda nao vista); o
     que nao couber e perdido. testes/teste_jogo_pc.c mostra o maior. */
  RNRR_MAX_AMOSTRAS = 2048
};

/* Liga o SNES com a ROM (RNRR_ROM_BYTES, ja conferida pelo files.c). A ROM tem
   que continuar valida enquanto o jogo roda. false se o nucleo recusar. */
bool rnrr_jogo_inicia(const uint8_t *rom);

/* Roda o SNES ate o proximo quadro pronto.
   p1, p2: botoes na ordem serial do SNES, bit 0 = B ... bit 11 = R (a mesma
     ordem do read_pad do Mario).
   pixels: RNRR_LARGURA x RNRR_ALTURA pontos de 32 bits no formato CT32 do GS
     (0x00BBGGRR, como o Mario), em linhas de pitch pontos; NULL = nao converte
     (quadro pulado).
   stereo: recebe as amostras do quadro (esquerda, direita intercaladas), no
     maximo max_amostras pares; *amostras = quantos pares vieram.
   false se o nucleo parou; *erro diz por que (texto fixo, nao liberar). */
bool rnrr_jogo_quadro(uint16_t p1, uint16_t p2, uint32_t *pixels, unsigned pitch, int16_t *stereo,
                      int max_amostras, int *amostras, const char **erro);

/* O quadro como o nucleo entrega (BGR555 do SNES: vermelho nos bits 0-4, como o
   PSMCT16 do GS), 256 x 240 com 512 bytes por linha. Para mandar ao GS sem
   converter, mais tarde. */
const uint16_t *rnrr_jogo_quadro16(void);

/* v4m (trapacas, como o smw_before_frame do Mario): f e chamada no comeco de cada quadro do
   jogo com a WRAM do SNES ($7E0000-$7FFFFF, 128 KB), para escrever os codigos ligados.
   NULL desliga. */
void rnrr_jogo_antes_quadro(void (*f)(uint8_t *wram));

/* v3h: a imagem passa a sair pelo GS (alvo de gs/desenho_gs.h; NULL volta ao desenhador de
   software). Com o GS, rnrr_jogo_quadro nao preenche pixels (so diz se desenha) e o
   quadro de 16 bits (rnrr_jogo_quadro16) fica sem a imagem: ninguem o le nesse modo. false
   se o jogo nao esta ligado ou se o port nao tem o modo quadro. */
struct GsAlvo;
bool rnrr_jogo_gs(const struct GsAlvo *alvo);

/* kit 0.21 (telas com o tema do jogo, ps2/tema_rnrr.c): a VRAM do SNES (64 KB), so para ler. */
const uint8_t *rnrr_jogo_vram(void);

#endif
