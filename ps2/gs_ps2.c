/* Alvo do desenho pelo GS no PS2 (veja gs_ps2.h e gs/desenho_gs.h).
 *
 * VRAM do GS (cada area numa pagina de 8 KB):
 *   Z 32 bits 256x224 (mesma familia do quadro CT32); caches de tiles: 2 bpp PSMT4 512x512 (64 tiles por linha; com
 *   1024 linhas o V passava dos 14 bits), 4 bpp PSMT4 256x512 e 8 bpp PSMT8 256x256 (32
 *   por linha); CLUTs CT32 64x64
 *   (um bloco de 8x8 por paleta de 16; o de 256 cores nos blocos 40-43); OBJ CT32 256x224.
 * Os tiles da VRAM do SNES sao convertidos aqui (no EE) so nas linhas de tiles que
 * mudaram; a CGRAM vira as CLUTs quando muda (indice 0 com alfa 0 = transparente).
 * Teste de Z "maior" com o Z = prioridade do SNES; teste de alfa tira o transparente. */
#include <stdio.h>
#include "log.h"
#include <string.h>
#include <kernel.h>
#include "gs_ps2.h"
#include "medida.h"   /* v4l: -DRNRR_MEDE_PARTES mede a espera do canal do GIF */
/* o gsKit (dmaKit) e o ps2sdk definem os mesmos numeros de canal */
#undef DMA_CHANNEL_VIF0
#undef DMA_CHANNEL_VIF1
#undef DMA_CHANNEL_GIF
#undef DMA_CHANNEL_fromIPU
#undef DMA_CHANNEL_toIPU
#undef DMA_CHANNEL_SIF0
#undef DMA_CHANNEL_SIF1
#undef DMA_CHANNEL_SIF2
#undef DMA_CHANNEL_fromSPR
#undef DMA_CHANNEL_toSPR
#include <dma.h>

typedef unsigned long long u64x;

/* registradores do GS (contexto 2 onde ha dois) */
enum {
    R_PRIM = 0x00, R_RGBAQ = 0x01, R_UV = 0x03, R_XYZ2 = 0x05, R_TEX0_2 = 0x07, R_CLAMP_2 = 0x09,
    R_TEX1_2 = 0x15, R_XYOFFSET_2 = 0x19, R_TEXFLUSH = 0x3f, R_SCISSOR_2 = 0x41, R_ALPHA_2 = 0x43,
    R_TEST_2 = 0x48, R_FRAME_2 = 0x4d, R_ZBUF_2 = 0x4f, R_BITBLTBUF = 0x50, R_TRXPOS = 0x51,
    R_TRXREG = 0x52, R_TRXDIR = 0x53, R_COLCLAMP = 0x46
};
enum { PSM_CT32 = 0x00, PSM_T8 = 0x13, PSM_T4 = 0x14, PSMZ_32 = 0x00 };
enum { ATST_EQUAL = 4, ATST_GREATER = 6, ZTST_ALWAYS = 1, ZTST_GREATER = 3 };

#define TAG(nloop, eop, flg, nreg) ((u64x)(nloop) | ((u64x)(eop) << 15) | ((u64x)(flg) << 58) | ((u64x)(nreg) << 60))
#define TEX0(tbp, tbw, psm, tw, th, cbp, cld) \
    ((u64x)(tbp) | ((u64x)(tbw) << 14) | ((u64x)(psm) << 20) | ((u64x)(tw) << 26) | ((u64x)(th) << 30) | \
     (1ull << 34) /* TCC */ | (1ull << 35) /* DECAL */ | ((u64x)(cbp) << 37) | ((u64x)(cld) << 61))
/* v4g: OBJ com MODULATE (cor do texel; alfa = texel * RGBAQ / 128 = o Z do OBJ) */
#define TEX0M(tbp, tbw, psm, tw, th, cbp) \
    ((u64x)(tbp) | ((u64x)(tbw) << 14) | ((u64x)(psm) << 20) | ((u64x)(tw) << 26) | ((u64x)(th) << 30) | \
     (1ull << 34) /* TCC */ | ((u64x)(cbp) << 37) | (1ull << 61) /* CLD */)
#define TEST(ate, atst, aref, zte, ztst) \
    ((u64x)(ate) | ((u64x)(atst) << 1) | ((u64x)(aref) << 4) | ((u64x)(zte) << 16) | ((u64x)(ztst) << 17))
#define PRIM_SPRITE(tme, abe) (6ull | ((u64x)(tme) << 4) | ((u64x)(abe) << 6) | (1ull << 8) | (1ull << 9))
#define XYZ(x, y, z) ((u64x)(((2048 + (x)) << 4) & 0xffff) | ((u64x)(((2048 + (y)) << 4) & 0xffff) << 16) | ((u64x)(z) << 32))
#define UV(u, v) ((u64x)((u) & 0x3fff) | ((u64x)((v) & 0x3fff) << 16))
#define SCISSOR(x0, x1, y0, y1) ((u64x)(x0) | ((u64x)(x1) << 16) | ((u64x)(y0) << 32) | ((u64x)(y1) << 48))

/* pacote do GIF. v4l: dois pacotes alternados: um vai ao GIF pela DMA enquanto o EE monta o
 * outro (antes o EE esperava a DMA terminar a cada envio: ~0,4 ms por imagem no 2P). */
enum { PAC_QW = 49152 };
static u64x g_pacs[2][PAC_QW * 2] __attribute__((aligned(64)));
static u64x *g_pac = g_pacs[0];
static unsigned g_pac_i;      /* o pacote que esta sendo montado */
static bool g_em_voo;         /* um envio pode ainda estar na DMA */
static bool g_devolver;       /* falta devolver o contexto ao gsKit (gs_ps2_devolve) */
static unsigned g_n;          /* em u64 */
static unsigned g_ad;         /* inicio do bloco A+D aberto (+1), 0 = nenhum */
static bool g_falhou;

static struct {
    bool pronto;
    uint32_t alvo, z, c2, c4, c8, clut, obj, m7;    /* enderecos em bytes (v4n: m7 = linhas do modo 7) */
    uint8_t m2[512][256] __attribute__((aligned(16)));   /* caches no EE (mesmo formato do GS) */
    uint8_t m4[512][128] __attribute__((aligned(16)));
    uint8_t m8[256][256] __attribute__((aligned(16)));
    uint8_t sujo2[4096 / 8], sujo4[2048 / 8], sujo8[1024 / 8];
    uint8_t lsujo2[64], lsujo4[64], lsujo8[32];
    uint16_t cgram[256];
    bool cgram_ok;
    uint32_t clutimg[64 * 64];
    /* tiles da faixa atual, por grupo de paleta (0-31: 2 bpp bloco; 32-39: 4 bpp; 40: 8 bpp) */
    struct { int16_t x, y; uint16_t t; uint8_t g, f; } tl[4096];
    unsigned ntl;
    bool faixa_aberta;
    uint8_t soft[GS_LINHAS];
    uint32_t softpix[GS_LINHAS][256];
} S __attribute__((aligned(64)));

static GSGLOBAL *g_gs;
static uint32_t g_esp4[256];   /* bit (7-k) do byte no bit 0 do nibble k */
static u64x g_esp8[256];       /* bit (7-k) do byte no bit 0 do byte k */
static uint8_t g_bloco_x[32], g_bloco_y[32];

static uint32_t cor32(uint16_t c, unsigned a) {
    unsigned r = c & 31u, g = (c >> 5) & 31u, b = (c >> 10) & 31u;
    r = (r << 3) | (r >> 2); g = (g << 3) | (g >> 2); b = (b << 3) | (b >> 2);
    return r | (g << 8) | (b << 16) | ((uint32_t)a << 24);
}

/* ---------------------------------------------------------------- pacote --- */
static void envia(void) {
    if (g_falhou) { g_n = 0; g_ad = 0; return; }   /* revisao v4f: canal parado: nada mais vai ao GIF */
    if (g_ad) { g_pac[g_ad - 1u] |= (u64x)((g_n - g_ad - 1u) / 2u); g_ad = 0; }
    if (!g_n) return;
    g_pac[g_n++] = TAG(0, 1, 0, 0); g_pac[g_n++] = 0;   /* fim do pacote (EOP) */
    FlushCache(0);
    /* espera limitada (~1 s) pelo envio anterior: se o GIF nao andar, o desenho volta ao software
     * (main.c). v4l: sem esperar este envio terminar (o proximo pacote e o outro buffer). */
    {
        int ok;
        MED_INI(tme);
        ok = dma_channel_wait(DMA_CHANNEL_GIF, 100000000) >= 0 &&
             dma_channel_send_normal(DMA_CHANNEL_GIF, g_pac, (int)(g_n / 2u), 0, 0) >= 0;
        MED_FIM(MED_GIF_ESPERA, tme);
        if (!ok) {
            /* revisao v4l: sem trocar de pacote (o outro pode estar preso na DMA); daqui em diante
             * nada mais e enviado e o desenho volta ao software (main.c) */
            if (!g_falhou) LOG("RNRR GS: o canal do GIF nao respondeu; desenho volta ao EE\n");
            g_falhou = true;
            g_n = 0;
            return;
        }
        g_em_voo = true;
    }
    g_pac_i ^= 1u;
    g_pac = g_pacs[g_pac_i];
    g_n = 0;
}
/* O gsKit alterna os dois contextos do GS a cada troca de tela: depois do nosso
 * desenho, o contexto 2 volta ao que o gsKit deixou (os valores ficam no GSGLOBAL;
 * FRAME e SCISSOR dos dois contextos o gsKit_setactive refaz). */
static void ad(unsigned reg, u64x v);
static void fecha_ad(void);
static void restaura_gskit(void) {
    GSGLOBAL *g = g_gs;
    ad(R_TEST_2, GS_SETREG_TEST(g->Test->ATE, g->Test->ATST, g->Test->AREF, g->Test->AFAIL,
                                g->Test->DATE, g->Test->DATM, g->Test->ZTE, g->Test->ZTST));
    ad(R_ZBUF_2, GS_SETREG_ZBUF(g->ZBuffer / 8192u, g->PSMZ, g->ZBuffering == GS_SETTING_ON ? 0 : 1));
    ad(R_XYOFFSET_2, GS_SETREG_XYOFFSET(g->OffsetX, g->OffsetY));
    ad(R_ALPHA_2, g->PrimAlpha);
    ad(R_CLAMP_2, GS_SETREG_CLAMP(g->Clamp->WMS, g->Clamp->WMT, g->Clamp->MINU, g->Clamp->MAXU,
                                  g->Clamp->MINV, g->Clamp->MAXV));
    ad(R_TEX1_2, 0);
    fecha_ad();
}
static void envia(void);
/* v4l: o contexto volta ao gsKit (gsKit_setactive, que tambem manda pelo GIF) so no gs_ps2_devolve,
 * antes de o main.c usar o gsKit: assim o envio do quadro corre na DMA enquanto o jogo segue. */
static void envia_e_devolve(void) {
    restaura_gskit();
    envia();
    g_devolver = true;
}
void gs_ps2_devolve(void) {
    if (g_em_voo) {
        MED_INI(tme);
        if (!g_falhou && dma_channel_wait(DMA_CHANNEL_GIF, 100000000) < 0) {
            LOG("RNRR GS: o canal do GIF nao respondeu; desenho volta ao EE\n");
            g_falhou = true;
        }
        MED_FIM(MED_GIF_ESPERA, tme);
        g_em_voo = false;
    }
    if (g_devolver) {
        g_devolver = false;
        if (!g_falhou) gsKit_setactive(g_gs);   /* revisao v4f: com o GIF parado o gsKit esperaria sem prazo */
    }
}
static void cabe(unsigned qw) { if (g_n / 2u + qw + 16u > PAC_QW) envia(); }
static void ad(unsigned reg, u64x v) {
    if (g_n / 2u + 20u > PAC_QW) envia();
    /* revisao geral 03/12: o NLOOP do GIFtag tem 15 bits (o bit 15 e o EOP); um bloco A+D com
     * 32.767 registros fecha e abre outro (muitos sprites numa faixa so; nao acontece no jogo hoje) */
    if (g_ad && (g_n - g_ad - 1u) / 2u >= 32767u) fecha_ad();
    if (!g_ad) { g_pac[g_n++] = TAG(0, 0, 0, 1); g_pac[g_n++] = 0xe; g_ad = g_n - 1u; }
    g_pac[g_n++] = v; g_pac[g_n++] = reg;
}
static void fecha_ad(void) {
    if (g_ad) { g_pac[g_ad - 1u] |= (u64x)((g_n - g_ad - 1u) / 2u); g_ad = 0; }
}
/* Transferencia da memoria do EE para a do GS; devolve onde escrever os dados (qw). */
static u64x *imagem(uint32_t dbp, unsigned dbw, unsigned psm, unsigned x, unsigned y, unsigned w, unsigned h, unsigned qw) {
    u64x *d;
    fecha_ad();
    cabe(qw + 24u);   /* TRXDIR e os dados no mesmo pacote */
    ad(R_BITBLTBUF, ((u64x)dbp << 32) | ((u64x)dbw << 48) | ((u64x)psm << 56));
    ad(R_TRXPOS, ((u64x)x << 32) | ((u64x)y << 48));
    ad(R_TRXREG, (u64x)w | ((u64x)h << 32));
    ad(R_TRXDIR, 0);
    fecha_ad();
    g_pac[g_n++] = TAG(qw, 0, 2, 0); g_pac[g_n++] = 0;
    d = &g_pac[g_n];
    g_n += qw * 2u;
    return d;
}

/* ------------------------------------------------------------ preparo --- */
bool gs_ps2_prepara(GSGLOBAL *gs, uint32_t alvo) {
    /* numero de cada bloco 8x8 numa pagina PSMCT32 (8 x 4 blocos), como o GS guarda (manual do
     * GS; o mesmo do PCSX2). v3x: a tabela antiga so acertava os blocos 0-7 (paletas de 4 bpp);
     * do 8 em diante (paletas de 2 bpp e a de 8 bpp) as cores saiam de outra paleta (o HUD lilas). */
    static const uint8_t bl[4][8] = {{0,1,4,5,16,17,20,21},{2,3,6,7,18,19,22,23},{8,9,12,13,24,25,28,29},{10,11,14,15,26,27,30,31}};
    uint32_t base, tam, a;
    unsigned b, k, x, y;
    S.pronto = false;
    g_gs = gs;
    if (alvo & 8191u) return false;
    /* Z 224 KB, 2 bpp 128 KB, 4 bpp 64 KB, 8 bpp 64 KB, CLUT 16 KB, OBJ 224 KB, modo 7 224 KB (v4n) */
    tam = 229376u + 131072u + 65536u + 65536u + 16384u + 229376u + 229376u;
    base = gsKit_vram_alloc(gs, tam + 8192u, GSKIT_ALLOC_USERBUFFER);
    if (base == GSKIT_ALLOC_ERROR) return false;
    a = (base + 8191u) & ~8191u;
    S.alvo = alvo; S.z = a; a += 229376u; S.c2 = a; a += 131072u; S.c4 = a; a += 65536u;
    S.c8 = a; a += 65536u; S.clut = a; a += 16384u; S.obj = a; a += 229376u; S.m7 = a;
    for (b = 0; b < 256u; b++) {
        uint32_t v = 0; u64x w = 0;
        for (k = 0; k < 8u; k++) { v |= (uint32_t)((b >> (7u - k)) & 1u) << (4u * k); w |= (u64x)((b >> (7u - k)) & 1u) << (8u * k); }
        g_esp4[b] = v; g_esp8[b] = w;
    }
    for (y = 0; y < 4u; y++) for (x = 0; x < 8u; x++) { g_bloco_x[bl[y][x]] = (uint8_t)x; g_bloco_y[bl[y][x]] = (uint8_t)y; }
    memset(S.sujo2, 0xff, sizeof(S.sujo2)); memset(S.sujo4, 0xff, sizeof(S.sujo4)); memset(S.sujo8, 0xff, sizeof(S.sujo8));
    memset(S.lsujo2, 1, sizeof(S.lsujo2)); memset(S.lsujo4, 1, sizeof(S.lsujo4)); memset(S.lsujo8, 1, sizeof(S.lsujo8));
    S.cgram_ok = false;
    S.ntl = 0; S.faixa_aberta = false;
    memset(S.soft, 0, sizeof(S.soft));
    /* revisao v4l: um envio ainda na DMA termina antes de o estado recomecar; se ele nao terminar,
     * nada e mexido (o pacote pode estar preso na DMA) e o desenho fica no software */
    if (g_em_voo) {
        if (dma_channel_wait(DMA_CHANNEL_GIF, 100000000) < 0) { g_falhou = true; return false; }
        g_em_voo = false;
    }
    g_n = 0; g_ad = 0;
    g_em_voo = false; g_devolver = false;
    g_pac_i = 0; g_pac = g_pacs[0];
    S.pronto = true;
    LOG("RNRR GS: alvo %lx z %lx c2 %lx c4 %lx c8 %lx clut %lx obj %lx fim %lx (VRAM do gsKit ate %lx)\n",
           (unsigned long)S.alvo, (unsigned long)S.z, (unsigned long)S.c2, (unsigned long)S.c4, (unsigned long)S.c8,
           (unsigned long)S.clut, (unsigned long)S.obj, (unsigned long)(S.m7 + 229376u), (unsigned long)gs->CurrentPointer);
    return true;
}

/* ------------------------------------------------------- caches de tiles --- */
static void p_vram(void *ctx, uint16_t byte) {
    unsigned u = byte >> 4;   /* 16 bytes = um tile de 2 bpp */
    (void)ctx;
    S.sujo2[u >> 3] |= (uint8_t)(1u << (u & 7u)); S.lsujo2[u >> 6] = 1;
    S.sujo4[(u >> 1) >> 3] |= (uint8_t)(1u << ((u >> 1) & 7u)); S.lsujo4[u >> 6] = 1;
    S.sujo8[(u >> 2) >> 3] |= (uint8_t)(1u << ((u >> 2) & 7u)); S.lsujo8[u >> 7] = 1;
}

static void converte(const uint8_t *vram) {
    unsigned row, t, r;
    for (row = 0; row < 64u; row++) {
        if (!S.lsujo2[row]) continue;
        for (t = row * 64u; t < row * 64u + 64u; t++) {
            const uint8_t *v = vram + t * 16u;
            if (!(S.sujo2[t >> 3] & (1u << (t & 7u)))) continue;
            for (r = 0; r < 8u; r++)
                *(uint32_t *)&S.m2[row * 8u + r][(t & 63u) * 4u] = g_esp4[v[r * 2u]] | (g_esp4[v[r * 2u + 1u]] << 1);
        }
        memset(&S.sujo2[row * 8u], 0, 8);
        memcpy(imagem(S.c2 / 256u, 8, PSM_T4, 0, row * 8u, 512, 8, 128), S.m2[row * 8u], 2048);
        S.lsujo2[row] = 0;
    }
    for (row = 0; row < 64u; row++) {
        if (!S.lsujo4[row]) continue;
        for (t = row * 32u; t < row * 32u + 32u; t++) {
            const uint8_t *v = vram + t * 32u;
            if (!(S.sujo4[t >> 3] & (1u << (t & 7u)))) continue;
            for (r = 0; r < 8u; r++)
                *(uint32_t *)&S.m4[row * 8u + r][(t & 31u) * 4u] = g_esp4[v[r * 2u]] | (g_esp4[v[r * 2u + 1u]] << 1) |
                    (g_esp4[v[16u + r * 2u]] << 2) | (g_esp4[v[16u + r * 2u + 1u]] << 3);
        }
        memset(&S.sujo4[row * 4u], 0, 4);
        memcpy(imagem(S.c4 / 256u, 4, PSM_T4, 0, row * 8u, 256, 8, 64), S.m4[row * 8u], 1024);
        S.lsujo4[row] = 0;
    }
    for (row = 0; row < 32u; row++) {
        if (!S.lsujo8[row]) continue;
        for (t = row * 32u; t < row * 32u + 32u; t++) {
            const uint8_t *v = vram + t * 64u;
            if (!(S.sujo8[t >> 3] & (1u << (t & 7u)))) continue;
            for (r = 0; r < 8u; r++) {
                u64x w = 0; unsigned pl;
                for (pl = 0; pl < 8u; pl++) w |= g_esp8[v[(pl >> 1) * 16u + r * 2u + (pl & 1u)]] << pl;
                memcpy(&S.m8[row * 8u + r][(t & 31u) * 8u], &w, 8);
            }
        }
        memset(&S.sujo8[row * 4u], 0, 4);
        memcpy(imagem(S.c8 / 256u, 4, PSM_T8, 0, row * 8u, 256, 8, 128), S.m8[row * 8u], 2048);
        S.lsujo8[row] = 0;
    }
}

/* bloco b (0-63) da imagem de CLUTs (64 pontos de largura = 2 paginas de 64x32) */
static uint32_t *clut_bloco(unsigned b) {
    unsigned x = g_bloco_x[b & 31u] * 8u, y = (b >> 5) * 32u + g_bloco_y[b & 31u] * 8u;
    return &S.clutimg[y * 64u + x];
}
static void cluts(const JSV10_2Ppu *p) {
    unsigned k, e;
    if (S.cgram_ok && !memcmp(S.cgram, p->cgram, sizeof(S.cgram))) return;
    memcpy(S.cgram, p->cgram, sizeof(S.cgram));
    S.cgram_ok = true;
    for (k = 0; k < 8u; k++) {          /* 4 bpp: paletas 0-7 nos blocos 0-7 */
        uint32_t *c = clut_bloco(k);
        for (e = 0; e < 16u; e++) c[(e >> 3) * 64u + (e & 7u)] = e ? cor32(S.cgram[k * 16u + e], 0x80) : 0;
    }
    for (k = 0; k < 32u; k++) {         /* 2 bpp: blocos de 4 cores 0-31 nos blocos 8-39 */
        uint32_t *c = clut_bloco(8u + k);
        for (e = 0; e < 16u; e++) c[(e >> 3) * 64u + (e & 7u)] = (e && e < 4u) ? cor32(S.cgram[k * 4u + e], 0x80) : 0;
    }
    for (k = 0; k < 8u; k++) {          /* v4g: paletas de OBJ 0-7 (cgram 128-255) nos blocos 44-51 */
        uint32_t *c = clut_bloco(44u + k);
        for (e = 0; e < 16u; e++) c[(e >> 3) * 64u + (e & 7u)] = e ? cor32(S.cgram[128u + k * 16u + e], 0x80) : 0;
    }
    {                                   /* 8 bpp: 16x16 nos blocos 40-43 (x 32, y 32), CSM1 */
        uint32_t *c = clut_bloco(40);
        for (e = 0; e < 256u; e++) {
            unsigned q = (e & 0xe7u) | ((e & 8u) << 1) | ((e & 0x10u) >> 1);
            c[(q >> 4) * 64u + (q & 15u)] = e ? cor32(S.cgram[e], 0x80) : 0;
        }
    }
    memcpy(imagem(S.clut / 256u, 1, PSM_CT32, 0, 0, 64, 64, 1024), S.clutimg, sizeof(S.clutimg));
}

/* -------------------------------------------------------------- desenho --- */
static void estado(void) {
    ad(R_FRAME_2, (u64x)(S.alvo / 8192u) | (4ull << 16) | ((u64x)PSM_CT32 << 24));
    ad(R_ZBUF_2, (u64x)(S.z / 8192u) | ((u64x)PSMZ_32 << 24));
    ad(R_XYOFFSET_2, (u64x)(2048 << 4) | ((u64x)(2048 << 4) << 32));
    ad(R_TEX1_2, 0);
    ad(R_CLAMP_2, 0);
    ad(R_COLCLAMP, 1);   /* v4n: a mistura (p_mistura) satura em 0 e 255 em vez de dar a volta */
}

static void fecha_faixa(void);
static void p_lote(void *ctx, const JSV10_2Ppu *p) {
    (void)ctx;
    if (!S.pronto) return;
    fecha_faixa();   /* os tiles da faixa anterior saem antes dos caches e CLUTs novos */
    estado();
    converte(p->vram);
    cluts(p);
    ad(R_TEXFLUSH, 0);
}

static void fecha_faixa(void) {
    unsigned cont[41], ini[41], i, g;
    static uint16_t ordem[4096];
    if (!S.faixa_aberta) return;
    S.faixa_aberta = false;
    if (!S.ntl) return;
    memset(cont, 0, sizeof(cont));
    for (i = 0; i < S.ntl; i++) cont[S.tl[i].g]++;
    for (g = 0, i = 0; g < 41u; g++) { ini[g] = i; i += cont[g]; }
    for (i = 0; i < S.ntl; i++) ordem[ini[S.tl[i].g]++] = (uint16_t)i;
    ad(R_TEST_2, TEST(1, ATST_GREATER, 0, 1, ZTST_GREATER));
    ad(R_PRIM, PRIM_SPRITE(1, 0));
    for (g = 0, i = 0; g < 41u; g++) {
        unsigned n = cont[g], k, cbp, tbp, psm, tbw, tw, th, sh;
        if (!n) continue;
        if (g < 32u) { tbp = S.c2 / 256u; psm = PSM_T4; tbw = 8; tw = 9; th = 9; sh = 6; cbp = S.clut / 256u + 8u + g; }
        else if (g < 40u) { tbp = S.c4 / 256u; psm = PSM_T4; tbw = 4; tw = 8; th = 9; sh = 5; cbp = S.clut / 256u + (g - 32u); }
        else { tbp = S.c8 / 256u; psm = PSM_T8; tbw = 4; tw = 8; th = 8; sh = 5; cbp = S.clut / 256u + 40u; }
        ad(R_TEX0_2, TEX0(tbp, tbw, psm, tw, th, cbp, 1));
        fecha_ad();
        cabe(n * 2u + 1u);
        g_pac[g_n++] = TAG(n, 0, 1, 4);
        g_pac[g_n++] = (u64x)R_UV | ((u64x)R_XYZ2 << 4) | ((u64x)R_UV << 8) | ((u64x)R_XYZ2 << 12);
        for (k = 0; k < n; k++, i++) {
            unsigned j = ordem[i], t = S.tl[j].t, z = S.tl[j].f >> 2;
            int x = S.tl[j].x, y = S.tl[j].y;
            /* o ponto k do sprite pega o texel u0 + k*(u1-u0)/8: comeca meio texel para
             * dentro e anda 8 texels. Espelhado anda para tras, e o fim ficaria negativo
             * no tile da borda: soma a largura (altura) da textura, que repete. */
            int u0 = (int)((t & ((1u << sh) - 1u)) * 8u) << 4, v0 = (int)((t >> sh) * 8u) << 4, u1, v1;
            if (S.tl[j].f & 1u) { u0 += (16 << tw) + 120; u1 = u0 - 128; } else { u0 += 8; u1 = u0 + 128; }
            if (S.tl[j].f & 2u) { v0 += (16 << th) + 120; v1 = v0 - 128; } else { v0 += 8; v1 = v0 + 128; }
            g_pac[g_n++] = UV(u0, v0); g_pac[g_n++] = XYZ(x, y, z);
            g_pac[g_n++] = UV(u1, v1); g_pac[g_n++] = XYZ(x + 8, y + 8, z);
        }
    }
    S.ntl = 0;
}

static void p_faixa(void *ctx, unsigned y0, unsigned y1, uint16_t fundo, int apagada) {
    (void)ctx;
    if (!S.pronto) return;
    fecha_faixa();
    ad(R_SCISSOR_2, SCISSOR(0, 255, y0, y1));
    ad(R_TEST_2, TEST(0, 0, 0, 1, ZTST_ALWAYS));
    ad(R_PRIM, PRIM_SPRITE(0, 0));
    ad(R_RGBAQ, apagada ? 0x80000000ull : (u64x)cor32(fundo, 0x80));
    ad(R_XYZ2, XYZ(0, (int)y0, apagada ? 255 : 0));
    ad(R_XYZ2, XYZ(256, (int)y1 + 1, apagada ? 255 : 0));
    S.faixa_aberta = true;
}

static void p_tile(void *ctx, int x, int y, unsigned bpp, unsigned indice, unsigned bloco,
                   unsigned hflip, unsigned vflip, unsigned z) {
    (void)ctx;
    if (!S.pronto || S.ntl >= 4096u) return;
    S.tl[S.ntl].x = (int16_t)x; S.tl[S.ntl].y = (int16_t)y; S.tl[S.ntl].t = (uint16_t)indice;
    S.tl[S.ntl].g = (uint8_t)(bpp == 2u ? (bloco & 31u) : bpp == 4u ? 32u + (bloco & 7u) : 40u);
    S.tl[S.ntl].f = (uint8_t)(hflip | (vflip << 1) | (z << 2));
    S.ntl++;
}

static void p_soft(void *ctx, unsigned y, const uint8_t *l) {
    unsigned x;
    (void)ctx;
    if (y >= GS_LINHAS) return;
    for (x = 0; x < 256u; x++) S.softpix[y][x] = cor32((uint16_t)(l[x * 2u] | (l[x * 2u + 1u] << 8)), 0x80);
    S.soft[y] = 1;
}

/* v4g: OBJ das linhas y0..y1 como sprites na camada de OBJ (S.obj, CT32 com o Z no alfa): limpa
 * as linhas e desenha as celulas na ordem (a ultima ganha), so texel de cor != 0 (alfa > 0) */
static void p_obj(void *ctx, const GsObjCel *cel, unsigned n, unsigned y0, unsigned y1) {
    unsigned k;
    int pal = -1, z = -1;
    (void)ctx;
    if (!S.pronto || y0 > y1 || y1 >= GS_LINHAS) return;
    fecha_faixa();
    ad(R_FRAME_2, (u64x)(S.obj / 8192u) | (4ull << 16) | ((u64x)PSM_CT32 << 24));
    ad(R_ZBUF_2, (u64x)(S.z / 8192u) | ((u64x)PSMZ_32 << 24) | (1ull << 32));   /* sem escrever Z */
    ad(R_SCISSOR_2, SCISSOR(0, 255, y0, y1));
    ad(R_TEST_2, TEST(0, 0, 0, 1, ZTST_ALWAYS));
    ad(R_PRIM, PRIM_SPRITE(0, 0));
    ad(R_RGBAQ, 0);
    ad(R_XYZ2, XYZ(0, (int)y0, 0));
    ad(R_XYZ2, XYZ(256, (int)y1 + 1, 0));
    ad(R_TEST_2, TEST(1, ATST_GREATER, 0, 1, ZTST_ALWAYS));
    ad(R_PRIM, PRIM_SPRITE(1, 0));
    for (k = 0; k < n; k++) {
        const GsObjCel *c = &cel[k];
        const unsigned t = c->tile;
        /* como os tiles de 4 bpp (fecha_faixa): meio texel para dentro; espelhado anda para tras */
        int u0 = (int)((t & 31u) * 8u) << 4, v0 = (int)((t >> 5) * 8u) << 4, u1, v1;
        if (c->pal != pal) { ad(R_TEX0_2, TEX0M(S.c4 / 256u, 4, PSM_T4, 8, 9, S.clut / 256u + 44u + (c->pal & 7u))); pal = c->pal; }
        if (c->z != z) { ad(R_RGBAQ, 0x80ull | (0x80ull << 8) | (0x80ull << 16) | ((u64x)c->z << 24)); z = c->z; }
        if (c->hf) { u0 += (16 << 8) + 120; u1 = u0 - 128; } else { u0 += 8; u1 = u0 + 128; }
        if (c->vf) { v0 += (16 << 9) + 120; v1 = v0 - 128; } else { v0 += 8; v1 = v0 + 128; }
        ad(R_UV, UV(u0, v0)); ad(R_XYZ2, XYZ(c->x, c->y, 0));
        ad(R_UV, UV(u1, v1)); ad(R_XYZ2, XYZ(c->x + 8, c->y + 8, 0));
    }
    estado();   /* volta ao quadro e ao Z normais (o recorte vem com a proxima faixa) */
}

/* v4n: um retangulo da cor de fundo em x0..x1-1 das linhas y0..y1 (sem Z, sem mistura) */
static void retangulo(int x0, int x1, unsigned y0, unsigned y1, uint16_t cor) {
    if (x0 >= x1) return;
    ad(R_RGBAQ, (u64x)cor32(cor, 0x80));
    ad(R_XYZ2, XYZ(x0, (int)y0, 0));
    ad(R_XYZ2, XYZ(x1, (int)y1 + 1, 0));
}

static void p_fim(void *ctx, const uint32_t (*obj)[256], const uint8_t *tem, uint32_t usados, const uint8_t *br,
                  const uint8_t *obj_gs, const GsJanela *jan) {
    unsigned y, z, oy0 = GS_LINHAS, oy1 = 0;
    u64x *d;
    (void)ctx;
    if (!S.pronto) return;
    fecha_faixa();
    estado();
    ad(R_SCISSOR_2, SCISSOR(0, 255, 0, GS_LINHAS - 1));
    /* OBJ: textura CT32 com o Z no alfa, so a faixa de linhas com OBJ (na corrida a
     * textura inteira eram 224 KB por quadro); uma passada por Z (alfa igual), Z maior.
     * v4g: as linhas com obj_gs ja foram desenhadas pelos sprites (p_obj): ficam; as outras da
     * faixa sobem do EE (tem_obj) ou sao limpas (sem OBJ). */
    for (y = 0; y < GS_LINHAS; y++) if (tem[y] || obj_gs[y]) { if (oy0 == GS_LINHAS) oy0 = y; oy1 = y; }
    if (oy0 < GS_LINHAS) {
        for (y = oy0; y <= oy1;) {
            unsigned y1 = y, n;
            if (obj_gs[y]) { y++; continue; }
            while (y1 + 1u <= oy1 && !obj_gs[y1 + 1u]) y1++;
            n = y1 - y + 1u;
            d = imagem(S.obj / 256u, 4, PSM_CT32, 0, y, 256, n, 64u * n);
            /* v3u: as linhas ja vem no formato do GS (desenho_gs.c) */
            for (z = y; z <= y1; z++) {
                uint32_t *o = (uint32_t *)d + (z - y) * 256u;
                if (!tem[z]) memset(o, 0, 1024);
                else memcpy(o, obj[z], 1024);
            }
            y = y1 + 1u;
        }
        ad(R_TEXFLUSH, 0);
    }
    usados &= ~1u;   /* Z 0 = sem OBJ */
    if (oy0 < GS_LINHAS && usados) {
        ad(R_TEX0_2, TEX0(S.obj / 256u, 4, PSM_CT32, 8, 8, 0, 0));
        for (z = 1; z < 32u; z++) {
            if (!(usados & (1u << z))) continue;
            ad(R_TEST_2, TEST(1, ATST_EQUAL, z, 1, ZTST_GREATER));
            ad(R_PRIM, PRIM_SPRITE(1, 0));
            ad(R_UV, UV(8, ((int)oy0 << 4) + 8));
            ad(R_XYZ2, XYZ(0, (int)oy0, z));
            ad(R_UV, UV((256 << 4) + 8, ((int)oy1 + 1) * 16 + 8));
            ad(R_XYZ2, XYZ(256, (int)oy1 + 1, z));
        }
    }
    ad(R_ZBUF_2, (u64x)(S.z / 8192u) | ((u64x)PSMZ_32 << 24) | (1ull << 32));
    ad(R_TEST_2, TEST(0, 0, 0, 1, ZTST_ALWAYS));
    /* v4n: janela: a cor de fundo onde as camadas somem (depois dos OBJ, antes do brilho), por
     * trechos de linhas com a mesma janela */
    {
        bool prim = false;
        for (y = 0; y < GS_LINHAS;) {
            const GsJanela *j = &jan[y];
            unsigned y1 = y;
            if (!j->modo) { y++; continue; }
            while (y1 + 1u < GS_LINHAS && jan[y1 + 1u].modo == j->modo && jan[y1 + 1u].l == j->l &&
                   jan[y1 + 1u].r == j->r && jan[y1 + 1u].cor == j->cor) y1++;
            if (!prim) { ad(R_PRIM, PRIM_SPRITE(0, 0)); prim = true; }
            if (j->modo == 1u) {   /* so l..r aparece */
                if (j->l > j->r) retangulo(0, 256, y, y1, j->cor);
                else { retangulo(0, j->l, y, y1, j->cor); retangulo(j->r + 1, 256, y, y1, j->cor); }
            } else if (j->l <= j->r) {
                retangulo(j->l, j->r + 1, y, y1, j->cor);   /* l..r some */
            }
            y = y1 + 1u;
        }
    }
    /* brilho: destino * (128 - FIX) / 128, por faixa de linhas com o mesmo valor */
    for (y = 0; y < GS_LINHAS;) {
        unsigned b = br[y], y1 = y;
        if (b >= 15u) { y++; continue; }
        while (y1 + 1u < GS_LINHAS && br[y1 + 1u] == b) y1++;
        ad(R_ALPHA_2, 2ull | (1ull << 2) | (2ull << 4) | (1ull << 6) | ((u64x)(128u - (128u * b + 7u) / 15u) << 32));
        ad(R_PRIM, PRIM_SPRITE(0, 1));
        ad(R_RGBAQ, 0);
        ad(R_XYZ2, XYZ(0, (int)y, 0));
        ad(R_XYZ2, XYZ(256, (int)y1 + 1, 0));
        y = y1 + 1u;
    }
    ad(R_ZBUF_2, (u64x)(S.z / 8192u) | ((u64x)PSMZ_32 << 24));
    /* linhas do desenhador de software (ja com brilho), por cima de tudo */
    for (y = 0; y < GS_LINHAS; y++) {
        if (!S.soft[y]) continue;
        memcpy(imagem(S.alvo / 256u, 4, PSM_CT32, 0, y, 256, 1, 64), S.softpix[y], 1024);
        S.soft[y] = 0;
    }
    ad(R_TEXFLUSH, 0);   /* a apresentacao le esta textura em seguida */
    fecha_ad();
    envia_e_devolve();
}

void gs_ps2_sobe_ret(const uint32_t *pix, unsigned pitch, unsigned x, unsigned y, unsigned w, unsigned h) {
    unsigned r;
    u64x *d;
    if (!S.pronto || !w || !h || x >= 256u || y >= GS_LINHAS || pitch < 256u) return;
    if (w > 256u - x) w = 256u - x;
    if (h > GS_LINHAS - y) h = GS_LINHAS - y;
    w = (w + 3u) & ~3u;   /* CT32: 4 pontos = 1 qw (quem chama preenche ate o multiplo de 4) */
    if (x + w > 256u) x = 256u - w;
    d = imagem(S.alvo / 256u, 4, PSM_CT32, x, y, w, h, (w * h + 3u) / 4u);
    for (r = 0; r < h; r++) memcpy((uint32_t *)d + r * w, pix + (y + r) * pitch + x, w * 4u);
    ad(R_TEXFLUSH, 0);
    fecha_ad();
    envia_e_devolve();
}

void gs_ps2_tudo_sujo(void) {
    memset(S.sujo2, 0xff, sizeof(S.sujo2)); memset(S.sujo4, 0xff, sizeof(S.sujo4)); memset(S.sujo8, 0xff, sizeof(S.sujo8));
    memset(S.lsujo2, 1, sizeof(S.lsujo2)); memset(S.lsujo4, 1, sizeof(S.lsujo4)); memset(S.lsujo8, 1, sizeof(S.lsujo8));
    S.cgram_ok = false;
}

/* v4n: mistura com a cor fixa nas linhas y0..y1 da imagem das camadas (antes dos OBJ e do brilho):
 * um retangulo da cor com a mistura do GS, (A - B) * C / 128 + D: subtrai = (destino - cor) * 128/128
 * + 0; soma = (destino - 0) * 128/128 + cor; o COLCLAMP satura. A cor vai sem repetir os bits de
 * baixo (c << 3): o ponto da imagem e (v << 3) | (v >> 2) e os 5 bits de cima saem exatamente
 * max(0, v - c) ou min(31, v + c), como no desenhador. Nao escreve Z. */
static void p_mistura(void *ctx, unsigned y0, unsigned y1, uint16_t cor, int sub) {
    const unsigned r = cor & 31u, g = (cor >> 5) & 31u, b = (cor >> 10) & 31u;
    (void)ctx;
    if (!S.pronto || y0 > y1 || y1 >= GS_LINHAS) return;
    fecha_faixa();   /* os tiles da faixa saem antes (com o recorte dela) */
    ad(R_SCISSOR_2, SCISSOR(0, 255, y0, y1));
    ad(R_ZBUF_2, (u64x)(S.z / 8192u) | ((u64x)PSMZ_32 << 24) | (1ull << 32));   /* sem escrever Z */
    ad(R_TEST_2, TEST(0, 0, 0, 1, ZTST_ALWAYS));
    ad(R_ALPHA_2, sub ? (1ull | (0ull << 2) | (2ull << 4) | (2ull << 6) | (128ull << 32))
                      : (1ull | (2ull << 2) | (2ull << 4) | (0ull << 6) | (128ull << 32)));
    ad(R_PRIM, PRIM_SPRITE(0, 1));
    ad(R_RGBAQ, (u64x)(r << 3) | ((u64x)(g << 3) << 8) | ((u64x)(b << 3) << 16) | (0x80ull << 24));
    ad(R_XYZ2, XYZ(0, (int)y0, 0));
    ad(R_XYZ2, XYZ(256, (int)y1 + 1, 0));
    ad(R_ZBUF_2, (u64x)(S.z / 8192u) | ((u64x)PSMZ_32 << 24));   /* volta a escrever Z (os tiles da proxima faixa) */
}

/* v4n: linhas y0..y1 da BG1 do modo 7, prontas no EE (desenho_gs.c): sobem para S.m7 (CT32, alfa
 * 0x80 nos pontos que aparecem, 0 nos outros) e viram um sprite com teste de alfa (so os pontos que
 * aparecem) e de Z "maior" com o Z da BG1, na imagem das camadas, como os tiles. */
static void p_m7(void *ctx, unsigned y0, unsigned y1, const uint16_t (*cor)[256], unsigned z) {
    unsigned y, x, n;
    uint32_t *d;
    (void)ctx;
    if (!S.pronto || y0 > y1 || y1 >= GS_LINHAS) return;
    fecha_faixa();   /* os tiles da faixa (nao ha no modo 7) e o estado dela antes */
    n = y1 - y0 + 1u;
    d = (uint32_t *)imagem(S.m7 / 256u, 4, PSM_CT32, 0, y0, 256, n, 64u * n);
    for (y = y0; y <= y1; y++, d += 256)
        for (x = 0; x < 256u; x++) {
            const uint16_t c = cor[y][x];
            d[x] = (c & 0x8000u) ? cor32((uint16_t)(c & 0x7fffu), 0x80) : 0u;
        }
    ad(R_TEXFLUSH, 0);
    ad(R_TEX0_2, TEX0(S.m7 / 256u, 4, PSM_CT32, 8, 8, 0, 0));
    ad(R_TEST_2, TEST(1, ATST_GREATER, 0, 1, ZTST_GREATER));
    ad(R_PRIM, PRIM_SPRITE(1, 0));
    ad(R_UV, UV(8, ((int)y0 << 4) + 8));
    ad(R_XYZ2, XYZ(0, (int)y0, z));
    ad(R_UV, UV((256 << 4) + 8, ((int)y1 + 1) * 16 + 8));
    ad(R_XYZ2, XYZ(256, (int)y1 + 1, z));
}

static const GsAlvo g_alvo = { 0, p_lote, p_vram, p_faixa, p_tile, p_soft, p_fim, p_obj, p_mistura, p_m7 };
const GsAlvo *gs_ps2_alvo(void) { return &g_alvo; }
bool gs_ps2_pronto(void) { return S.pronto && !g_falhou; }
