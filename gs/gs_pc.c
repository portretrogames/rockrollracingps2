/* Alvo de teste no PC do desenho pelo GS: faz o que o GS vai fazer com a lista (Z
 * "maior", indice 0 transparente, recorte na faixa), lendo os tiles direto da VRAM, e
 * monta a imagem em BGR555 como o framebuffer do PPU, com o brilho exato (c*b/15).
 * Serve para conferir a lista contra o desenhador de software ponto a ponto. */
#include <string.h>
#include "gs_pc.h"

static struct {
    const JSV10_2Ppu *p;
    uint16_t cor[GS_LINHAS][256];
    uint8_t z[GS_LINHAS][256];
    unsigned y0, y1;
    uint16_t oc[GS_LINHAS][256];   /* v4g: camada de OBJ pelos sprites (cor e Z; Z 0 = vazio) */
    uint8_t oz[GS_LINHAS][256];
} P;

uint8_t gs_pc_imagem[GS_LINHAS * 512];

static void pc_lote(void *ctx, const JSV10_2Ppu *p) { (void)ctx; P.p = p; }

static void pc_faixa(void *ctx, unsigned y0, unsigned y1, uint16_t fundo, int apagada) {
    unsigned y, x;
    (void)ctx;
    P.y0 = y0; P.y1 = y1;
    for (y = y0; y <= y1; y++)
        for (x = 0; x < 256u; x++) { P.cor[y][x] = apagada ? 0u : fundo; P.z[y][x] = apagada ? 255u : 0u; }
}

static unsigned indice_ponto(const uint8_t *vram, unsigned bpp, unsigned indice, unsigned row, unsigned col) {
    uint32_t base = indice * 8u * bpp;
    unsigned plane, c = 0, bit = 7u - col;
    for (plane = 0; plane < bpp; plane++) {
        uint8_t b = vram[(base + row * 2u + (plane >> 1) * 16u + (plane & 1u)) & 0xffffu];
        c |= ((b >> bit) & 1u) << plane;
    }
    return c;
}

static void pc_tile(void *ctx, int x, int y, unsigned bpp, unsigned indice, unsigned bloco,
                    unsigned hflip, unsigned vflip, unsigned z) {
    int py, px;
    (void)ctx;
    for (py = 0; py < 8; py++) {
        int sy = y + py;
        if (sy < (int)P.y0 || sy > (int)P.y1) continue;
        for (px = 0; px < 8; px++) {
            int sx = x + px;
            unsigned c;
            if (sx < 0 || sx > 255) continue;
            c = indice_ponto(P.p->vram, bpp, indice, vflip ? 7u - (unsigned)py : (unsigned)py, hflip ? 7u - (unsigned)px : (unsigned)px);
            if (!c || z <= P.z[sy][sx]) continue;
            P.z[sy][sx] = (uint8_t)z;
            P.cor[sy][sx] = (uint16_t)(P.p->cgram[(bpp == 2u ? bloco * 4u + c : bpp == 4u ? bloco * 16u + c : c) & 255u] & 0x7fffu);
        }
    }
}

static void pc_soft(void *ctx, unsigned y, const uint8_t *l) {
    unsigned x;
    (void)ctx;
    for (x = 0; x < 256u; x++) { P.cor[y][x] = (uint16_t)(l[x * 2u] | (l[x * 2u + 1u] << 8)); P.z[y][x] = 255u; }
}

/* v4g: o que o GS faz no p_obj (gs_ps2.c): limpa as linhas e desenha as celulas na ordem */
static void pc_obj(void *ctx, const GsObjCel *cel, unsigned n, unsigned y0, unsigned y1) {
    unsigned k, y;
    (void)ctx;
    if (y0 > y1 || y1 >= GS_LINHAS) return;
    for (y = y0; y <= y1; y++) memset(P.oz[y], 0, 256);
    for (k = 0; k < n; k++) {
        const GsObjCel *c = &cel[k];
        int py, px;
        for (py = 0; py < 8; py++) {
            const int sy = c->y + py;
            if (sy < (int)y0 || sy > (int)y1) continue;
            for (px = 0; px < 8; px++) {
                const int sx = c->x + px;
                unsigned i;
                if (sx < 0 || sx > 255) continue;
                i = indice_ponto(P.p->vram, 4u, c->tile, c->vf ? 7u - (unsigned)py : (unsigned)py, c->hf ? 7u - (unsigned)px : (unsigned)px);
                if (!i) continue;
                P.oc[sy][sx] = (uint16_t)(P.p->cgram[128u + (c->pal & 7u) * 16u + i] & 0x7fffu);
                P.oz[sy][sx] = c->z;
            }
        }
    }
}

static void pc_fim(void *ctx, const uint32_t (*obj)[256], const uint8_t *tem, uint32_t usados, const uint8_t *br,
                   const uint8_t *obj_gs, const GsJanela *jan) {
    unsigned y, x;
    (void)ctx; (void)usados;
    for (y = 0; y < GS_LINHAS; y++) {
        unsigned b = br[y];
        for (x = 0; x < 256u; x++) {
            uint16_t c = P.cor[y][x];
            if (obj_gs[y]) {
                if (P.oz[y][x] && P.oz[y][x] > P.z[y][x]) c = P.oc[y][x];
            } else if (tem[y]) {   /* v3u: CT32 do GS com o Z no alfa; volta ao BGR555 (os 5 bits de cima) */
                const uint32_t o = obj[y][x];
                const unsigned z = o >> 24;
                if (z && z > P.z[y][x]) c = (uint16_t)(((o >> 3) & 31u) | (((o >> 11) & 31u) << 5) | (((o >> 19) & 31u) << 10));
            }
            if (jan[y].modo) {   /* v4n: onde a janela esconde as camadas fica a cor de fundo */
                const int dentro = x >= jan[y].l && x <= jan[y].r;
                if ((jan[y].modo == 1u) != dentro) c = jan[y].cor;
            }
            if (b != 15u) c = (uint16_t)(((c & 31u) * b / 15u) | ((((c >> 5) & 31u) * b / 15u) << 5) | ((((c >> 10) & 31u) * b / 15u) << 10));
            gs_pc_imagem[(y * 256u + x) * 2u] = (uint8_t)c;
            gs_pc_imagem[(y * 256u + x) * 2u + 1u] = (uint8_t)(c >> 8);
        }
    }
}

/* v4n: a mistura com a cor fixa na imagem das camadas (o mesmo do csub/cadd do desenhador, sem metade) */
static void pc_mistura(void *ctx, unsigned y0, unsigned y1, uint16_t cor, int sub) {
    unsigned y, x, k;
    (void)ctx;
    for (y = y0; y <= y1 && y < GS_LINHAS; y++)
        for (x = 0; x < 256u; x++) {
            const uint16_t c = P.cor[y][x];
            uint16_t r = 0;
            for (k = 0; k < 15u; k += 5u) {
                int v = (int)((c >> k) & 31u) + (sub ? -(int)((cor >> k) & 31u) : (int)((cor >> k) & 31u));
                if (v < 0) v = 0;
                if (v > 31) v = 31;
                r |= (uint16_t)(v << k);
            }
            P.cor[y][x] = r;
        }
}

/* v4n: linhas do modo 7 prontas (bit 15 = aparece), com o Z "maior" como os tiles */
static void pc_m7(void *ctx, unsigned y0, unsigned y1, const uint16_t (*cor)[256], unsigned z) {
    unsigned y, x;
    (void)ctx;
    for (y = y0; y <= y1 && y < GS_LINHAS; y++)
        for (x = 0; x < 256u; x++) {
            const uint16_t c = cor[y][x];
            if (!(c & 0x8000u) || z <= P.z[y][x]) continue;
            P.z[y][x] = (uint8_t)z;
            P.cor[y][x] = (uint16_t)(c & 0x7fffu);
        }
}

const GsAlvo gs_pc_alvo = { 0, pc_lote, 0, pc_faixa, pc_tile, pc_soft, pc_fim, pc_obj, pc_mistura, pc_m7 };
