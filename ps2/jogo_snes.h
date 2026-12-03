#ifndef RNRR_JOGO_SNES_H
#define RNRR_JOGO_SNES_H
#include <stdint.h>   /* UINT32_C do CRC (revisao geral 03/12) */
/* jogo_snes.h - o que a camada SNES do kit (kit/snes, ps2-port-kit) precisa saber do
   Rock n' Roll Racing: pastas, nomes e conferencia da ROM, titulos e icone do Memory
   Card. A camada nao conhece o jogo; tudo o que e dele fica aqui. (02/12/2026) */

/* Pasta do pendrive (mass:/APPS/<PASTA>/) e do Memory Card (mc0:/<PASTA_MC>/) */
#define JOGO_SNES_PASTA     "RNRR"
#define JOGO_SNES_PASTA_MC  "RNRRPS2"
/* Prefixo dos arquivos de ajustes: <ARQ>.CFG (Gravador), <ARQ>.OPT/.TMP (port), <ARQ>_O1.BAD */
#define JOGO_SNES_ARQ       "RNRR"

/* ROM do jogador: nomes procurados (zip e cartucho), na ordem; tamanho e CRC32 esperados */
#define JOGO_SNES_ROM_NOMES "Rock N' Roll Racing (USA).zip", "RNRR.ZIP", "rnrr.zip", \
    "RNRR.SFC", "RNRR.SMC", "Rock N' Roll Racing (USA).sfc", "Rock N' Roll Racing (USA).smc", \
    "rnrr.sfc", "rnrr.smc"
#define JOGO_SNES_ROM_BYTES 1048576u
#define JOGO_SNES_ROM_CRC   UINT32_C(0x7D06F473)

/* Textos: abertura (duas linhas) e titulo da tela AJUSTES */
#define JOGO_SNES_INTRO_L1        "Rock n' Roll"
#define JOGO_SNES_INTRO_L2        "Racing"
#define JOGO_SNES_TITULO_AJUSTES  "ROCK N' ROLL RACING"
/* tela "APOIE O PROJETO" (kit 0.9.0): fim do pedido de apoio */
#define JOGO_SNES_APOIO_L3        "proximos ports, como"
#define JOGO_SNES_APOIO_L4        "o Tekken 3 para PS2."

/* Icone do Memory Card (ps2/arquivos/rnrr_icon.h, feito por ferramentas/gerar_icone.py) */
#define JOGO_SNES_ICONE_H     "rnrr_icon.h"
#define JOGO_SNES_ICONE       kRnrrIcon
#define JOGO_SNES_ICONE_SYS   kRnrrIconSys
#define JOGO_SNES_ICONE_NOME  RNRR_ICON_NAME
/* Icone deixado por versoes antigas (usavam o do Mario): apagado quando o novo e gravado */
#define JOGO_SNES_ICONE_ANTIGO "smwps2.icn"

/* Som nas vozes do SPU2 (build com SOM_SPU2=1): a abertura toca o bip pelo caminho dele */
#ifdef RNRR_SOM_SPU2
#define KSNES_SOM_SPU2 1
#endif

#endif
