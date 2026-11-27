/* Alvo de teste no PC do desenho pelo GS (gs/gs_pc.c). */
#ifndef RNRR_GS_PC_H
#define RNRR_GS_PC_H
#include "desenho_gs.h"
extern const GsAlvo gs_pc_alvo;
extern uint8_t gs_pc_imagem[GS_LINHAS * 512];   /* BGR555, como o framebuffer do PPU */
#endif
