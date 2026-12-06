/* ptbr.h - PS2 v4m: traducao PT-BR propria do port (veja ptbr.c e ptbr/textos_ptbr.py). */
#ifndef RNRR_PTBR_H
#define RNRR_PTBR_H
#include <stddef.h>
#include <stdint.h>
#include "v10_2_ppu.h"

/* 1 = portugues ligado (a troca dos glifos roda a cada quadro). So muda por ptbr_rom. */
extern int g_ptbr;

/* Liga (ligar = 1) ou desliga a traducao na COPIA da ROM em memoria (o arquivo do jogador nao
 * muda): remonta o bloco de textos do banco 01 e aponta a tabela para as frases novas; desligar
 * volta os bytes originais. Pode ser chamada com o jogo rodando (os textos sao lidos da ROM a
 * cada vez que aparecem). Devolve 1 se ficou como pedido; 0 se a ROM nao tem o formato esperado
 * ou o texto nao coube (e entao fica em ingles). */
int ptbr_rom(uint8_t *rom, size_t tam, int ligar);

/* Com g_ptbr: onde a fonte pequena do jogo estiver na VRAM (reconhecida pelo glifo "A" e pelo
 * "#" originais), troca os glifos dos simbolos que o jogo nao usa pelas letras acentuadas.
 * Chamada no comeco de cada quadro (js_quadro_roda). */
void ptbr_glifos(JSV10_2Ppu *p);
/* v4n: so os textos de mapas de tiles (LAPS, pausa); o quadro.c chama na primeira linha desenhada */
void ptbr_mapas(JSV10_2Ppu *p);

/* Telas do port (ps2/tema_rnrr.c): base em bytes da fonte pequena original na VRAM (-1 = nao esta) e o
 * glifo 2bpp que o port desenhou para uma maiuscula acentuada (Latin-1; NULL = nao tem). */
int ptbr_base_fonte(const uint8_t *vram);
const uint8_t *ptbr_glifo_letra(unsigned letra);

#endif
