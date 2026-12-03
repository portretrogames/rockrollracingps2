/* Desenho do PPU pelo GS: faixas de linhas e a lista de tiles (veja desenho_gs.h). */
#include <stddef.h>
#include <string.h>
#include "desenho_gs.h"
#include "medida.h"   /* v4b: -DRNRR_MEDE_PARTES */

typedef struct Faixa {
    unsigned y0, y1;
    uint8_t inid, r05, r07[4], r0b, r0c, main;
    uint16_t scroll[8];
    uint8_t prio[4][2];
} Faixa;

static struct {
    const GsAlvo *alvo;
    Faixa f[GS_LINHAS];
    unsigned n;
    unsigned n_imagem;   /* v4f: faixas pendentes que nao sao de tela apagada (as que leem VRAM/CGRAM) */
    /* v3u: OBJ ja no formato do GS (CT32, Z no alfa). Cada linha so tem pontos dentro de
     * ox0..ox1 (o que sobra fora e zero); a faixa da linha anterior e limpa antes. */
    uint32_t obj[GS_LINHAS][256] __attribute__((aligned(16)));
    uint16_t ox0[GS_LINHAS], ox1[GS_LINHAS];
    uint32_t pal32[256];          /* cores das paletas de OBJ (128-255) em CT32, sem alfa */
    uint32_t z_usados;
    int pal_suja;
    uint8_t brilho[GS_LINHAS];
    uint8_t tem_obj[GS_LINHAS];
    GsInfo info;
    /* v4g: OBJ do quadro como sprites do GS */
    JSV10_2ObjQuadro oq;          /* o plano do quadro (copia na primeira linha que usa) */
    uint32_t oq_chave;            /* 0 = nenhuma linha usou ainda neste quadro */
    uint32_t zref[4];             /* Z de cada prioridade de OBJ (o mesmo em todas as linhas do plano) */
    uint8_t obj_gs[GS_LINHAS];    /* linha com os OBJ pelos sprites do GS */
    int m1_y0, m1_y1;             /* linhas com OBJ por sprites ainda nao enviadas (y0 > y1: nenhuma) */
    uint32_t z_gs;                /* Z usados pelos sprites */
    GsObjCel cel[128 * 64 * 2];   /* revisao: o maximo (128 OBJ de 64x64, duas vezes na volta do topo) */
    int obj_gs_liga;
    /* v4n: mistura de cor de cada linha (0 = nenhuma, 1 = soma, 2 = subtrai) e a cor fixa dela */
    uint8_t mis[GS_LINHAS];
    uint16_t mis_cor[GS_LINHAS];
    GsJanela jan[GS_LINHAS];      /* v4n: janela de cada linha */
    /* v4n: BG1 do modo 7 de cada linha (bit 15 = aparece) e o Z dela; m7_z 0 = linha sem modo 7 */
    uint16_t m7[GS_LINHAS][256] __attribute__((aligned(16)));
    uint8_t m7_z[GS_LINHAS];
} G;

/* BGR555 -> CT32 do GS (igual ao gs_ps2.c) */
static uint32_t cor32(uint16_t c, unsigned a) {
    unsigned r = c & 31u, g = (c >> 5) & 31u, b = (c >> 10) & 31u;
    r = (r << 3) | (r >> 2); g = (g << 3) | (g >> 2); b = (b << 3) | (b >> 2);
    return r | (g << 8) | (b << 16) | ((uint32_t)a << 24);
}

const GsInfo *gs_info(void) { return &G.info; }

static uint16_t vr16(const JSV10_2Ppu *p, uint32_t a) {
    return (uint16_t)(p->vram[a & 0xffffu] | ((uint16_t)p->vram[(a + 1u) & 0xffffu] << 8));
}

/* Linha que o GS desenha igual ao desenhador (o resto vai pelo software). */
#ifdef RNRR_MOTIVO_SOFT
unsigned gs_motivo_soft[12];   /* diagnostico (PC): por que a linha foi pelo software */
#define NAO(m) do { gs_motivo_soft[m]++; return 0; } while (0)
#else
#define NAO(m) return 0
#endif
/* v4n: a mistura que o alvo faz sozinho (GsAlvo.mistura): com a cor fixa ($2130 bit 1 = 0), sem
 * metade, sem janela de cor (bits 4-7 do $2130 = 0: sempre mistura, nunca recorta), em todas as
 * camadas BG da tela principal e no fundo, e nao nos OBJ. Assim cada ponto da imagem das camadas
 * (que so tem fundo e BG) leva a mistura e os OBJ, que entram depois, nao: o mesmo do desenhador.
 * (Menus de 1/2 jogadores e de dificuldade: modo 3, BG1 + OBJ, $2130 = 00, $2131 = AF.) */
static int mistura_simples(const JSV10_2Ppu *p) {
    const uint8_t *r = p->registers;
    unsigned mode = r[0x05] & 7u, cgw = r[0x30], cga = r[0x31], main = r[0x2c] & 0x1fu, l, bgs = 0;
    if (!G.alvo || !G.alvo->mistura) return 0;
    if (cgw & 0xf2u) return 0;                 /* janela de cor, recorte ou a tela secundaria */
    if (cga & 0x40u) return 0;                 /* metade */
    if (!(cga & 0x20u)) return 0;              /* o fundo sem mistura */
    if ((main & 0x10u) && (cga & 0x10u)) return 0;   /* OBJ com mistura (so as paletas 4-7) */
    for (l = 0; l < 4u; l++) if ((js_v10_2_ppu_bpp(mode, l) || (mode == 7u && l == 0u)) && (main & (1u << l))) bgs |= 1u << l;
    return (bgs & ~cga & 0x0fu) == 0u;         /* toda BG da tela com mistura */
}

/* v4n: modo 4 sem o deslocamento por coluna (offset-per-tile). No modo 4 o mapa da BG3 nao e
 * desenhado: cada coluna dele diz se a BG1/BG2 dessa coluna anda (bits 13/14). Lido como o
 * desenhador (bg3_opt_word do v10_2_renderer.c: a linha da rolagem vertical da BG3, a coluna
 * (x & ~7) + (rolagem horizontal & ~7), as 32 colunas da tela). Sem nenhum desses bits para uma
 * BG da tela, o modo 4 desenha igual ao 3 (BG1 de 8 bpp, BG2 de 2 bpp, as mesmas prioridades).
 * (Compra de pecas: modo 4, BG1 + BG2 + OBJ, a tela inteira ia pelo desenhador do EE.) */
static int sem_deslocamento(const JSV10_2Ppu *p, unsigned main) {
    const uint8_t *r = p->registers;
    const unsigned sc = r[0x09], mw = (sc & 1u) ? 64u : 32u, mh = (sc & 2u) ? 64u : 32u;
    const unsigned ts = (r[0x05] & 0x40u) ? 16u : 8u, ww = mw * ts, wh = mh * ts;
    const uint32_t mapbase = (uint32_t)(sc & 0xfcu) << 9;
    const unsigned valido = ((main & 1u) ? 0x2000u : 0u) | ((main & 2u) ? 0x4000u : 0u);
    const unsigned wy = (unsigned)p->bg_scroll[5] % wh, ty = (wy / ts) % mh;
    unsigned x;
    if (!valido) return 1;
    for (x = 0; x < 256u; x += 8u) {
        const unsigned wx = (x + ((unsigned)p->bg_scroll[4] & ~7u)) % ww, tx = (wx / ts) % mw;
        const unsigned screen = (ty >> 5) * (mw == 64u ? 2u : 1u) + (tx >> 5);
        if (vr16(p, mapbase + screen * 0x800u + (((ty & 31u) * 32u + (tx & 31u)) * 2u)) & valido) return 0;
    }
    return 1;
}

/* v4n: janela simples na tela principal: toda camada da tela (BG que existe no modo e OBJ) esta
 * no $212E e todas tem o mesmo ajuste ($2123-$2125), com uma janela so (1 ou 2, invertida ou nao)
 * e sem mistura de cor ligada. Entao num ponto todas aparecem ou todas somem (fica a cor de fundo):
 * basta pintar o fundo onde a janela esconde, depois dos OBJ. Grava a janela da linha em *j.
 * (Tela de descanso: janela 1 invertida em tudo, $2123-$2125 = 33, $212E = 1F, bordas por HDMA.) */
static int janela_simples(const JSV10_2Ppu *p, unsigned main, GsJanela *j) {
    const uint8_t *r = p->registers;
    const unsigned mode = r[0x05] & 7u, tmw = r[0x2e], cgw = r[0x30], cga = r[0x31];
    unsigned l, ajuste = 0x100u, camadas = main & 0x10u;
    for (l = 0; l < 4u; l++) if ((js_v10_2_ppu_bpp(mode, l) || (mode == 7u && l == 0u)) && (main & (1u << l))) camadas |= 1u << l;
    if ((camadas & tmw) != camadas) return 0;            /* alguma camada da tela sem janela */
    if ((cga & 0x3fu) && ((cgw >> 4) & 3u) != 3u) return 0;   /* com mistura: fica no software */
    for (l = 0; l < 5u; l++) {
        unsigned a;
        if (!(camadas & (1u << l))) continue;
        a = (r[0x23 + l / 2u] >> ((l & 1u) * 4u)) & 0x0fu;   /* BG1/BG2 $2123, BG3/BG4 $2124, OBJ $2125 */
        if (ajuste == 0x100u) ajuste = a;
        else if (a != ajuste) return 0;
    }
    if (ajuste == 0x100u) return 0;
    j->cor = (uint16_t)(p->cgram[0] & 0x7fffu);
    if ((ajuste & 0x0au) == 0x0au) return 0;             /* as duas janelas: precisa da logica */
    if (ajuste & 0x02u) { j->l = r[0x26]; j->r = r[0x27]; j->modo = (ajuste & 0x01u) ? 1u : 2u; }
    else if (ajuste & 0x08u) { j->l = r[0x28]; j->r = r[0x29]; j->modo = (ajuste & 0x04u) ? 1u : 2u; }
    else j->modo = 0;                                     /* nenhuma janela ligada: nada some */
    return 1;
}

/* v4n: a BG1 do modo 7 de uma linha, o mesmo calculo do mode7_pixel do v10_2_renderer.c (camada
 * 0, sem a BG2 "EXTBG"): matriz, centro e rolagem de 13 bits, espelho da tela ($211A bits 0/1),
 * fora do mapa de 1024x1024 conforme $211A bits 6-7 (0/1: repete; 2: transparente; 3: tile 0). */
static int32_t clip13(int32_t n) { return (n & 0x2000) ? (n | ~1023) : (n & 1023); }
/* 13 bits com sinal, sem deslocar numero negativo (revisao: o (int16_t)(v << 3) >> 3 do desenhador) */
static int32_t s13(int32_t v) { v &= 0x1fff; return (v & 0x1000) ? v - 0x2000 : v; }
static void linha_m7(const JSV10_2Ppu *p, unsigned raster_y, uint16_t *out) {
    const uint8_t *r = p->registers;
    const int32_t a = p->mode7_matrix[0], b = p->mode7_matrix[1], c = p->mode7_matrix[2], d = p->mode7_matrix[3];
    const int32_t hc = s13(p->mode7_center_x), vc = s13(p->mode7_center_y);
    const int32_t ho = s13(p->mode7_hscroll), vo = s13(p->mode7_vscroll);
    const unsigned repeat = (r[0x1a] >> 6) & 3u, hflip = r[0x1a] & 1u;
    const int32_t yy = (r[0x1a] & 2u) ? 255 - (int32_t)raster_y : (int32_t)raster_y;
    const int32_t ox = (a * clip13(ho - hc) & ~63) + (b * clip13(vo - vc) & ~63) + (b * yy & ~63) + hc * 256;
    const int32_t oy = (c * clip13(ho - hc) & ~63) + (d * clip13(vo - vc) & ~63) + (d * yy & ~63) + vc * 256;
    unsigned x;
    for (x = 0; x < 256u; x++) {
        const int32_t xx = hflip ? 255 - (int32_t)x : (int32_t)x;
        const int32_t px = (ox + a * xx) >> 8, py = (oy + c * xx) >> 8;
        const int oob = ((px | py) & ~1023) != 0;
        const unsigned ta = ((((uint32_t)py >> 3) & 0x7fu) << 7) | (((uint32_t)px >> 3) & 0x7fu);
        const unsigned pa = (((uint32_t)py & 7u) << 3) | ((uint32_t)px & 7u);
        const unsigned tile = (repeat == 3u && oob) ? 0u : p->vram[(ta * 2u) & 0xffffu];
        const unsigned pal = (repeat == 2u && oob) ? 0u : p->vram[((((tile << 6) | pa) * 2u) + 1u) & 0xffffu];
        out[x] = pal ? (uint16_t)((p->cgram[pal] & 0x7fffu) | 0x8000u) : 0u;
    }
}

static int suportada(const JSV10_2Ppu *p) {
    const uint8_t *r = p->registers;
    unsigned mode = r[0x05] & 7u, main = r[0x2c] & 0x1fu, cgw = r[0x30], cga = r[0x31];
    if (r[0x00] & 0x80u) return 1;                          /* tela apagada: preto */
    if (mode != 0u && mode != 1u && mode != 3u && !(mode == 4u && sem_deslocamento(p, main)) &&
        !(mode == 7u && G.alvo && G.alvo->linha_m7 && !(r[0x33] & 0x40u))) NAO(0);   /* v4n: + modo 4 e modo 7 (sem EXTBG) */
    if (r[0x05] & 0xf0u) NAO(1);                            /* tiles 16x16 */
    if ((r[0x06] & 0xf0u) && (r[0x06] & main & 0x0fu)) NAO(2);   /* mosaico */
    if (r[0x2e] & main) {                                   /* janelas na tela principal */
        GsJanela j;
        if (!janela_simples(p, main, &j)) NAO(3);           /* v4n: menos a janela simples */
    }
    if ((cgw >> 6) & 3u) NAO(4);                            /* recorte para preto */
    if ((cga & 0x3fu) && ((cgw >> 4) & 3u) != 3u && !mistura_simples(p)) NAO(5);   /* mistura de cor possivel (v4n: menos a simples) */
    if ((mode == 3u || mode == 4u || mode == 7u) && (cgw & 1u)) NAO(6);   /* cor direta (v4n: tambem no modo 4; revisao geral 03/12: e no 7, que o linha_m7 nao faz) */
    if (r[0x33] & 0x0fu) NAO(7);                            /* hires, entrelacado, overscan */
    return 1;
}
#undef NAO

static void emite_faixa(const JSV10_2Ppu *p, const Faixa *f) {
    const GsAlvo *a = G.alvo;
    unsigned mode = f->r05 & 7u, l;
    int apagada = (f->inid & 0x80u) != 0;
    a->faixa(a->ctx, f->y0, f->y1, (uint16_t)(p->cgram[0] & 0x7fffu), apagada);
    G.info.faixas++;
    if (apagada) return;
    for (l = 0; l < 4u; l++) {
        unsigned bb = js_v10_2_ppu_bpp(mode, l), sc, mw, mh, nba, base2, tsh;
        uint32_t mapbase, charbase;
        int hs, vs, R, R0, R1, C, C0, C1;
        if (!(f->main & (1u << l)) || !bb) continue;
        sc = f->r07[l]; mw = (sc & 1u) ? 64u : 32u; mh = (sc & 2u) ? 64u : 32u;
        mapbase = (uint32_t)(sc & 0xfcu) << 9;
        nba = l < 2u ? f->r0b : f->r0c;
        charbase = (uint32_t)((l & 1u) ? (nba >> 4) : (nba & 15u)) << 13;
        base2 = mode == 0u ? l * 32u : 0u;
        tsh = bb == 2u ? 4u : bb == 4u ? 5u : 6u;   /* 8*bpp bytes por tile, sem divisao no EE */
        hs = f->scroll[l * 2u]; vs = f->scroll[l * 2u + 1u];
        /* a linha de saida y usa a linha do raster y+1 (como o render_scanline) */
        R0 = ((int)f->y0 + 1 + vs) >> 3; R1 = ((int)f->y1 + 1 + vs) >> 3;
        C0 = hs >> 3; C1 = (hs + 255) >> 3;
        for (R = R0; R <= R1; R++) {
            unsigned ty = (unsigned)R & (mh - 1u);
            int ytop = R * 8 - vs - 1;
            for (C = C0; C <= C1; C++) {
                unsigned tx = (unsigned)C & (mw - 1u);
                unsigned screen = (ty >> 5) * (mw == 64u ? 2u : 1u) + (tx >> 5);
                uint16_t e = vr16(p, mapbase + screen * 0x800u + (((ty & 31u) * 32u + (tx & 31u)) * 2u));
                unsigned tile = e & 0x3ffu, pg = (e >> 10) & 7u;
                uint32_t ad = (charbase + (tile << tsh)) & 0xffffu;
                unsigned bloco = bb == 2u ? base2 / 4u + pg : bb == 4u ? pg : 0u;
                a->tile(a->ctx, C * 8 - hs, ytop, bb, ad >> tsh, bloco,
                        (e >> 14) & 1u, (e >> 15) & 1u, f->prio[l][(e >> 13) & 1u]);
                G.info.tiles++;
            }
        }
    }
}

/* v4g: as celulas dos OBJ do plano que tocam as linhas y0..y1 (mesmo enderecamento do objline:
 * coluna e linha de tiles com volta em 16, base e "name select" do $2101; so tamanhos quadrados) */
static unsigned celulas(int y0, int y1) {
    const JSV10_2ObjQuadro *q = &G.oq;
    const unsigned sel = q->sel, nsel = (1u + ((sel >> 3) & 3u)) << 12;
    unsigned k, n = 0;
    for (k = 0; k < q->n; k++) {
        const JSV10_2ObjQ *o = &q->o[k];
        const unsigned tw = o->w >> 3u, th = o->h >> 3u, cx = o->chr & 15u, base = ((sel & 7u) << 13) + (o->ns ? nsel : 0u);
        unsigned tx, ty, vez;
        for (vez = 0; vez < 2u; vez++) {   /* o OBJ que passa da linha 255 continua no topo */
            const int yb = (int)o->y - (vez ? 256 : 0);
            if (yb > y1 || yb + (int)o->h <= y0) continue;
            for (ty = 0; ty < th; ty++) {
                const int cy = yb + (int)(ty << 3);
                const unsigned my = o->vf ? th - 1u - ty : ty, linha = (((o->chr >> 4) + my) & 15u) << 4;
                int yy, alguma = 0;
                if (cy > y1 || cy + 8 <= y0) continue;
                /* revisao: so a linha de tiles que cobre alguma linha pelos sprites (as outras do
                 * lote sao refeitas no fim): menos trabalho e nada das linhas que passam do limite */
                for (yy = cy < y0 ? y0 : cy; yy < cy + 8 && yy <= y1; yy++) if (G.obj_gs[yy] == 1u) { alguma = 1; break; }
                if (!alguma) continue;
                for (tx = 0; tx < tw; tx++) {
                    const int cx8 = o->x + (int)(tx << 3);
                    const unsigned mx = o->hf ? tw - 1u - tx : tx;
                    const unsigned ad = base + ((linha + ((cx + mx) & 15u)) << 4);
                    GsObjCel *c;
                    if (cx8 > 255 || cx8 + 8 <= 0) continue;
                    if (n >= sizeof(G.cel) / sizeof(G.cel[0])) return n;
                    c = &G.cel[n++];
                    c->x = (int16_t)cx8; c->y = (int16_t)cy;
                    c->tile = (uint16_t)(((ad * 2u) & 0xffffu) >> 5);
                    c->pal = o->pal; c->z = (uint8_t)(G.zref[o->pri & 3u] >> 24); c->hf = o->hf; c->vf = o->vf;
                    G.z_gs |= 1u << (c->z & 31u);   /* revisao: so os Z das celulas emitidas */
                }
            }
        }
    }
    return n;
}

static void desenha_pendentes(const JSV10_2Ppu *p) {
    unsigned i;
    if (!G.n) return;
    MED_INI(tm);
    G.alvo->lote(G.alvo->ctx, p);
    G.info.lotes++;
    for (i = 0; i < G.n; i++) {
        const Faixa *f = &G.f[i];
        unsigned y, y1;
        emite_faixa(p, f);
        /* v4n: as linhas do modo 7 (depois dos tiles, antes da mistura), por trechos de mesmo Z */
        for (y = f->y0; y <= f->y1; y = y1 + 1u) {
            y1 = y;
            if (!G.m7_z[y]) continue;
            while (y1 + 1u <= f->y1 && G.m7_z[y1 + 1u] == G.m7_z[y]) y1++;
            G.alvo->linha_m7(G.alvo->ctx, y, y1, (const uint16_t (*)[256])G.m7, G.m7_z[y]);
        }
        /* v4n: a mistura com a cor fixa, depois dos tiles da faixa (por trechos de linhas iguais) */
        for (y = f->y0; y <= f->y1; y = y1 + 1u) {
            y1 = y;
            if (!G.mis[y]) continue;
            while (y1 + 1u <= f->y1 && G.mis[y1 + 1u] == G.mis[y] && G.mis_cor[y1 + 1u] == G.mis_cor[y]) y1++;
            G.alvo->mistura(G.alvo->ctx, y, y1, G.mis_cor[y], G.mis[y] == 2u);
            G.info.misturas++;
        }
    }
    G.n = 0;
    G.n_imagem = 0;
    if (G.m1_y0 <= G.m1_y1) {   /* v4g: os OBJ dessas linhas, com a VRAM e a CGRAM delas */
        unsigned nc;
        MED_INI(to);
        nc = celulas(G.m1_y0, G.m1_y1);
        G.info.celulas += nc;
        G.alvo->obj(G.alvo->ctx, G.cel, nc, (unsigned)G.m1_y0, (unsigned)G.m1_y1);
        MED_FIM(MED_OBJ_COPIA, to);   /* v4g: na medida, "COPIA OBJ" passa a ser os sprites (dentro de TILES) */
        G.m1_y0 = GS_LINHAS; G.m1_y1 = -1;
    }
    MED_FIM(MED_PENDENTES, tm);
}

static void g_linha_d(void *ctx, JSV10_2Ppu *p, unsigned raster_y, unsigned y, int ja) {
    uint8_t pals[256], pris[256];
    const uint8_t *r = p->registers;
    unsigned mode, main, l, x, existem;
    Faixa k;
    (void)ctx;
    if (y >= GS_LINHAS) return;
    unsigned ox0, ox1;
    if (!suportada(p)) {
        if (!ja) js_v10_2_ppu_desenha_linha_soft(p, raster_y, y);
        G.alvo->linha_soft(G.alvo->ctx, y, p->framebuffer + y * 512u);
        G.brilho[y] = 15u;
        G.tem_obj[y] = 0;
        G.info.linhas_soft++;
        G.mis[y] = 0;
        G.m7_z[y] = 0;
        G.jan[y].modo = 0;
        return;
    }
    G.info.linhas_gs++;
    {   /* v4n: a suportada so deixa passar a mistura simples (ou nenhuma) */
        const unsigned cgw = r[0x30], cga = r[0x31];
        const int liga = !(r[0x00] & 0x80u) && (cga & 0x3fu) && ((cgw >> 4) & 3u) != 3u;
        G.mis[y] = liga ? ((cga & 0x80u) ? 2u : 1u) : 0u;
        G.mis_cor[y] = (uint16_t)(p->fixed_color & 0x7fffu);
    }
    /* v4n: modo 7: a linha da BG1 agora (o estado da linha), o Z como o desenhador (2; 3 com $2133 bit 6) */
    G.m7_z[y] = 0;
    if (!(r[0x00] & 0x80u) && (r[0x05] & 7u) == 7u && (r[0x2c] & 1u)) {
        linha_m7(p, raster_y, G.m7[y]);
        G.m7_z[y] = (uint8_t)((r[0x33] & 0x40u) ? 3u : 2u);
    }
    G.jan[y].modo = 0;   /* v4n: a janela da linha (a suportada ja conferiu que e simples) */
    if (!(r[0x00] & 0x80u) && (r[0x2e] & r[0x2c] & 0x1fu)) janela_simples(p, r[0x2c] & 0x1fu, &G.jan[y]);
    mode = r[0x05] & 7u;
    {   /* v4g: OBJ pelo plano do quadro (sprites do GS) quando a linha nao passa dos limites, o
         * plano e o mesmo desde a primeira linha que o usou e as prioridades sao as mesmas */
        const JSV10_2ObjQuadro *q = G.obj_gs_liga && G.alvo->obj ? js_v10_2_ppu_obj_quadro(p) : 0;
        uint32_t zl[4];
        int usa = q && q->linha_ok[y];
        if (usa) {
            for (l = 0; l < 4u; l++) zl[l] = (uint32_t)(js_v10_2_ppu_prio_obj(p, mode, l) & 0xffu) << 24;
            if (!G.oq_chave) { memcpy(&G.oq, q, sizeof(G.oq)); G.oq_chave = q->chave; memcpy(G.zref, zl, sizeof(zl)); }
            else if (G.oq_chave != q->chave || memcmp(G.zref, zl, sizeof(zl))) {
#ifndef RNRR_OBJ_PLANO_UNICO
                /* v4l: o plano mudou no meio do quadro (2 jogadores: cada metade da tela tem os seus
                 * OBJ). Os OBJ das linhas do plano anterior saem agora, com a VRAM e a CGRAM delas (se
                 * alguma tivesse mudado, o lote ja teria saido), e o plano novo vale daqui para baixo.
                 * Antes as linhas do segundo plano iam linha a linha. -DRNRR_OBJ_PLANO_UNICO volta. */
                desenha_pendentes(p);
                memcpy(&G.oq, q, sizeof(G.oq)); G.oq_chave = q->chave; memcpy(G.zref, zl, sizeof(zl));
#else
                usa = 0;
#endif
            }
        }
        if (usa) {
            ox0 = 1u; ox1 = 0u;                    /* nenhum OBJ pelo caminho da linha */
            p->range_over = 0u; p->time_over = 0u; /* revisao: como o obj_linha_x (linha sem sobra) */
            G.obj_gs[y] = 2u;                      /* plano usado (2: sem OBJ a mostrar; 1: com) */
        } else {
            MED_INI(tm);
            js_v10_2_ppu_obj_linha_x(p, y, pals, pris, &ox0, &ox1);   /* as flags de sobra, como o desenhador */
            MED_FIM(MED_OBJ_LINHA, tm);
            G.obj_gs[y] = 0;
        }
    }
    existem = 0x10u;
    for (l = 0; l < 4u; l++) if (js_v10_2_ppu_bpp(mode, l)) existem |= 1u << l;
    main = r[0x2c] & 0x1fu & existem;
    memset(&k, 0, sizeof(k));
    k.inid = r[0x00]; k.r05 = r[0x05]; memcpy(k.r07, r + 0x07, 4); k.r0b = r[0x0b]; k.r0c = r[0x0c];
    k.main = (uint8_t)main;
    memcpy(k.scroll, p->bg_scroll, sizeof(k.scroll));
    for (l = 0; l < 4u; l++) {
        k.prio[l][0] = (uint8_t)js_v10_2_ppu_prio_bg(p, mode, l, 0u);
        k.prio[l][1] = (uint8_t)js_v10_2_ppu_prio_bg(p, mode, l, 1u);
    }
    if (G.n) {
        Faixa *u = &G.f[G.n - 1u];
        if (u->y1 + 1u == y && !memcmp(&u->inid, &k.inid, sizeof(Faixa) - offsetof(Faixa, inid))) {
            u->y1 = y;
            goto obj;
        }
    }
    k.y0 = k.y1 = y;
    if (G.n >= GS_LINHAS) desenha_pendentes(p);
    G.f[G.n++] = k;
    if (!(k.inid & 0x80u)) G.n_imagem++;
obj:
    G.brilho[y] = (k.inid & 0x80u) ? 15u : (uint8_t)(k.inid & 15u);
    G.tem_obj[y] = 0;
    if ((k.inid & 0x80u) || !(main & 0x10u)) { if (G.obj_gs[y]) G.obj_gs[y] = 0; return; }   /* v4g: linha sem OBJ (a camada e limpa no fim) */
    if (G.obj_gs[y]) {   /* v4g: os sprites desta linha saem no fim do lote */
        G.obj_gs[y] = 1u;
        G.info.linhas_obj_gs++;
        if ((int)y < G.m1_y0) G.m1_y0 = (int)y;
        if ((int)y > G.m1_y1) G.m1_y1 = (int)y;
        return;
    }
    if (ox0 > ox1) return;                      /* nenhum OBJ na linha */
    G.info.linhas_obj_linha++;
    {
        /* v3u: o mesmo que antes (cor da CGRAM e Z = prioridade do OBJ, Z 0 = sem OBJ), ja
         * no formato que o GS recebe, so dentro da faixa com OBJ */
        uint32_t zsh[4], *o = G.obj[y];
        unsigned vistos = 0;
        MED_INI(tm);
        if (G.pal_suja) {
            for (x = 128u; x < 256u; x++) G.pal32[x] = cor32((uint16_t)(p->cgram[x] & 0x7fffu), 0u);
            G.pal_suja = 0;
        }
        for (l = 0; l < 4u; l++) zsh[l] = (uint32_t)(js_v10_2_ppu_prio_obj(p, mode, l) & 0xffu) << 24;
        if (G.ox0[y] <= G.ox1[y]) memset(o + G.ox0[y], 0, (G.ox1[y] - G.ox0[y] + 1u) * 4u);
        for (x = ox0; x <= ox1; x++) {
            const unsigned v = pals[x], pr = pris[x] & 3u;
            if (v && zsh[pr]) { o[x] = G.pal32[v] | zsh[pr]; vistos |= 1u << pr; }
        }
        for (l = 0; l < 4u; l++) if (vistos & (1u << l)) G.z_usados |= 1u << ((zsh[l] >> 24) & 31u);
        G.ox0[y] = (uint16_t)ox0; G.ox1[y] = (uint16_t)ox1;
        G.tem_obj[y] = 1;
        MED_FIM(MED_OBJ_COPIA, tm);
    }
}

static void g_linha(void *ctx, JSV10_2Ppu *p, unsigned raster_y, unsigned y, int ja) {
    MED_INI(tm);
    g_linha_d(ctx, p, raster_y, y, ja);
    MED_FIM(MED_LINHA, tm);
}

/* v4f: faixas de tela apagada (preto) nao leem a VRAM nem a CGRAM: com so elas pendentes, a
 * escrita nao precisa fechar o lote. Na abertura, no titulo e nas trocas de tela o jogo escreve a
 * VRAM com a tela apagada entre as linhas: cada byte fechava um lote (ate ~180 por quadro), e cada
 * lote convertia e subia de novo as linhas de tiles sujas (TILES 10-13 ms por imagem no console). */
static void g_antes_vram(void *ctx, JSV10_2Ppu *p, uint16_t byte) {
    (void)ctx;
#ifdef RNRR_MOTIVO_SOFT
    gs_motivo_soft[8]++;
    if (G.n) gs_motivo_soft[G.n_imagem ? 11 : 10]++;
#endif
    if (G.n_imagem) desenha_pendentes(p);
    if (G.alvo->vram) G.alvo->vram(G.alvo->ctx, byte);
}
static void g_antes_cgram(void *ctx, JSV10_2Ppu *p) {
    (void)ctx;
#ifdef RNRR_MOTIVO_SOFT
    gs_motivo_soft[9]++;
#endif
    if (G.n_imagem) desenha_pendentes(p);   /* v4f: o mesmo que na VRAM */
    G.pal_suja = 1;
}
static void g_fim(void *ctx, JSV10_2Ppu *p) {
    (void)ctx;
    desenha_pendentes(p);
    { MED_INI(tm);
      G.alvo->fim(G.alvo->ctx, (const uint32_t (*)[256])G.obj, G.tem_obj, G.z_usados | G.z_gs, G.brilho, G.obj_gs, G.jan);
      MED_FIM(MED_FIM_QUADRO, tm); }
    memset(G.tem_obj, 0, sizeof(G.tem_obj));   /* linha que nao vier no proximo quadro fica sem OBJ */
    memset(G.obj_gs, 0, sizeof(G.obj_gs));
    G.oq_chave = 0; G.z_gs = 0;
    G.z_usados = 0;
    G.pal_suja = 1;   /* a cada quadro as cores sao relidas da CGRAM (barato: 128 cores) */
    G.info.quadros++;
}

static const JSV10_2PpuGanchos g_ganchos = { g_linha, g_antes_vram, g_antes_cgram, g_fim };

void gs_liga(JSV10_2Ppu *p, const GsAlvo *alvo, int tambem_soft) {
    memset(&G, 0, sizeof(G));
    memset(G.brilho, 15, sizeof(G.brilho));
    memset(G.ox0, 0xff, sizeof(G.ox0));   /* nenhuma faixa de OBJ escrita (x0 > x1) */
    G.m1_y0 = GS_LINHAS; G.m1_y1 = -1;
#ifndef RNRR_OBJ_LINHA
    G.obj_gs_liga = 1;   /* v4g: -DRNRR_OBJ_LINHA volta aos OBJ linha a linha */
#endif
    G.pal_suja = 1;
    G.alvo = alvo;
    p->ps2_gs_tambem_soft = (uint8_t)(tambem_soft != 0);
    p->ps2_gs_ctx = 0;
    p->ps2_gs = &g_ganchos;
}

void gs_desliga(JSV10_2Ppu *p) {
    p->ps2_gs = 0;
    p->ps2_gs_tambem_soft = 0;
}
