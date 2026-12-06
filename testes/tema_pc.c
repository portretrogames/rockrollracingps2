/* tema_pc.c - kit 0.21 no PC: a captura do tema (ps2/tema_rnrr.c) com a ROM do jogador e as telas do kit
 * com o tema, gravadas em PPM, sem console.
 *   bash testes/compilar_tema_pc.sh
 *   build/tema_pc/tema <rom.sfc> [pasta] [msx.bin]
 * Confere tambem que o jogo continua depois da captura (o port segue dali: tema_rnrr.h): mais 600 quadros,
 * com START no 300 (sai do menu para a escolha do piloto), sem o nucleo parar; o ultimo vai em continua.ppm.
 * msx.bin: a fonte 8x8 do PS2SDK (2048 bytes, a .rodata do font.o da libdebug), para as letras que a fonte
 * do jogo nao tem; sem ela essas letras saem riscadas. As telas ficam na pasta (fora do git: so a sua ROM).
 * Sai com 1 se a captura falhar ou o jogo parar depois dela. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "jogo.h"
#include "jogo_snes.h"
#include "tema_rnrr.h"
#include "kit/abertura.h"
#include "kit/ajustes.h"

unsigned char msx[256 * 8];
static const char *pasta;
static uint32_t quadro[FORMATO_W * FORMATO_H];
static void grava(const char *nome, const uint32_t *p, int w, int h) {
  if (!pasta) return;
  char arq[1024];
  snprintf(arq, sizeof arq, "%s/%s.ppm", pasta, nome);
  FILE *f = fopen(arq, "wb");
  if (!f) { perror(arq); exit(2); }
  fprintf(f, "P6\n%d %d\n255\n", w, h);
  for (int i = 0; i < w * h; i++) {
    unsigned char c[3] = {(unsigned char)(p[i] >> 16), (unsigned char)(p[i] >> 8), (unsigned char)p[i]};
    fwrite(c, 1, 3, f);
  }
  fclose(f);
}

static int quadro_n;
static void mostra(void *ctx, uint32_t *q, int brilho) {
  (void)ctx, (void)brilho;
  char nome[32];
  if (quadro_n == 200 || quadro_n == 400 || quadro_n == 700) {
    snprintf(nome, sizeof nome, "abertura_%04d", quadro_n);
    grava(nome, q, KIT_ABERTURA_W, KIT_ABERTURA_H);
  }
  quadro_n++;
}

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "uso: %s rom.sfc [pasta] [msx.bin]\n", argv[0]); return 2; }
  pasta = argc > 2 ? argv[2] : NULL;
  for (int i = 0; i < 256 * 8; i++) msx[i] = (unsigned char)(i & 1 ? 0x81 : 0xFF);
  if (argc > 3) {
    FILE *m = fopen(argv[3], "rb");
    if (!m || fread(msx, 1, sizeof msx, m) != sizeof msx) { fprintf(stderr, "msx.bin: 2048 bytes\n"); return 2; }
    fclose(m);
  }
  static uint8_t rom[RNRR_ROM_BYTES + 1];
  FILE *f = fopen(argv[1], "rb");
  if (!f) { perror(argv[1]); return 1; }
  const size_t n = fread(rom, 1, sizeof rom, f);
  fclose(f);
  if (n != RNRR_ROM_BYTES) { fprintf(stderr, "ROM com %zu bytes\n", n); return 1; }

  const clock_t t0 = clock();
  const int tem = tema_rnrr_captura(rom, NULL, NULL);
  const double ms = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC;
  if (tem < 0) { printf("o jogo parou na captura\n"); return 1; }
  printf("captura: cena %d fonte %d icone %d (%d quadros, %.0f ms no PC)\n", !!(tem & TEMA_RNRR_CENA),
         !!(tem & TEMA_RNRR_FONTE), !!(tem & TEMA_RNRR_ICONE), TEMA_RNRR_QUADROS, ms);
  int erro = tem != (TEMA_RNRR_CENA | TEMA_RNRR_FONTE | TEMA_RNRR_ICONE);
  {   /* o jogo continua dali */
    static uint32_t px[RNRR_LARGURA * RNRR_ALTURA], rgb[RNRR_LARGURA * RNRR_ALTURA];
    for (int q = 0; q < 600 && !erro; ++q) {
      int a = 0;
      const char *e = NULL;
      if (!rnrr_jogo_quadro(q >= 300 && q < 304 ? 0x0008u : 0, 0, px, RNRR_LARGURA, NULL, 0, &a, &e)) {
        printf("o jogo parou depois da captura (quadro %d): %s\n", q, e);
        erro = 1;
      }
    }
    for (int i = 0; i < RNRR_LARGURA * RNRR_ALTURA; ++i)
      rgb[i] = (px[i] & 0xFFu) << 16 | (px[i] & 0xFF00u) | (px[i] >> 16 & 0xFFu);
    grava("continua", rgb, RNRR_LARGURA, RNRR_ALTURA);
  }

  KitTema t;
  tema_rnrr_monta(&t);
  kit_tema(&t);
  grava("cena", tema_rnrr_cena(), FORMATO_W, FORMATO_H);
  KitAjustesJogo j = {JOGO_SNES_TITULO_AJUSTES, JOGO_SNES_PASTA, JOGO_SNES_PASTA_MC, 0, 0};
  kit_ajustes_jogo(&j);
  char nome[32];
  for (int idioma = 0; idioma < 2; idioma++)
    for (int linha = 0; linha < AJUSTE_LINHAS; linha++) {
      Ajustes a = {linha, 1, linha == 1, idioma, linha == 0 ? 4 : -1, 2, 9, NULL, "Ajustes: mass:/APPS/RNRR"};
      kit_ajustes(quadro, msx, &a, 33 + linha * 4);
      snprintf(nome, sizeof nome, "ajustes_%d_%d", idioma, linha);
      grava(nome, quadro, FORMATO_W, FORMATO_H);
    }
  kit_ajustes_carregando(quadro, msx, "Ligando o SNES...", 3, 4, 12); grava("carregando", quadro, FORMATO_W, FORMATO_H);
  kit_ajustes_confirma(quadro, msx, 1, 0, 9, 20); grava("confirma", quadro, FORMATO_W, FORMATO_H);
  {
    static const char *const nomes[] = {"Dinheiro infinito", "Vidas infinitas", "Turbo sem fim", "Começa na divisão A"};
    FormatoTrapaca it[4];
    for (int i = 0; i < 4; i++) it[i] = (FormatoTrapaca){nomes[i], i == 1, true};
    ListaTrapacas l = {it, 4, 1, 0, "mass:/APPS/RNRR/TRAPACAS.TXT", false};
    kit_ajustes_trapacas(quadro, msx, &l, 40, NULL); grava("trapacas", quadro, FORMATO_W, FORMATO_H);
  }
  KitAbertura ab = {JOGO_SNES_INTRO_L1, JOGO_SNES_INTRO_L2, "v0.2", JOGO_SNES_APOIO_L3, JOGO_SNES_APOIO_L4,
                    NULL, mostra, NULL, 0, NULL, NULL};
  kit_abertura(&ab);
  printf("tema_pc: %s\n", erro ? "ERRO" : "OK");
  return erro;
}
