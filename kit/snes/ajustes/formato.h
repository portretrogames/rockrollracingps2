#ifndef KSNES_FORMATO_H
#define KSNES_FORMATO_H
#include <stdbool.h>
#include <stdint.h>

/* Telas da abertura desenhadas num quadro de 320 x 224 (formato.c):
   carregando, AJUSTES (video, tela, idioma, trapacas), o teste do modo de
   video novo e a lista de trapacas. Cada pixel e 0x00RRGGBB. fonte: a fonte
   8x8 do PS2SDK. v4m (pedido do Guilherme, como o Mario atual): o video e so
   240p ou 480p, e sairam a suavizacao e as scanlines. */
enum { FORMATO_W = 320, FORMATO_H = 224 };

/* 16:9 só no 480p (kit 0.9.6, decisão do Guilherme para todos os ports, como no Mario v0.14.1): no 240p cada
   pixel do SNES no 16:9 fica com 1,5 ponto (largura 512, colunas de 1 e 2 pontos) ou 3,75 (1280). No 240p o jogo
   fica em 4:3 e a escolha 16:9 continua guardada, valendo de novo no 480p. A tela AJUSTES já mostra assim
   (linha Tela em cinza, sem setas, com o aviso); o port usa isto para o vídeo e para não trocar a opção. */
static inline int formato_16_9_vale(int video) { return video == 1; }

/* Linhas da tela AJUSTES, de cima para baixo. */
enum { AJUSTE_VIDEO, AJUSTE_TELA, AJUSTE_IDIOMA, AJUSTE_TRAPACAS, AJUSTE_JOGAR, AJUSTE_LINHAS };

typedef struct {
  int linha;     /* AJUSTE_* marcada */
  int video;     /* 0 = 240p, 1 = 480p (os mesmos numeros de files.h) */
  int tela;      /* 0 = 4:3, 1 = 16:9 (escolha guardada; só vale no 480p, ver formato_16_9_vale) */
  int idioma;    /* 0 = portugues, 1 = ingles (os textos da tela tambem) */
  int segundos;  /* comeca sozinho em tantos segundos; < 0 sem contagem */
  int trapacas, trapacas_total;  /* ligadas / no arquivo (0 = sem arquivo) */
  const char *aviso;     /* linha em laranja no rodape, ou NULL */
  const char *situacao;  /* linha cinza no rodape (onde fica o save), ou NULL */
} Ajustes;

void formato_ajustes(uint32_t *px, const unsigned char *fonte, const Ajustes *a, int frame);

/* Enquanto carrega o jogo: etapa passo de passos. */
void formato_carregando(uint32_t *px, const unsigned char *fonte, const char *etapa, int passo,
                        int passos, int frame);

/* No modo de video novo: "A imagem apareceu?" com a contagem. */
void formato_confirma(uint32_t *px, const unsigned char *fonte, int video, int idioma, int segundos,
                      int frame);

/* Lista de trapacas (TRAPACAS.TXT, como no Mario): uma por linha, ligada ou nao. */
typedef struct {
  const char *nome;
  bool ligada, valida;  /* valida = algum codigo foi aceito */
} FormatoTrapaca;

typedef struct {
  const FormatoTrapaca *itens;
  int n, marcada, idioma;
  const char *lugar;  /* de onde veio o arquivo, ou NULL se nao tem */
  bool no_jogo;       /* aberta com L2+R2+SELECT (o jogo esta pausado) */
} ListaTrapacas;

/* cena: o quadro do jogo (320 x 224, 0x00RRGGBB) para ficar escurecido atras, ou NULL (o fundo
   das outras telas). */
void formato_trapacas(uint32_t *px, const unsigned char *fonte, const ListaTrapacas *l, int frame,
                      const uint32_t *cena);

#endif
