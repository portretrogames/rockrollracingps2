/* Desenho do PPU do SNES pelo GS do PS2 (Rock n' Roll Racing, v3h).
 *
 * O nucleo entrega cada linha (gancho do PPU); aqui as linhas com o mesmo estado viram
 * faixas, e cada faixa vira comandos simples para um "alvo" (o GS no PS2, ou o
 * rasterizador de teste no PC, gs/gs_pc.c):
 *   - faixa: limpa as linhas com a cor de fundo e Z = 0 (ou preto, tela apagada);
 *   - tile: um tile 8x8 de uma camada, com o Z = prioridade do SNES (teste de Z "maior");
 *     as prioridades de camadas e OBJ sao todas diferentes nos modos 0, 1 e 3, entao o
 *     Z da a mesma escolha do desenhador de software;
 *   - no fim do quadro: os OBJ (calculados aqui por linha, como o desenhador: limite de
 *     32 por linha, ordem pela OAM) com o Z deles, e o brilho por linha.
 * Linhas com o que o GS nao faz (outros modos, janelas, mistura de cor, mosaico, tiles
 * 16x16...) sao desenhadas pelo desenhador de software e vao prontas ("linha_soft").
 * Antes de a VRAM ou a CGRAM mudar, as faixas pendentes sao desenhadas (com o estado da
 * epoca). */
#ifndef RNRR_DESENHO_GS_H
#define RNRR_DESENHO_GS_H
#include <stdint.h>
#include "v10_2_ppu.h"
#ifdef __cplusplus
extern "C" {
#endif

enum { GS_LINHAS = 224 };

/* v4g: uma celula 8x8 de um OBJ para o GS: canto (x,y) na tela (pode sair dela), tile no cache de
 * 4 bpp (endereco/32), paleta de OBJ 0-7 (cgram[128 + 16*pal..]), Z da prioridade, espelhos. */
typedef struct GsObjCel { int16_t x, y; uint16_t tile; uint8_t pal, z, hf, vf; } GsObjCel;

/* v4n: janela da linha (desenho_gs.c, janela_simples): modo 0 = sem janela; 1 = as camadas so
 * aparecem em l..r (fora vira a cor de fundo); 2 = somem em l..r. Com l > r o trecho l..r e vazio.
 * cor = a cor de fundo da linha (BGR555). Aplicada depois dos OBJ e antes do brilho. */
typedef struct GsJanela { uint8_t modo, l, r; uint16_t cor; } GsJanela;

typedef struct GsAlvo {
    void *ctx;
    /* antes de desenhar faixas pendentes: VRAM e CGRAM como estavam nas linhas delas */
    void (*lote)(void *ctx, const JSV10_2Ppu *p);
    /* o byte da VRAM vai mudar (as faixas pendentes ja foram desenhadas); pode ser 0 */
    void (*vram)(void *ctx, uint16_t byte);
    /* linhas y0..y1 (inclusive): recorte, cor de fundo (BGR555) e Z = 0; apagada: preto */
    void (*faixa)(void *ctx, unsigned y0, unsigned y1, uint16_t fundo, int apagada);
    /* tile 8x8 com o canto em (x,y) na tela (pode sair dela; recorta na faixa atual).
     * bpp 2/4/8; indice = numero do tile no cache dessa profundidade (endereco/(8*bpp));
     * bloco = paleta: 2 bpp cgram[bloco*4..], 4 bpp cgram[bloco*16..], 8 bpp cgram[0..] */
    void (*tile)(void *ctx, int x, int y, unsigned bpp, unsigned indice, unsigned bloco,
                 unsigned hflip, unsigned vflip, unsigned z);
    /* linha pronta pelo desenhador de software (BGR555, 256 pontos, ja com brilho) */
    void (*linha_soft)(void *ctx, unsigned y, const uint8_t *bgr555);
    /* fim do quadro: OBJ (v3u: ponto CT32 pronto, cor de 8 bits por canal no formato do GS
     * e o Z no alfa; Z 0 = sem OBJ; tem_obj[y] = a linha tem algum, as outras ficam sem nada;
     * z_usados = bit z de cada Z usado) e o brilho de cada linha (0-14 escurece;
     * 15 = sem mudanca, tambem nas linhas de software) */
    void (*fim)(void *ctx, const uint32_t (*obj)[256], const uint8_t *tem_obj, uint32_t z_usados,
                const uint8_t *brilho_linha, const uint8_t *obj_gs, const GsJanela *janela);
    /* v4g: OBJ das linhas y0..y1 desenhados como sprites na camada de OBJ (no fim do lote, com a
     * VRAM e a CGRAM das faixas dele): as linhas y0..y1 da camada sao limpas e as celulas desenhadas
     * na ordem (a ultima ganha), so os pontos de cor != 0, com o Z no alfa. No fim do quadro as
     * linhas com obj_gs[y] = 1 ficam como estao; as outras sao refeitas (tem_obj/limpas). */
    void (*obj)(void *ctx, const GsObjCel *cel, unsigned n, unsigned y0, unsigned y1);
    /* v4n: mistura de cor com a cor fixa nas linhas y0..y1 da imagem das camadas (fundo e BG, antes
     * dos OBJ e do brilho): cada canal de 5 bits, sub = 1: max(0, ponto - cor); sub = 0: min(31,
     * ponto + cor). So quando todas as camadas BG da tela principal e o fundo tem a mistura e os OBJ
     * nao (desenho_gs.c, mistura_simples); pode ser 0 (essas linhas vao pelo software). */
    void (*mistura)(void *ctx, unsigned y0, unsigned y1, uint16_t cor, int sub);
    /* v4n: linhas y0..y1 da BG1 do modo 7, prontas (desenho_gs.c, como o mode7_pixel do desenhador):
     * cor[y][x] em BGR555 com o bit 15 ligado nos pontos que aparecem; vao para a imagem das
     * camadas com o Z z (teste de Z "maior", como os tiles). Pode ser 0 (modo 7 pelo software). */
    void (*linha_m7)(void *ctx, unsigned y0, unsigned y1, const uint16_t (*cor)[256], unsigned z);
} GsAlvo;

typedef struct GsInfo {
    unsigned long faixas, tiles, linhas_gs, linhas_soft, lotes, quadros;
    unsigned long linhas_obj_gs, linhas_obj_linha, celulas;   /* v4g: linhas com OBJ por sprites / linha a linha */
    unsigned long misturas;   /* v4n: trechos de linhas com a mistura pela cor fixa */
} GsInfo;

/* Liga o desenho pelo alvo no PPU (tambem_soft: o desenhador de software tambem desenha,
 * para comparar no teste). */
void gs_liga(JSV10_2Ppu *p, const GsAlvo *alvo, int tambem_soft);
void gs_desliga(JSV10_2Ppu *p);
const GsInfo *gs_info(void);

#ifdef __cplusplus
}
#endif
#endif
