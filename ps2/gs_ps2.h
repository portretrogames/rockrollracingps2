/* Alvo do desenho pelo GS no PS2 (gs/desenho_gs.h): os comandos viram pacotes do GIF
 * no contexto 2 do GS (o gsKit desenha no contexto 1), e a imagem sai direto na textura
 * que a apresentacao ja usa (256 x 224, CT32). */
#ifndef RNRR_GS_PS2_H
#define RNRR_GS_PS2_H
#include <stdbool.h>
#include <stdint.h>
#include <gsKit.h>
#include "desenho_gs.h"

/* Reserva a VRAM do GS (Z, caches de tiles, CLUTs, OBJ) depois de abrir o video; alvo =
 * endereco da textura do quadro (precisa estar numa pagina de 8 KB). false: sem
 * memoria ou alvo desalinhado (o jogo fica no desenhador de software). Chamar de novo
 * a cada troca de modo de video (a VRAM e zerada). */
bool gs_ps2_prepara(GSGLOBAL *gs, uint32_t alvo);
const GsAlvo *gs_ps2_alvo(void);
/* preparado para o modo de video atual e o GIF respondendo */
bool gs_ps2_pronto(void);
/* Refaz caches e CLUTs no proximo lote (a VRAM do SNES mudou sem o gancho ligado). */
void gs_ps2_tudo_sujo(void);
/* v4l: espera o envio do desenho ao GS e devolve o contexto ao gsKit; chamar antes de usar o gsKit */
void gs_ps2_devolve(void);
/* Sobe um retangulo de pontos CT32 (avisos e medidor na tela) por cima do quadro. */
void gs_ps2_sobe_ret(const uint32_t *pix, unsigned pitch, unsigned x, unsigned y, unsigned w, unsigned h);
#endif
