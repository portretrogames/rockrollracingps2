#ifndef RNRR_TEMA_H
#define RNRR_TEMA_H
/* tema_rnrr.h - as telas antes do jogo com a cara do Rock n' Roll Racing (kit 0.21, kit/tema.h).
 *
 * A arte vem SO da ROM do jogador, na hora: tema_rnrr_captura() liga o jogo sem tela e sem som, aperta
 * START para pular as vinhetas e guarda tres coisas do que o proprio jogo desenha:
 *   - a cena: a tela-titulo com a logomarca (quadro 700), no meio de 320 x 224;
 *   - a fonte pequena do jogo (a dos menus), da VRAM enquanto ela esta carregada (quadro 270);
 *   - a caveira do cursor do menu (quadro 740), reduzida para 16 x 16.
 * Nada disso vai para o repositorio nem para o pacote.
 *
 * O jogo CONTINUA dali (decisao do Guilherme, 06/12/2026): no PS2 a captura leva ~12 s (so os logos da
 * Interplay e da Silicon & Synapse, ~7 s, sao lentos), e religar o jogo do zero cobraria esse tempo de novo
 * em toda partida. Assim, depois da abertura do port o jogador cai direto no menu do jogo (NEW GAME,
 * PASSWORD, VS. MODE), sem os logos e sem a tela-titulo, e o tempo ate jogar fica como antes.
 *
 * O jogo e deterministico: com a mesma ROM e os mesmos botoes, cada quadro sai igual (os numeros dos
 * quadros foram vistos no PC com o testes/tema_pc.c). Se algo nao bater (ROM diferente, cena preta),
 * aquela parte fica de fora e a tela usa o padrao do kit. */
#include <stdint.h>
#include "kit/tema.h"

enum {
  TEMA_RNRR_CENA = 1,
  TEMA_RNRR_FONTE = 2,
  TEMA_RNRR_ICONE = 4,
  TEMA_RNRR_QUADROS = 741   /* quadros do jogo que a captura roda (para a barra do "carregando") */
};

/* Liga o jogo (rnrr_jogo_inicia) e roda a captura; o jogo fica no menu, pronto para continuar. passo
   (pode ser NULL) e chamado a cada 30 quadros com quantos ja foram, para a tela de carregando. Devolve o
   que deu certo (TEMA_RNRR_*; 0 = nada, as telas ficam como o padrao) ou -1 se o jogo nao ligou ou parou
   (o port liga de novo com rnrr_jogo_inicia e segue sem tema). */
int tema_rnrr_captura(const uint8_t *rom, void (*passo)(void *ctx, int feito, int total), void *ctx);

/* O tema do jogo com o que a captura guardou (kit_tema_padrao + cores do jogo + ganchos). */
void tema_rnrr_monta(KitTema *t);

/* Para o teste do PC: a cena (320 x 224, 0x00RRGGBB) e a fonte (64 glifos 2bpp do SNES, ASCII $20-$5F). */
const uint32_t *tema_rnrr_cena(void);
const uint8_t *tema_rnrr_fonte(void);

#endif
