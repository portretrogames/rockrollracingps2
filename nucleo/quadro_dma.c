/* DMA e HDMA do SNES para o "modo quadro". Comportamento como em fullsnes/anomie. */
#include "quadro_dma.h"

#include <string.h>

#define DMAP(c)  (d->reg[c][0])
#define BBAD(c)  (d->reg[c][1])
#define A1T(c)   ((uint16_t)(d->reg[c][2] | (d->reg[c][3] << 8)))
#define A1B(c)   (d->reg[c][4])
#define DAS(c)   ((uint16_t)(d->reg[c][5] | (d->reg[c][6] << 8)))
#define DASB(c)  (d->reg[c][7])
#define A2A(c)   ((uint16_t)(d->reg[c][8] | (d->reg[c][9] << 8)))
#define NLTR(c)  (d->reg[c][10])

static const uint8_t k_desloc[8][4] = {
    {0, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 0, 0}, {0, 0, 1, 1},
    {0, 1, 2, 3}, {0, 1, 0, 1}, {0, 0, 0, 0}, {0, 0, 1, 1},
};
static const uint8_t k_tam[8] = {1, 2, 2, 4, 4, 4, 2, 4};

static void grava16(QuadroDma *d, int c, int base, uint16_t v) {
    d->reg[c][base] = (uint8_t)v;
    d->reg[c][base + 1] = (uint8_t)(v >> 8);
}

void quadro_dma_inicia(QuadroDma *d) {
    memset(d, 0, sizeof *d);
    /* power-on: os registros $43xx comecam em $FF */
    memset(d->reg, 0xFF, sizeof d->reg);
    for (int c = 0; c < 8; c++) d->hdma_terminado[c] = 1;
}

void quadro_dma_escreve(QuadroDma *d, uint16_t endereco, uint8_t v) {
    if (endereco < 0x4300 || endereco > 0x437F) return;
    d->reg[(endereco >> 4) & 7][endereco & 15] = v;
}

uint8_t quadro_dma_le(const QuadroDma *d, uint16_t endereco) {
    if (endereco < 0x4300 || endereco > 0x437F) return 0;
    return d->reg[(endereco >> 4) & 7][endereco & 15];
}

static int e_wram(uint32_t a) {
    uint8_t banco = (uint8_t)(a >> 16);
    uint16_t off = (uint16_t)a;
    return (banco & 0xFE) == 0x7E || ((banco <= 0x3F || (banco >= 0x80 && banco <= 0xBF)) && off <= 0x1FFF);
}

/* Um byte entre o barramento A (banco:off) e o B. WRAM <-> $2180 (a porta da propria
 * WRAM) nao funciona no SNES: A->B nao faz nada; B->A grava $FF (como o nucleo base). */
static void passa_byte(const QuadroBarramento *b, int b_para_a, uint32_t ea, uint8_t rb) {
    if (rb == 0x80 && e_wram(ea)) {
        if (b_para_a) b->escreve_a(b->ctx, ea, 0xFF);
        return;
    }
    if (b_para_a) b->escreve_a(b->ctx, ea, b->le_b(b->ctx, rb));
    else b->escreve_b(b->ctx, rb, b->le_a(b->ctx, ea));
}

uint32_t quadro_dma_geral(QuadroDma *d, uint8_t mascara, const QuadroBarramento *b) {
    uint32_t ciclos = 0;
    if (!mascara) return 0;
    ciclos += 8;
    for (int c = 0; c < 8; c++) {
        if (!(mascara & (1u << c))) continue;
        uint8_t dmap = DMAP(c);
        int b_para_a = (dmap >> 7) & 1;
        int passo = (dmap & 0x08) ? 0 : ((dmap & 0x10) ? -1 : 1);
        const uint8_t *desl = k_desloc[dmap & 7];
        uint32_t resta = DAS(c) ? DAS(c) : 65536u;
        uint16_t a = A1T(c);
        uint32_t banco = (uint32_t)A1B(c) << 16;
        uint32_t i = 0;
        ciclos += 8 + 8 * resta;
        while (resta--) {
            passa_byte(b, b_para_a, banco | a, (uint8_t)(BBAD(c) + desl[i & (k_tam[dmap & 7] - 1)]));
            i++;
            a = (uint16_t)(a + passo);
        }
        grava16(d, c, 2, a);
        grava16(d, c, 5, 0);
    }
    return ciclos;
}

/* Le o proximo contador de linhas (e o endereco indireto) da tabela. */
static uint32_t hdma_le_contador(QuadroDma *d, int c, const QuadroBarramento *b) {
    uint32_t ciclos = 8;
    uint16_t a2a = A2A(c);
    uint8_t n = b->le_a(b->ctx, ((uint32_t)A1B(c) << 16) | a2a);
    a2a++;
    NLTR(c) = n;
    if (n == 0) {
        d->hdma_terminado[c] = 1;
    } else if (DMAP(c) & 0x40) {
        uint8_t lo = b->le_a(b->ctx, ((uint32_t)A1B(c) << 16) | a2a);
        a2a++;
        uint8_t hi = b->le_a(b->ctx, ((uint32_t)A1B(c) << 16) | a2a);
        a2a++;
        grava16(d, c, 5, (uint16_t)(lo | (hi << 8)));
        ciclos += 16;
    }
    grava16(d, c, 8, a2a);
    d->hdma_transfere[c] = 1;
    return ciclos;
}

void quadro_hdma_inicia_quadro(QuadroDma *d, uint8_t hdmaen, const QuadroBarramento *b) {
    for (int c = 0; c < 8; c++) {
        d->hdma_terminado[c] = 1;
        d->hdma_transfere[c] = 0;
        if (!(hdmaen & (1u << c))) continue;
        d->hdma_terminado[c] = 0;
        grava16(d, c, 8, A1T(c));
        hdma_le_contador(d, c, b);
    }
}

uint32_t quadro_hdma_linha(QuadroDma *d, uint8_t hdmaen, const QuadroBarramento *b) {
    uint32_t ciclos = 0;
    int ativo = 0;
    for (int c = 0; c < 8; c++) {
        if (!(hdmaen & (1u << c)) || d->hdma_terminado[c]) continue;
        if (!ativo) { ativo = 1; ciclos += 18; }
        ciclos += 8;
        uint8_t dmap = DMAP(c);
        if (d->hdma_transfere[c]) {
            int indireto = (dmap >> 6) & 1;
            int b_para_a = (dmap >> 7) & 1;
            const uint8_t *desl = k_desloc[dmap & 7];
            uint32_t banco = indireto ? ((uint32_t)DASB(c) << 16) : ((uint32_t)A1B(c) << 16);
            uint16_t p = indireto ? DAS(c) : A2A(c);
            for (int i = 0; i < k_tam[dmap & 7]; i++) {
                passa_byte(b, b_para_a, banco | p, (uint8_t)(BBAD(c) + desl[i]));
                p++;
                ciclos += 8;
            }
            grava16(d, c, indireto ? 5 : 8, p);
        }
        /* contador de 8 bits: decrementa e so entao olha o bit 7 (repete) e os 7 de baixo
         * ($80 = 128 linhas com uma transferencia so, como no SNES) */
        uint8_t n = (uint8_t)(NLTR(c) - 1u);
        NLTR(c) = n;
        if ((n & 0x7F) == 0) {
            ciclos += hdma_le_contador(d, c, b);
        } else {
            d->hdma_transfere[c] = (n & 0x80) ? 1 : 0;
        }
    }
    return ciclos;
}
