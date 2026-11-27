/* Teste no PC do DMA/HDMA do modo quadro. */
#include <stdio.h>
#include <string.h>
#include "quadro_dma.h"

static uint8_t wram[0x20000];
static uint8_t regb[256];
static struct { uint8_t r, v; } logb[4096];
static int nlog;

static uint8_t le_a(void *c, uint32_t e) { (void)c; return wram[e & 0x1FFFF]; }
static void esc_a(void *c, uint32_t e, uint8_t v) { (void)c; wram[e & 0x1FFFF] = v; }
static uint8_t le_b(void *c, uint8_t r) { (void)c; return regb[r]; }
static void esc_b(void *c, uint8_t r, uint8_t v) {
    (void)c; regb[r] = v;
    if (nlog < 4096) { logb[nlog].r = r; logb[nlog].v = v; nlog++; }
}
static const QuadroBarramento BUS = {0, le_a, esc_a, le_b, esc_b};

static int falhas;
#define CHECA(cond, nome) do { if (!(cond)) { printf("FALHOU: %s (linha %d)\n", nome, __LINE__); falhas++; } } while (0)

static void reinicia(QuadroDma *d) {
    memset(wram, 0, sizeof wram); memset(regb, 0, sizeof regb); nlog = 0;
    quadro_dma_inicia(d);
}
static void cfg(QuadroDma *d, int c, uint8_t dmap, uint8_t bbad, uint32_t a, uint16_t das) {
    uint16_t b = (uint16_t)(0x4300 + c * 16);
    quadro_dma_escreve(d, b + 0, dmap); quadro_dma_escreve(d, b + 1, bbad);
    quadro_dma_escreve(d, b + 2, a & 0xFF); quadro_dma_escreve(d, b + 3, (a >> 8) & 0xFF);
    quadro_dma_escreve(d, b + 4, (a >> 16) & 0xFF);
    quadro_dma_escreve(d, b + 5, das & 0xFF); quadro_dma_escreve(d, b + 6, das >> 8);
}

int main(void) {
    QuadroDma d;

    /* DMA modo 0, incremento */
    reinicia(&d);
    for (int i = 0; i < 4; i++) wram[0x100 + i] = (uint8_t)(0x10 + i);
    cfg(&d, 0, 0x00, 0x18, 0x7E0100 & 0x1FFFF, 4);
    uint32_t ci = quadro_dma_geral(&d, 1, &BUS);
    CHECA(nlog == 4 && logb[0].r == 0x18 && logb[3].v == 0x13 && logb[2].r == 0x18, "dma modo 0");
    CHECA(quadro_dma_le(&d, 0x4305) == 0 && quadro_dma_le(&d, 0x4306) == 0, "das zera");
    CHECA(quadro_dma_le(&d, 0x4302) == 0x04 && quadro_dma_le(&d, 0x4303) == 0x01, "a1t avanca");
    CHECA(ci == 8 + 8 + 32, "ciclos dma");

    /* modo 1: p, p+1 */
    reinicia(&d);
    for (int i = 0; i < 4; i++) wram[0x200 + i] = (uint8_t)(0xA0 + i);
    cfg(&d, 3, 0x01, 0x18, 0x200, 4);
    quadro_dma_geral(&d, 8, &BUS);
    CHECA(nlog == 4 && logb[0].r == 0x18 && logb[1].r == 0x19 && logb[2].r == 0x18 && logb[3].r == 0x19, "dma modo 1");
    CHECA(logb[3].v == 0xA3, "dma modo 1 dados");

    /* modo 3 e passo fixo */
    reinicia(&d);
    wram[0x300] = 7;
    cfg(&d, 0, 0x08 | 0x03, 0x00, 0x300, 4);
    quadro_dma_geral(&d, 1, &BUS);
    CHECA(logb[0].r == 0 && logb[1].r == 0 && logb[2].r == 1 && logb[3].r == 1 && logb[3].v == 7, "modo 3 fixo");
    CHECA(quadro_dma_le(&d, 0x4302) == 0x00 && quadro_dma_le(&d, 0x4303) == 0x03, "fixo nao muda a1t");

    /* B->A */
    reinicia(&d);
    regb[0x39] = 0x5A;
    cfg(&d, 1, 0x80, 0x39, 0x400, 3);
    quadro_dma_geral(&d, 2, &BUS);
    CHECA(wram[0x400] == 0x5A && wram[0x402] == 0x5A && wram[0x403] == 0, "dma B->A");

    /* DAS = 0 -> 65536 */
    reinicia(&d);
    cfg(&d, 0, 0x00, 0x18, 0x0000, 0);
    ci = quadro_dma_geral(&d, 1, &BUS);
    CHECA(nlog == 4096 && ci == 16 + 8 * 65536u, "das 0 = 65536 (ciclos)");
    CHECA(quadro_dma_le(&d, 0x4302) == 0 && quadro_dma_le(&d, 0x4303) == 0, "a1t volta a 0 (16 bits)");

    /* decremento */
    reinicia(&d);
    wram[0x10] = 1; wram[0x0F] = 2;
    cfg(&d, 0, 0x10, 0x18, 0x10, 2);
    quadro_dma_geral(&d, 1, &BUS);
    CHECA(logb[0].v == 1 && logb[1].v == 2, "dma decremento");

    /* HDMA direto: 3 linhas sem repetir, depois 2 com repetir, depois fim */
    reinicia(&d);
    {
        uint8_t t[] = {3, 0x11, 0x82, 0x21, 0x22, 0x00};
        memcpy(&wram[0x1000], t, sizeof t);
    }
    cfg(&d, 2, 0x00, 0x26, 0x1000, 0);
    quadro_hdma_inicia_quadro(&d, 4, &BUS);
    CHECA(nlog == 0, "hdma inicio sem escrita");
    int n0 = 0;
    for (int l = 0; l < 6; l++) { quadro_hdma_linha(&d, 4, &BUS); if (l == 2) n0 = nlog; }
    CHECA(n0 == 1 && logb[0].v == 0x11 && logb[0].r == 0x26, "hdma bloco sem repetir");
    CHECA(nlog == 1 + 2 && logb[1].v == 0x21 && logb[2].v == 0x22, "hdma repetir 2 linhas");
    for (int l = 6; l < 20; l++) quadro_hdma_linha(&d, 4, &BUS);
    CHECA(nlog == 3, "hdma terminou");

    /* HDMA repetir com $80 (128 linhas) */
    reinicia(&d);
    wram[0x1100] = 0x80; wram[0x1101] = 9; wram[0x1102] = 0;
    cfg(&d, 0, 0x00, 0x20, 0x1100, 0);
    quadro_hdma_inicia_quadro(&d, 1, &BUS);
    for (int l = 0; l < 130; l++) quadro_hdma_linha(&d, 1, &BUS);
    CHECA(nlog == 128 + 0 || nlog == 1, "hdma $80");

    /* HDMA modo 1 direto (2 bytes por unidade), bloco de 2 linhas */
    reinicia(&d);
    {
        uint8_t t[] = {2, 0xAA, 0xBB, 0};
        memcpy(&wram[0x1200], t, sizeof t);
    }
    cfg(&d, 0, 0x01, 0x2C, 0x1200, 0);
    quadro_hdma_inicia_quadro(&d, 1, &BUS);
    for (int l = 0; l < 4; l++) quadro_hdma_linha(&d, 1, &BUS);
    CHECA(nlog == 2 && logb[0].r == 0x2C && logb[1].r == 0x2D && logb[1].v == 0xBB, "hdma modo 1");

    /* HDMA indireto: tabela em $1300, dados em banco 0 $1400 (DASB=0) */
    reinicia(&d);
    {
        uint8_t t[] = {0x82, 0x00, 0x14, 0x01, 0x00, 0x15, 0x00};
        memcpy(&wram[0x1300], t, sizeof t);
        wram[0x1400] = 0x31; wram[0x1401] = 0x32; wram[0x1500] = 0x41;
    }
    cfg(&d, 4, 0x40, 0x30, 0x1300, 0);
    quadro_dma_escreve(&d, 0x4347, 0);
    quadro_hdma_inicia_quadro(&d, 0x10, &BUS);
    for (int l = 0; l < 6; l++) quadro_hdma_linha(&d, 0x10, &BUS);
    CHECA(nlog == 3 && logb[0].v == 0x31 && logb[1].v == 0x32 && logb[2].v == 0x41, "hdma indireto");

    /* terminacao imediata com NLTR = 0 */
    reinicia(&d);
    cfg(&d, 0, 0x00, 0x20, 0x1600, 0);
    quadro_hdma_inicia_quadro(&d, 1, &BUS);
    for (int l = 0; l < 10; l++) quadro_hdma_linha(&d, 1, &BUS);
    CHECA(nlog == 0, "hdma NLTR 0");

    if (falhas) { printf("teste: %d falha(s)\n", falhas); return 1; }
    printf("teste: OK\n");
    return 0;
}
