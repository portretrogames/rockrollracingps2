/* tema_rnrr.c - as telas antes do jogo com a cara do Rock n' Roll Racing (kit 0.21). Veja tema_rnrr.h.
 * So C portavel: o testes/tema_pc.c roda o mesmo codigo no PC. */
#include "tema_rnrr.h"
#include "jogo.h"
#include "ptbr.h"
#include <string.h>

enum { W = 320, H = 224, SNES_X = (W - RNRR_LARGURA) / 2 };

/* Botoes na ordem serial do SNES (jogo.h): START = bit 3 */
#define START 0x0008u
/* Os quadros (vistos no PC, testes/tema_pc.c; o jogo e deterministico com os mesmos botoes):
   START por 4 quadros a cada 30 do 30 ao 270 pula as vinhetas; a fonte pequena fica na VRAM do 134 ao
   281; a logomarca para de pular no ~690; START no 705 abre o menu, com a caveira acesa no 740. */
enum { Q_FONTE = 270, Q_CENA = 700, Q_MENU = 705, Q_ICONE = 740 };
_Static_assert(Q_ICONE + 1 == TEMA_RNRR_QUADROS, "TEMA_RNRR_QUADROS (tema_rnrr.h) fora de sincronia");

/* A caveira com os ossos no menu (quadro 740): 24 x 24 a partir de (52, 116) do quadro do SNES. */
enum { CAV_X = 52, CAV_Y = 116, CAV_LADO = 24, ICONE = 16, ICONE_QUADROS = 12 };
_Static_assert(CAV_LADO * 2 == ICONE * 3, "a caveira e reduzida de 3 para 2");

static uint32_t g_cena[W * H];        /* 0x00RRGGBB */
static uint8_t g_fonte[64 * 16];      /* ASCII $20-$5F, 2bpp do SNES (plano 0 = corpo da letra) */
static uint32_t g_icone[ICONE_QUADROS][ICONE * ICONE];
static int g_tem;                     /* TEMA_RNRR_* */

static uint16_t botoes(int q) {
  if (q >= 30 && q < 274 && q % 30 < 4) return START;
  if (q >= Q_MENU && q < Q_MENU + 4) return START;
  return 0;
}

/* 0x00BBGGRR (o que a ponte entrega, CT32 do GS) para 0x00RRGGBB (o das telas do kit) */
static uint32_t rgb(uint32_t bgr) {
  return ((bgr & 0xFFu) << 16) | (bgr & 0xFF00u) | ((bgr >> 16) & 0xFFu);
}
static int aceso(uint32_t c) { return ((c >> 16) & 255) + ((c >> 8) & 255) + (c & 255) > 40; }

/* A caveira em 16 x 16: cada ponto e a media dos pontos acesos de 3 x 3 amostras do quadrado de 1,5 x
   1,5 da original (vazio se menos de 4 das 9 estao acesas). Depois 12 quadros: um brilho que corre na
   diagonal (6 quadros) e 6 parados, como metal. */
static int monta_icone(const uint32_t *quadro) {
  static uint32_t base[ICONE * ICONE];
  int acesos = 0;
  for (int ty = 0; ty < ICONE; ++ty)
    for (int tx = 0; tx < ICONE; ++tx) {
      unsigned r = 0, g = 0, b = 0, n = 0;
      for (int ky = 0; ky < 3; ++ky)
        for (int kx = 0; kx < 3; ++kx) {
          const int sx = CAV_X + (tx * 3 + kx) / 2, sy = CAV_Y + (ty * 3 + ky) / 2;
          const uint32_t c = rgb(quadro[sy * RNRR_LARGURA + sx]);
          if (!aceso(c)) continue;
          r += (c >> 16) & 255, g += (c >> 8) & 255, b += c & 255, ++n;
        }
      uint32_t c = 0;
      if (n >= 4) {
        c = ((r / n) << 16) | ((g / n) << 8) | (b / n);
        if (!c) c = 0x010101u;   /* 0 e transparente no kit */
        ++acesos;
      }
      base[ty * ICONE + tx] = c;
    }
  if (acesos < 40 || acesos > 200) return 0;   /* nao e a caveira (ROM diferente?) */
  for (int k = 0; k < ICONE_QUADROS; ++k)
    for (int i = 0; i < ICONE * ICONE; ++i) {
      uint32_t c = base[i];
      const int d = (i % ICONE + i / ICONE) - k * 6;   /* a faixa do brilho: x + y perto de 6k */
      if (c && k < 6 && d >= -2 && d <= 2) {
        const int mais = d == 0 ? 90 : 45;
        int r = (int)((c >> 16) & 255) + mais, g = (int)((c >> 8) & 255) + mais, b = (int)(c & 255) + mais;
        c = (uint32_t)((r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b));
      }
      g_icone[k][i] = c;
    }
  return 1;
}

int tema_rnrr_captura(const uint8_t *rom, void (*passo)(void *ctx, int feito, int total), void *ctx) {
  static uint32_t quadro[RNRR_LARGURA * RNRR_ALTURA];
  g_tem = 0;
  if (!rom || !rnrr_jogo_inicia(rom)) return -1;
  for (int q = 0; q < TEMA_RNRR_QUADROS; ++q) {
    const int desenha = q == Q_CENA || q == Q_ICONE;
    int amostras = 0;
    const char *erro = NULL;
    /* sem som (o buffer NULL descarta) e sem desenho, menos nos dois quadros que interessam */
    if (!rnrr_jogo_quadro(botoes(q), 0, desenha ? quadro : NULL, RNRR_LARGURA, NULL, 0, &amostras, &erro)) {
      g_tem = 0;
      return -1;
    }
    if (q == Q_FONTE) {
      const int base = ptbr_base_fonte(rnrr_jogo_vram());
      if (base >= 0) {
        memcpy(g_fonte, rnrr_jogo_vram() + base, sizeof g_fonte);
        g_tem |= TEMA_RNRR_FONTE;
      }
    } else if (q == Q_CENA) {
      int acesos = 0;
      memset(g_cena, 0, sizeof g_cena);
      /* As linhas do copyright (embaixo) brigavam com o rodape das telas: a cena apaga de FADE_Y para
         baixo, em FADE_N linhas. E a cena ja fica escurecida aqui (CLARO de 256), uma vez so: o kit
         escurecendo a cada quadro (KitTema.escurece) custava 14 ms por quadro no PS2 (medido com
         -DRNRR_MEDE_TEMA) e a tela AJUSTES passava dos 16,7 ms. */
      enum { FADE_Y = 158, FADE_N = 14, CLARO = 106 };
      for (int y = 0; y < RNRR_ALTURA; ++y) {
        const int k = (y < FADE_Y ? 256 : y >= FADE_Y + FADE_N ? 0 : (FADE_Y + FADE_N - y) * 256 / FADE_N) * CLARO / 256;
        for (int x = 0; x < RNRR_LARGURA; ++x) {
          uint32_t c = rgb(quadro[y * RNRR_LARGURA + x]);
          acesos += aceso(c);
          if (k < 256)
            c = (((c >> 16 & 255) * k >> 8) << 16) | (((c >> 8 & 255) * k >> 8) << 8) | ((c & 255) * k >> 8);
          g_cena[y * W + SNES_X + x] = c;
        }
      }
      if (acesos > RNRR_LARGURA * RNRR_ALTURA / 4) g_tem |= TEMA_RNRR_CENA;   /* a tela-titulo e cheia */
    } else if (q == Q_ICONE) {
      if (monta_icone(quadro)) g_tem |= TEMA_RNRR_ICONE;
    }
    if (passo && q % 30 == 0) passo(ctx, q, TEMA_RNRR_QUADROS);
  }
  return g_tem;
}

const uint32_t *tema_rnrr_cena(void) { return g_cena; }
const uint8_t *tema_rnrr_fonte(void) { return g_fonte; }

static int fundo(void *ctx, uint32_t *px, int w, int h, int frame) {
  (void)ctx, (void)frame;
  if (!(g_tem & TEMA_RNRR_CENA) || w != W || h != H) return 0;
  memcpy(px, g_cena, sizeof g_cena);
  return 1;
}

/* Letra do jogo: a fonte so tem maiusculas (ASCII $20-$5F); minuscula usa a maiuscula (o jogo escreve
   tudo em maiusculas) e as acentuadas vem dos glifos que o port desenhou para a traducao (ptbr). So o
   corpo da letra (plano 0); a sombra do jogo fica de fora (o kit desenha uma por baixo).
   Mais estreita que no jogo: as letras tem a perna da esquerda de 3 pontos (colunas 0 a 2); as colunas 1
   e 2 viram uma so, e a letra fica com 6 de largura (7 com o espaco). Com as 8 do jogo os textos das telas
   do kit (feitos para a fonte de 6 pontos do PS2SDK) passavam da caixa. O hifen do jogo fica embaixo
   (linhas 6 e 7): nas telas ele sobe para o meio (linhas 3 e 4). */
static int letra(void *ctx, unsigned c, KitLetra *g) {
  (void)ctx;
  const uint8_t *t = NULL;
  if (c >= 'a' && c <= 'z') c -= 32;
  else if (c >= 0xE0 && c <= 0xFE && c != 0xF7) c -= 32;   /* á..þ -> Á..Þ (Latin-1) */
  if (c == ' ') {
    memset(g, 0, sizeof *g);
    g->larg = 2, g->alt = 8;   /* espaco estreito: os textos das telas do kit cabem nas caixas */
    return 1;
  }
  /* os simbolos # % & * ; < = > @ [ \ ] viram acentuadas no jogo (ptbr): ficam com a fonte do kit */
  if (c >= 0x21 && c <= 0x5F && !strchr("#%&*;<=>@[\\]", (int)c))
    t = g_fonte + (c - 0x20) * 16;
  else if (c >= 0xC0)
    t = ptbr_glifo_letra(c);
  if (!t) return 0;
  memset(g, 0, sizeof *g);
  unsigned o[8];
  for (int r = 0; r < 8; ++r) o[r] = c == '-' ? (r == 3 || r == 4 ? t[(r + 3) * 2] : 0u) : t[r * 2];
  /* a coluna que sai: a primeira igual a da esquerda em todas as linhas (a letra nao muda de forma: I, T,
     H...); se nenhuma, a 2 junta com a 1 (a perna grossa da esquerda: O, C, A...) */
  int sai = 0;
  for (int x = 1; x < 7 && !sai; ++x) {
    int igual = 1;
    for (int r = 0; r < 8 && igual; ++r) igual = ((o[r] >> (7 - x)) & 1u) == ((o[r] >> (8 - x)) & 1u);
    if (igual) sai = x;
  }
  int larg = 0;
  for (int r = 0; r < 8; ++r) {
    /* bit 7 = coluna 0; a coluna 7 so tem sombra no jogo e fica de fora */
    unsigned linha;
    if (sai) {
      const unsigned esq = 0xFF00u >> sai & 0xFFu;   /* colunas antes da que sai */
      linha = (o[r] & esq) | ((o[r] << 1) & ~esq & 0xFCu);
    } else {
      linha = (o[r] & 0x80u) | ((o[r] | (o[r] << 1)) & 0x40u) | ((o[r] << 1) & 0x3Cu);
    }
    g->linhas[r] = (uint16_t)(linha << 8);
    for (int x = 0; x < 8; ++x)
      if ((linha >> (7 - x)) & 1u) larg = x + 1 > larg ? x + 1 : larg;
  }
  if (!larg) return 0;   /* glifo vazio: a letra nao existe nesta fonte */
  /* pontuacao (. , : ( ) / ...) sem as colunas vazias da esquerda: menos espaco nos textos compridos */
  if (!(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') && c < 0xC0) {
    unsigned todas = 0;
    for (int r = 0; r < 8; ++r) todas |= g->linhas[r];
    while (!(todas & 0x8000u)) {
      todas <<= 1, --larg;
      for (int r = 0; r < 8; ++r) g->linhas[r] = (uint16_t)(g->linhas[r] << 1);
    }
  }
  g->larg = (uint8_t)larg, g->alt = 8;
  return 1;
}

void tema_rnrr_monta(KitTema *t) {
  kit_tema_padrao(t);
  /* cores da tela-titulo: o dourado e o laranja da logomarca, caixas quase pretas */
  t->destaque = 0xFFC828u;
  t->texto = 0xD8D8E4u;
  t->texto_forte = 0xFFFFFFu;
  t->rotulo = 0xFF9838u;
  t->apagado = 0x8C8CA0u;
  t->aviso = 0xFF5A30u;
  t->caixa = 0x0C0C18u;
  t->borda = 0xD06A18u;
  t->marcado_fundo = 0x7A2010u;
  t->linha_marcada = 0x4E160Cu;
  t->moldura = 0xD06A18u;
  t->moldura_escura = 0x5E2608u;
  t->link = 0x68C8FFu;
  if (g_tem & TEMA_RNRR_CENA) {
    t->fundo = fundo;
    t->escurece = 0;   /* a cena ja vem escurecida da captura (CLARO): o kit nao mexe a cada quadro */
    t->caixa_estilo = KIT_CAIXA_DUPLA;
    t->caixa_opaca = 215;
    t->sem_moldura = 1;
    t->contorno_texto = 1;
  }
  if (g_tem & TEMA_RNRR_FONTE) {
    t->letra = letra;
    t->letra_espaco = 1;
  }
  if (g_tem & TEMA_RNRR_ICONE) {
    t->icone = &g_icone[0][0];
    t->icone_w = ICONE, t->icone_h = ICONE;
    t->icone_quadros = ICONE_QUADROS, t->icone_ritmo = 4;
  }
}
