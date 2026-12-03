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

/* ROM do jogador: nomes procurados (zip e cartucho), na ordem; tamanho e CRC32 esperados.
   Desembaracar G (03/12/2026): as mensagens do ps2/main.c sao montadas daqui (antes repetiam o
   nome, a pasta, o tamanho e o CRC em texto). NOME e CURTA: o nome do arquivo sem a extensao. */
#define JOGO_SNES_ROM_NOME  "Rock N' Roll Racing (USA)"
#define JOGO_SNES_ROM_CURTA "RNRR"
#define JOGO_SNES_ROM_NOMES JOGO_SNES_ROM_NOME ".zip", JOGO_SNES_ROM_CURTA ".ZIP", "rnrr.zip", \
    JOGO_SNES_ROM_CURTA ".SFC", JOGO_SNES_ROM_CURTA ".SMC", JOGO_SNES_ROM_NOME ".sfc", \
    JOGO_SNES_ROM_NOME ".smc", "rnrr.sfc", "rnrr.smc"
#define JOGO_SNES_ROM_BYTES     1048576u
#define JOGO_SNES_ROM_BYTES_TXT "1.048.576"   /* o mesmo numero, como aparece nas mensagens */
/* O CRC escrito uma vez so (sem o 0x): vira o numero e o texto das mensagens. */
#define JOGO_SNES_ROM_CRC_HEX 7D06F473
#define JOGO_SNES_JUNTA_(a, b) a##b
#define JOGO_SNES_JUNTA(a, b) JOGO_SNES_JUNTA_(a, b)
#define JOGO_SNES_TEXTO_(x) #x
#define JOGO_SNES_TEXTO(x) JOGO_SNES_TEXTO_(x)
/* UINT32_C por uma macro intermediaria: na glibc ele cola o U direto no argumento (c ## U), sem
   expandir o JUNTA antes; a newlib do PS2 aceitava sem isso (revisao 03/12/2026). */
#define JOGO_SNES_U32_(x) UINT32_C(x)
#define JOGO_SNES_ROM_CRC     JOGO_SNES_U32_(JOGO_SNES_JUNTA(0x, JOGO_SNES_ROM_CRC_HEX))
#define JOGO_SNES_ROM_CRC_TXT JOGO_SNES_TEXTO(JOGO_SNES_ROM_CRC_HEX)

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
