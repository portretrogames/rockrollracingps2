/* teste_jogo_pc.c - confere a ponte ps2/jogo.c no PC: roda N quadros pelo
 * rnrr_jogo_quadro (sem controle) e da os mesmos CRCs do bench_pc (imagem: o
 * quadro inteiro do nucleo, 256 x 240 BGR555; som: todas as amostras).
 * Uso: teste_jogo_pc <rom.sfc> <quadros> [crc_imagem crc_som]. Sem os CRCs, 2400
 * quadros confere com 7015488A / 8DF55C11 e 7200 com D53C3CC4 / 6595B005
 * (LEIA-PRIMEIRO); outros numeros de quadros so mostram. Tambem confere a
 * conversao para 32 bits. Sai com 1 se algo nao bater. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../ps2/jogo.h"

static uint32_t tab[256];
static uint32_t crc(uint32_t c, const void *d, size_t n) {
  const uint8_t *p = d;
  while (n--) c = tab[(c ^ *p++) & 0xFFu] ^ (c >> 8);
  return c;
}

int main(int argc, char **argv) {
  if (argc != 3 && argc != 5) { fprintf(stderr, "uso: %s rom.sfc quadros [crc_imagem crc_som]\n", argv[0]); return 2; }
  for (uint32_t i = 0; i < 256; i++) {
    uint32_t c = i;
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    tab[i] = c;
  }
  static uint8_t rom[RNRR_ROM_BYTES + 1];
  FILE *f = fopen(argv[1], "rb");
  if (!f) { perror(argv[1]); return 1; }
  size_t n = fread(rom, 1, sizeof(rom), f);
  fclose(f);
  if (n != RNRR_ROM_BYTES) { fprintf(stderr, "ROM com %zu bytes\n", n); return 1; }
  unsigned quadros = (unsigned)strtoul(argv[2], NULL, 10);
  if (!rnrr_jogo_inicia(rom)) { fprintf(stderr, "inicia falhou\n"); return 1; }
  static uint32_t px[RNRR_LARGURA * RNRR_ALTURA];
  static int16_t som[RNRR_MAX_AMOSTRAS * 2];
  uint32_t ci = 0xFFFFFFFFu, cs = 0xFFFFFFFFu;
  unsigned long amostras = 0, ruins = 0;
  int maior = 0;
  for (unsigned q = 0; q < quadros; q++) {
    int a = 0;
    const char *erro = NULL;
    if (!rnrr_jogo_quadro(0, 0, px, RNRR_LARGURA, som, RNRR_MAX_AMOSTRAS, &a, &erro)) {
      printf("parou no quadro %u: %s\n", q, erro);
      return 1;
    }
    const uint16_t *q16 = rnrr_jogo_quadro16();
    if (!q16) { printf("quadro16 desalinhado\n"); return 1; }
    ci = crc(ci, q16, 256u * 240u * 2u);
    cs = crc(cs, som, (size_t)a * 4u);
    amostras += (unsigned long)a;
    if (a > maior) maior = a;
    for (unsigned i = 0; i < RNRR_LARGURA * RNRR_ALTURA; i += 97) {   /* conversao, por amostragem */
      uint16_t c = q16[i];
      uint32_t r = c & 31u, g = (c >> 5) & 31u, b = (c >> 10) & 31u;
      uint32_t e = ((r << 3) | (r >> 2)) | (((g << 3) | (g >> 2)) << 8) | (((b << 3) | (b >> 2)) << 16);
      if (px[i] != e) ruins++;
    }
  }
  printf("quadros %u, amostras %lu (maior quadro %d), conversao errada %lu\n", quadros, amostras, maior, ruins);
  printf("imagem: crc %08X\nsom: crc %08X\n", (unsigned)~ci, (unsigned)~cs);
  uint32_t ei = 0, es = 0;
  int conferir = 1;
  if (argc == 5) ei = (uint32_t)strtoul(argv[3], NULL, 16), es = (uint32_t)strtoul(argv[4], NULL, 16);
  else if (quadros == 2400) ei = 0x7015488Au, es = 0x8DF55C11u;
  else if (quadros == 7200) ei = 0xD53C3CC4u, es = 0x6595B005u;
  else conferir = 0;
  int erro = ruins != 0;
  if (conferir && ((uint32_t)~ci != ei || (uint32_t)~cs != es)) {
    printf("CRC DIFERENTE do esperado (imagem %08X, som %08X)\n", (unsigned)ei, (unsigned)es);
    erro = 1;
  }
  printf("teste: %s\n", erro ? "ERRO" : conferir ? "OK" : "OK (sem CRC esperado)");
  return erro;
}
