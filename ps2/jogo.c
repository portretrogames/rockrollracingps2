/* jogo.c - liga o nucleo (nucleo/v10_2_machine.h) a camada do PS2. Veja jogo.h. */
#include "ptbr.h"   /* v4m */
#include "jogo.h"

#include <string.h>

#include "v10_2_apu.h"
#include "v10_2_machine.h"
#ifdef RNRR_QUADRO
#include "quadro.h"   /* v3e: modo quadro (padrao do port; o bench escolhe) */
#include "desenho_gs.h"   /* v3h: desenho pelo GS (so no modo quadro) */
#endif

/* desembaracar G (03/12/2026): o tamanho conferido pelo files.c (jogo_snes.h) e o que o nucleo liga */
_Static_assert(JSV10_2_ROM_SIZE == RNRR_ROM_BYTES, "RNRR_ROM_BYTES (jogo_snes.h) difere do JSV10_2_ROM_SIZE do nucleo");

/* A maquina tem ~511 KB: fica no bss, nunca na pilha nem em malloc. */
static JSV10_2Machine g_m;
static bool g_ligado;
static bool g_gs;   /* v3h: a imagem sai pelo GS (rnrr_jogo_gs); pixels nao e preenchido */

/* Passos (instrucoes do 65816) sem quadro pronto antes de desistir. Um quadro
   tem 357.368 ciclos do relogio mestre, ou seja, dezenas de milhares de
   instrucoes; 2 milhoes so acontece se o nucleo travou num laco sem quadro. */
enum { PASSOS_POR_QUADRO_MAX = 2000000 };

/* Som: o nucleo chama som() a cada amostra (32 kHz). Vai direto para o buffer
   do quadro que o main.c passou; o que nao couber e descartado e contado. */
static int16_t *g_som;
static int g_som_max, g_som_n;
static uint32_t g_som_perdidas;

static void som(void *ctx, int16_t l, int16_t r) {
  (void)ctx;
  if (g_som_n < g_som_max) {
    g_som[2 * g_som_n] = l;
    g_som[2 * g_som_n + 1] = r;
    ++g_som_n;
  } else {
    ++g_som_perdidas;
  }
}

/* Ordem serial (bit 0 = B ... bit 11 = R) para a palavra do controle do nucleo
   (B = 0x8000 ... R = 0x0010): o bit i vai para o bit 15 - i. Cima+Baixo e
   Esquerda+Direita juntos nao existem num controle de SNES: os dois somem. */
static uint16_t para_snes(uint16_t serial) {
  if ((serial & 0x30u) == 0x30u) serial &= (uint16_t)~0x30u;   /* cima + baixo */
  if ((serial & 0xC0u) == 0xC0u) serial &= (uint16_t)~0xC0u;   /* esquerda + direita */
  uint16_t w = 0;
  for (int i = 0; i < 12; ++i)
    if (serial & (1u << i)) w |= (uint16_t)(0x8000u >> i);
  return w;
}

/* Depois de um erro: o nucleo nao roda mais e o som nao aponta para o buffer do main.c. */
static void desliga(void) {
  js_v10_2_shutdown(&g_m);
  g_ligado = false;
  g_som = NULL, g_som_max = 0;
}

/* A partida (set_sink, power_on, js_quadro_liga) e repetida no testes/bench_pc.c, que nao usa esta
   ponte (modos BASE/EXATO): mudando aqui, mude la (desembaracar I, 03/12/2026). */
bool rnrr_jogo_inicia(const uint8_t *rom) {
  if (!rom) return false;
  if (g_ligado) js_v10_2_shutdown(&g_m);
  g_ligado = false;
  g_som = NULL, g_som_max = 0, g_som_n = 0, g_som_perdidas = 0;
  js_v10_2_apu_set_sink(som, NULL);
  if (!js_v10_2_power_on(&g_m, rom, JSV10_2_ROM_SIZE, NULL)) return false;
#ifdef RNRR_QUADRO
  if (!js_quadro_liga(&g_m)) return false;
#endif
  g_ligado = true;
  return true;
}

/* BGR555 (vermelho nos bits 0-4) para 0x00BBGGRR de 8 bits por cor, repetindo os
   3 bits de cima nos de baixo (31 -> 255). Le byte a byte: o quadro do nucleo e
   um uint8_t[] e pode nao estar alinhado a 2. */
static void converte(uint32_t *pixels, unsigned pitch) {
  const uint8_t *src = g_m.published_framebuffer;
  for (unsigned y = 0; y < RNRR_ALTURA; ++y) {
    uint32_t *dst = pixels + (size_t)y * pitch;
    const uint8_t *s = src + (size_t)y * JSV10_2_FRAME_WIDTH * 2u;
    for (unsigned x = 0; x < RNRR_LARGURA; ++x) {
      uint32_t c = (uint32_t)s[2 * x] | ((uint32_t)s[2 * x + 1] << 8);
      /* r, g e b de 5 bits ja nos lugares de 8 bits (bits 3-7, 11-15, 19-23) */
      uint32_t v = ((c & 0x001Fu) << 3) | ((c & 0x03E0u) << 6) | ((c & 0x7C00u) << 9);
      dst[x] = v | ((v >> 5) & 0x00070707u);
    }
  }
}

static void (*g_antes_quadro)(uint8_t *wram);   /* v4m: trapacas */
void rnrr_jogo_antes_quadro(void (*f)(uint8_t *wram)) { g_antes_quadro = f; }

bool rnrr_jogo_quadro(uint16_t p1, uint16_t p2, uint32_t *pixels, unsigned pitch, int16_t *stereo,
                      int max_amostras, int *amostras, const char **erro) {
  static const char *const sem_jogo = "o jogo nao foi iniciado";
  if (amostras) *amostras = 0;
  if (!g_ligado) {
    if (erro) *erro = sem_jogo;
    return false;
  }
  if (g_antes_quadro) g_antes_quadro(g_m.wram);
  g_som = stereo;
  g_som_max = stereo ? max_amostras : 0;
  g_som_n = 0;
  /* v3: quadro que nao vai para a tela nao e desenhado (o PPU pula as linhas e nao
     publica); o jogo e o som sao os mesmos (CRC do som igual no bench). */
  g_m.ppu.ps2_sem_desenho = pixels ? 0u : 1u;
  js_v10_2_set_controller_state(&g_m, 0, para_snes(p1));
  js_v10_2_set_controller_state(&g_m, 1, para_snes(p2));

  JSV10_2Stop stop;
#ifdef RNRR_QUADRO
  if (!js_quadro_roda(&g_m, pixels != NULL, &stop)) {
    if (erro) *erro = "o jogo parou (contexto que a base nao provou)";
    desliga();
    return false;
  }
#else
  if (g_ptbr) ptbr_glifos(&g_m.ppu);   /* v4m (revisao): no modo exato tambem (no quadro: js_quadro_roda) */
#endif
  for (uint32_t passos = 0; !js_v10_2_frame_ready(&g_m); ++passos) {
    if (passos >= PASSOS_POR_QUADRO_MAX) {
      if (erro) *erro = "o nucleo nao terminou o quadro";
      desliga();
      return false;
    }
    js_v10_2_stop_clear(&stop);
    if (js_v10_2_step(&g_m, &stop) != JS_EXEC_OK) {
      /* O motivo detalhado (stop.reason, endereco) vai no log do main.c mais tarde. */
      if (erro) *erro = "o nucleo parou (instrucao ou estado que a recompilacao nao cobre)";
      desliga();
      return false;
    }
  }
  if (pixels && !g_gs) converte(pixels, pitch ? pitch : RNRR_LARGURA);
  js_v10_2_frame_acknowledge(&g_m);
  g_som = NULL;
  g_som_max = 0;
  if (amostras) *amostras = g_som_n;
  return true;
}

const uint16_t *rnrr_jogo_quadro16(void) {
  const uint8_t *p = g_m.published_framebuffer;
  if ((uintptr_t)p & 1u) return NULL;   /* desalinhado: use rnrr_jogo_quadro com pixels */
  return (const uint16_t *)(const void *)p;
}


bool rnrr_jogo_gs(const struct GsAlvo *alvo) {
#ifdef RNRR_QUADRO
  if (!g_ligado) return false;
  if (alvo) gs_liga(&g_m.ppu, alvo, 0);
  else gs_desliga(&g_m.ppu);
  g_gs = alvo != NULL;
  return true;
#else
  (void)alvo;
  return false;
#endif
}

const uint8_t *rnrr_jogo_vram(void) { return g_m.ppu.vram; }
