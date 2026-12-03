/*
 * snes/desenho.h — o que a abertura e a tela AJUSTES desenham igual (kit 0.9.0, desembaraçar D).
 * Antes cada uma tinha o seu fill() e a sua paleta copiados.
 */
#ifndef KSNES_DESENHO_H
#define KSNES_DESENHO_H
#include <stdint.h>

/* paleta comum (0x00RRGGBB) */
enum {
  KSNES_DOURADO = 0xF2C14E, KSNES_TEXTO = 0xC8D0F0, KSNES_CINZA = 0x8890B0, KSNES_BRANCO = 0xFFFFFF
};

/* Corpo do fill() de cada tela: retângulo cheio, recortado a W x H, no buffer PX (expressão
 * re-lida a cada pixel, como antes). Macro e não função para o código de máquina ficar idêntico
 * ao de antes (com função inline o gcc reordena os registradores na tela AJUSTES). */
#define KSNES_FILL_CORPO(PX, W, H, x, y, w, h, rgb)          \
  do {                                                       \
    for (int j = (y); j < (y) + (h); j++)                    \
      if ((unsigned)j < (H))                                 \
        for (int i = (x); i < (x) + (w); i++)                \
          if ((unsigned)i < (W)) (PX)[j * (W) + i] = (rgb);  \
  } while (0)

/* Texto da tela "APOIE O PROJETO": o jogo pode trocar no jogo_snes.h (antes falava do Tekken 3 fixo). */
#ifndef JOGO_SNES_APOIO_L3
#define JOGO_SNES_APOIO_L3 "proximos ports."
#endif
#ifndef JOGO_SNES_APOIO_L4
#define JOGO_SNES_APOIO_L4 ""
#endif

#endif
