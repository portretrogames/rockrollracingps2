/* main.c do port Rock n' Roll Racing (RNRR) para PS2. Adaptado do main.c do port
   do Super Mario World v0.13.3: o jogo agora vem de jogo.h (o nucleo e o SNES
   inteiro), sem save de jogo e sem tela larga. */
#include "log.h"
/* 03/12/2026 (medida): monitor do kit 0.7.0 so no RNRR_MON.ELF (MONITOR=1 no compilar_port_ps2.sh).
   As secoes (65816 e o resto do nucleo, PPU->GS, som, espera do ritmo e do vsync, apresentacao,
   envio ao audsrv, camada) estao em nucleo/secoes_monitor.h. Um "quadro" do monitor = um passo do
   jogo (step_game). Sem -DKIT_MONITOR as macros somem. */
#include "secoes_monitor.h"   /* desembaracar G: os numeros das secoes num lugar so */
#ifdef KIT_MONITOR
#include "kit/monitor.h"
#ifdef RNRR_CONTADORES_PORT   /* revisao 03/12: os dois zeram PCR0/PCR1 e um apaga a conta do outro */
#error "MONITOR=1 nao combina com -DRNRR_CONTADORES_PORT (os dois usam os contadores PCR0/PCR1)"
#endif
#else
#define KIT_MON_INICIAR(cfg) (-100)
#define KIT_MON_QUADRO() ((void)0)
#define KIT_MARCA(n) ((void)0)
#define KIT_MON_NOME(n, s) ((void)0)
#endif
#include "trapacas.h"   /* v4m */
#include "ptbr.h"   /* v4m */
#include "abertura/intro.h"
#include "ajustes/formato.h"
#include "arquivos/files.h"
#include "jogo.h"
#ifdef RNRR_SOM_SPU2
#include "som_spu2.h"
#endif
#ifdef RNRR_QUADRO
#include "gs_ps2.h"
#ifdef RNRR_MEDE_PARTES
#include "medida.h"
#ifndef RNRR_PERF_LOG
#error "RNRR_MEDE_PARTES so mostra alguma coisa com -DRNRR_PERF_LOG"
#endif
#endif
#endif
#include <audsrv.h>
#include <delaythread.h>
#include <debug.h>
#include <dmaKit.h>
#include <gsKit.h>
#include <kernel.h>
#include <libpad.h>
#include <loadfile.h>
#include <sifrpc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef RNRR_VERSAO
#define RNRR_VERSAO "dev"
#endif

#include "kit/iop.h"      /* desembaracar C: reinicio do IOP e carga dos IRX pelo kit */
#include "kit/controle.h" /* desembaracar C: controle e Memory Card pelo kit */
#include "kit/cartao.h"
#include "kit/diagnostico.h" /* desembaracar C: kit_relogio e KIT_CICLOS_POR_MS (o Count do EE) */
#include "irx_lista.h"   /* desembaracar D: a mesma lista que o compilar_port_ps2.sh embute */
#include "kit/console.h"      /* kit 0.22: qual PS2 (BIOS) na linha do log */
#include "kit/teste_video.h"  /* kit 0.17: modo de video fixo no ELF de teste da bancada */
#include "kit/tema.h"         /* kit 0.21: as telas com a cara do jogo */
#include "tema_rnrr.h"
#define DECLARE_DRIVER(n) extern unsigned char n##_irx[]; extern unsigned int size_##n##_irx;
RNRR_IRX_LISTA(DECLARE_DRIVER)

/* O quadro do jogo: sempre 256 colunas por 224 linhas (a textura tem TBW 4). */
static uint32_t pixels[RNRR_LARGURA * RNRR_ALTURA] __attribute__((aligned(64)));
static int16_t stereo[RNRR_MAX_AMOSTRAS * 2] __attribute__((aligned(64)));
#ifndef RNRR_SOM_SPU2
#include "reamostra.h"
/* v4l: o som exato sai a 48 kHz convertido no EE com filtro (reamostra.c); antes o audsrv
   convertia 32 -> 48 kHz repetindo amostras (chiado agudo, 22,5 dB de sinal/ruido). O modo SPU2
   continua a 32 kHz (os eventos das vozes andam pela posicao do fluxo PCM). */
#define SOM_HZ 48000
static Reamostra g_ream;
static int16_t stereo48[(RNRR_MAX_AMOSTRAS * 3 / 2 + 2) * 2] __attribute__((aligned(64)));
#else
#define SOM_HZ 32000
#endif
static GSGLOBAL *gs;
static GSTEXTURE texture;
/* v3h: a imagem do jogo sai pelo GS direto na textura (gs_ps2.c); gs_quer = o jogador nao
   desligou (L2+R2+L1 troca entre o GS e o desenhador de software, para comparar). */
#ifdef RNRR_GS_DESLIGADO
static bool gs_desenho, gs_quer = false;   /* teste: comeca no desenhador de software */
#else
static bool gs_desenho, gs_quer = true;
#endif
static bool sound;
static int audio_capacity;  /* bytes no buffer circular do audsrv */
static const char *card_drivers = "nenhum";

/* Video. 240p: como o SNES; o mais nitido pelo cabo AV em qualquer TV
   (testado numa TV de tubo e numa de tela plana). 480i: as mesmas 224 linhas
   mostradas nos dois campos de uma imagem entrelacada, para TVs que nao
   mostram 240p; TVs de tela plana desentrelacam e fica mais suave. 480p:
   componente ou adaptador HDMI; ali cada linha do SNES vira duas da TV. v4m (pedido do
   Guilherme, como o Mario atual): sairam o 480i da tela, a suavizacao (pixels sempre
   nitidos) e as scanlines. wide: tela == 1 (TV em 16:9). */
static struct { int modo; bool p480, wide, compat; } video = {
    KSNES_VIDEO_240P, false, false, false};
static KsnesOptions opcoes;  /* o que e gravado em RNRR.OPT */
/* 16:9 so no 480p (03/12/2026, regra de todos os ports, como no Mario v0.14.1; kit 0.9.6
   formato_16_9_vale): no 240p o jogo fica em 4:3 e a escolha 16:9 continua guardada, valendo de novo no
   480p. A tela AJUSTES do kit ja mostra a linha Tela fixa em 4:3 no 240p, com o aviso no painel. */
static bool tela_16_9_vale(int modo) { return formato_16_9_vale(modo == KSNES_VIDEO_480P); }
static unsigned aviso_16_9_quadros;   /* L2+R2+X fora do 480p: "16:9 SO NO 480P" por 4 s */
static bool opcoes_trocadas;  /* troca feita no jogo ainda nao gravada */

/* L2+R2 + Triangulo: medidor de desempenho. A cada 60 quadros de jogo mostra
   quantos foram desenhados e o tempo medio do EE de um quadro com e sem
   desenho (logica do jogo + PPU), sem contar a espera da TV, e o tempo da
   apresentacao (APRES: avisos, montagem e espera do GS, sem a espera da TV). Com
   RNRR_PERF_LOG, o log da bancada tem tambem a espera da TV por imagem. */
static struct {
  bool on;
  unsigned steps, drawn, presents;
  uint32_t draw_ticks, logic_ticks, present_ticks, vsync_ticks;
  uint32_t som_ticks, inicio;   /* so no log da bancada: envio do som e relogio das 60 passadas */
  uint32_t espera_ticks; int fila_min, fila_max, pulos;   /* ritmo (v3y), so no log */
#ifdef RNRR_CONTADORES_PORT
  uint32_t falhas_i, falhas_d;  /* faltas de cache no nucleo, so no log */
#endif
  char text[64];
} perf;
#ifdef RNRR_CONTADORES_PORT
#ifndef RNRR_PERF_LOG
#error "RNRR_CONTADORES_PORT so mostra alguma coisa com -DRNRR_PERF_LOG"
#endif
/* teste (v3z): faltas de cache de instrucoes (PCR0, evento 6) e de dados (PCR1, evento 6) do EE
   so dentro do rnrr_jogo_quadro (como o bench). Liga com a contagem parada e os contadores
   zerados; o step_game zera de novo a cada passo, longe do bit 31 (o estouro gera excecao). */
static void contadores_liga(void) {
  uint32_t pccr = (1u << 31) | (6u << 15) | (0xFu << 11) | (6u << 5) | (0xFu << 1), zero = 0;
  __asm__ __volatile__("mtps %1, 0\n\tsync.p\n\tmtpc %1, 0\n\tmtpc %1, 1\n\tsync.p\n\t"
                       "mtps %0, 0\n\tsync.p" : : "r"(pccr), "r"(zero));
}
static void contadores_zera(void) {
  uint32_t zero = 0;
  __asm__ __volatile__("mtpc %0, 0\n\tmtpc %0, 1\n\tsync.p" : : "r"(zero));
}
static void contadores_le(uint32_t *c0, uint32_t *c1) {
  uint32_t a, b;
  __asm__ __volatile__("mfpc %0, 0\n\tmfpc %1, 1" : "=r"(a), "=r"(b));
  *c0 = a; *c1 = b;
}
#endif

/* v3z: o passo do jogo roda com a pilha na scratchpad (veja chama_na_spr); -DRNRR_PILHA_NORMAL volta
   a pilha normal. */
#ifndef RNRR_PILHA_NORMAL
#define RNRR_PILHA_SPR 1
#define SPR_BASE 0x70000000u   /* scratchpad do EE */
#define SPR_TAM 0x4000u
#endif
#ifdef RNRR_PILHA_SPR
static void spr_confere(void);
#ifdef RNRR_PERF_LOG
static unsigned spr_usado(void);
#endif
#endif

/* Erros fatais usam a tela de texto do PS2SDK, que nao precisa de outro video. */
static void flip_assincrono(bool ligado);
static void stop_with(const char *reason) {
#ifdef RNRR_QUADRO
  gs_ps2_devolve();   /* revisao geral 03/12: o envio do quadro ao GIF termina antes do init_scr mexer no GS */
#endif
  flip_assincrono(false);   /* a tela de erro troca o modo de video */
  init_scr();
  scr_printf("RETROGAMES  |  ROCK N' ROLL RACING  |  PS2 v" RNRR_VERSAO "\n\n%s\n", reason);
  LOG("RNRR: %s\n", reason);
  /* O IOP repete o que ficou no buffer do audsrv se nada novo chega. */
#ifdef RNRR_SOM_SPU2
  som_spu2_para();   /* v4a: as vozes do SPU2 nao param sozinhas */
#endif
  if (sound) audsrv_stop_audio();
  for (;;) SleepThread();
}

/* desembaracar C (kit 0.9.3): a carga e a do kit (kit/iop.h). O criterio do port continua: um modulo
   que o IOP ja conhece pelo nome conta como pronto (o kit diz "recusou" quando ele ja estava la), e a
   falha vai para o log com o id e o status de sempre. */
static bool carrega_irx(const char *name, const void *image, unsigned int size) {
  if (kit_iop_carregar(name, image, size, NULL, 0) == KIT_IRX_CARREGOU) return true;
  if (SifSearchModuleByName(name) > 0) return true;
  int id, status;
  kit_iop_ultimo(&id, &status);
  LOG("RNRR: %s: id %d, status %d\n", name, id, status);
  return false;
}
#define LOAD(n) carrega_irx(#n, n##_irx, size_##n##_irx)

static bool start_audio(void) {
  if (SifLoadModule("rom0:LIBSD", 0, NULL) < 0 && !LOAD(freesd)) return false;
  if (!LOAD(audsrv) || audsrv_init() != 0) return false;
  struct audsrv_fmt_t fmt = {.freq = SOM_HZ, .bits = 16, .channels = 2};
#ifndef RNRR_SOM_SPU2
  ream_inicia(&g_ream);
#endif
  if (audsrv_set_format(&fmt) != 0 || audsrv_set_volume(MAX_VOLUME) != 0) return false;
  audio_capacity = audsrv_available();  /* buffer vazio = sua capacidade */
  /* Dois quadros normais, como no Mario. O buffer do audsrv a 32 kHz estereo
     tem 13.640 bytes (10 x feed_size, audsrv.c), mas o set_format comeca com a
     leitura no meio: o primeiro audsrv_available da 6.820 (v4l: a 48 kHz, no som
     exato, sao 20.480 e 10.240; o passo manda ~3.200 bytes). Exigir
     RNRR_MAX_AMOSTRAS * 8 (16 KB) deixava o jogo sempre sem som. Os quadros raros
     com o dobro de som vao inteiros se couberem, ou ficam de fora. */
  return audio_capacity >= RNRR_AMOSTRAS * 4 * 2;
}

/* O reinicio do IOP leva menos de 1 s; 10 s sem resposta = travou (antes esperava para sempre). */
#define IOP_PRAZO_MS 10000u

static void start_drivers(bool from_disc, bool from_host) {
  /* Aberto pelo PS2LINK da bancada (host:, so em teste): sem reset do IOP, que
     derrubaria o host: de onde vem a ROM; so o SifInitRpc e os patches do sbv. Antes o
     reset esperava para sempre; agora, sem resposta no prazo, a tela de erro diz. */
  if (from_host) kit_iop_preparar();
  else if (!kit_iop_reiniciar(IOP_PRAZO_MS)) stop_with("O IOP nao respondeu ao reinicio.");
  /* De uma imagem de disco (modo ISO do OPL) o pendrive esta em uso pelo
     driver do proprio OPL. Carregar uma segunda pilha USB falha ou atrapalha
     a leitura da ISO, entao os ajustes vao para o Memory Card. */
  if (!from_disc) {
    /* bdmfs_fatfs registra mass: com a interface de arquivos padrao do IOMAN. */
    bool block = LOAD(bdm);
    bool fat = LOAD(bdmfs_fatfs);
    bool usb = LOAD(usbd);
    bool storage = LOAD(usbmass_bd);
    if (!(block && fat && usb && storage))
      LOG("RNRR: USB: tentando os dispositivos ja montados.\n");
  }
  /* Controle e Memory Card pelo kit (desembaracar C, kit 0.9.3): os modulos X da BIOS do console
     (XSIO2MAN/XPADMAN, XMCMAN/XMCSERV e mcInit(MC_TYPE_XMC)), exatamente como os jogos comerciais
     os carregam; o modo ISO do OPL e feito para esse arranjo. BIOS sem XSIO2MAN: o kit usa os
     rom0:SIO2MAN/PADMAN/MCMAN/MCSERV. As copias do SDK embutidas no ELF (reserva de antes) sairam. */
  kit_controle_modulos_x(1);
  if (kit_controle_iniciar(2) == 0) stop_with("Falha ao iniciar o controle.");
  card_drivers = kit_controle_usa_x() == 1 ? "BIOS" : "BIOS sem modulos X";
  ksnes_enable_memory_card(kit_cartao_iniciar() == 1);   /* depois do controle (regra do kit) */

  sound = start_audio();
#ifdef RNRR_SOM_SPU2
  if (sound) som_spu2_liga();   /* v4a: as vozes do SNES no SPU2 (sem ele, o passo so esvazia a fila) */
#endif
}

/* A palavra de entrada usa a ordem serial do SNES: bit 0 = B ... bit 11 = R
   (jogo.h faz o resto da conversao). */
static uint16_t read_pad(int port, unsigned *connected, uint16_t *raw) {
  kit_controle_estado e;
  static kit_stick_estado stick[2];   /* histerese do stick (kit 0.15.0), por porta */
  if (!kit_controle_ler(port, &e)) {   /* o kit le pela libpad (estavel ou procurando) */
    stick[port & 1] = (kit_stick_estado){0};   /* sem leitura: a histerese recomeca (revisao 04/12) */
    return 0;
  }
  *connected |= 1u << port;
  uint16_t held = (uint16_t)~e.botoes;
  if (raw) *raw = held;   /* menus e atalhos: so os botoes (o stick nao abre menu) */
  /* kit 0.15.0 (ideia do zelda3-ps2): o stick esquerdo tambem e direcional, 8 setores iguais com zona
     redonda (entra a 64 do centro, solta abaixo de 48) e opostos juntos se cancelam. Antes o RnRR nao
     usava o analogico (o kit ja punha o DualShock no modo analogico). */
  {
    const uint16_t st = kit_controle_stick_8dir(&e, &stick[port & 1], 64, 48);
#ifdef RNRR_COM_LOG
    static uint16_t st_antes[2];
    if (st != st_antes[port & 1]) {
      LOG("RNRR stick %d: lx %d ly %d analogico %d -> %04x\n", port + 1, e.lx, e.ly, e.analogico, st);
      st_antes[port & 1] = st;
    }
#endif
    held = kit_controle_cancela_opostos(held | st);
  }
  /* PS2 -> SNES: a tabela e do port, por cima do kit_controle_ler */
  static const uint16_t mapping[12] = {KIT_BOTAO_X, KIT_BOTAO_QUADRADO, KIT_BOTAO_SELECT, KIT_BOTAO_START,
       KIT_BOTAO_CIMA, KIT_BOTAO_BAIXO, KIT_BOTAO_ESQUERDA, KIT_BOTAO_DIREITA, KIT_BOTAO_CIRCULO,
       KIT_BOTAO_TRIANGULO, KIT_BOTAO_L1, KIT_BOTAO_R1};
  uint16_t result = 0;
  for (int i = 0; i < 12; ++i)
    if (held & mapping[i]) result |= (uint16_t)(1u << i);
  return result;
}
/* Os menus e atalhos usam os PAD_* da libpad sobre o raw do kit: mesmo layout (kit/controle.h). */
_Static_assert(PAD_SELECT == KIT_BOTAO_SELECT && PAD_START == KIT_BOTAO_START && PAD_UP == KIT_BOTAO_CIMA &&
               PAD_RIGHT == KIT_BOTAO_DIREITA && PAD_DOWN == KIT_BOTAO_BAIXO && PAD_LEFT == KIT_BOTAO_ESQUERDA &&
               PAD_L2 == KIT_BOTAO_L2 && PAD_R2 == KIT_BOTAO_R2 && PAD_L1 == KIT_BOTAO_L1 &&
               PAD_TRIANGLE == KIT_BOTAO_TRIANGULO && PAD_CIRCLE == KIT_BOTAO_CIRCULO &&
               PAD_CROSS == KIT_BOTAO_X && PAD_SQUARE == KIT_BOTAO_QUADRADO, "layout dos botoes");

/* Telas de ajustes (quadro de 320 x 224, formato.c). */
static uint32_t quadro[FORMATO_W * FORMATO_H] __attribute__((aligned(64)));
static GSTEXTURE quadro_tex;
extern unsigned char msx[];  /* fonte 8x8 da libdebug do PS2SDK */

/* Modos de video. VIDEO_AJUSTES e o da tela de ajustes: 480i com 640
   colunas, o modo da tela de texto do PS2SDK, que toda TV mostra. O jogo usa
   1280 colunas (5 por ponto do SNES em 4:3): com 512 em 240p/480i e 640 em
   480p os pontos do SNES tinham larguras desiguais. O 480p de 1280 x 480 usa
   buffer de 16 bits (dois de 32 bits nao cabem nos 4 MB de VRAM); as cores do
   SNES tem 5 bits por canal, entao nada se perde. compat: as larguras antigas
   (512, ou 640 no 480p) para uma TV que nao mostra 1280. */
enum { VIDEO_AJUSTES = 100 };

static void video_abre(int modo, bool compat) {
  static bool dma_ready;
  if (!dma_ready) {
    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC,
                D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    dma_ready = true;
  }
  if (gs) {
#ifdef RNRR_QUADRO
    gs_ps2_devolve();   /* v4l: o envio do desenho ao GS termina antes */
#endif
    gsKit_vram_clear(gs);
    gsKit_deinit_global(gs);
  }
  gs = gsKit_init_global();
  if (!gs) stop_with("Sem memoria para iniciar o video.");
  gs->PSM = GS_PSM_CT32;
  if (modo == KSNES_VIDEO_480P) {
    gs->Mode = GS_MODE_DTV_480P;
    gs->Interlace = GS_NONINTERLACED;
    gs->Field = GS_FRAME;
    gs->Width = compat ? 640 : 1280;
    gs->Height = 480;
    if (!compat) gs->PSM = GS_PSM_CT16;
  } else {
    gs->Mode = GS_MODE_NTSC;
    /* 480i em modo FIELD com 224 linhas: cada linha aparece nos dois campos. */
    bool entrelacado = modo == KSNES_VIDEO_480I || modo == VIDEO_AJUSTES;
    gs->Interlace = entrelacado ? GS_INTERLACED : GS_NONINTERLACED;
    gs->Field = entrelacado ? GS_FIELD : GS_FRAME;
    gs->Width = modo == VIDEO_AJUSTES ? 640 : compat ? 512 : 1280;
    gs->Height = RNRR_ALTURA;
  }
  gs->ZBuffering = GS_SETTING_OFF;
  gs->DoubleBuffering = GS_SETTING_ON;
  gs->PrimAlphaEnable = GS_SETTING_OFF;
  gsKit_init_screen(gs);
  gsKit_mode_switch(gs, GS_ONESHOT);

  texture.Width = RNRR_LARGURA;
  texture.Height = RNRR_ALTURA;
  texture.PSM = GS_PSM_CT32;
  texture.Filter = GS_FILTER_NEAREST;
  texture.TBW = RNRR_LARGURA / 64;
  texture.Mem = (u32 *)pixels;
  texture.Vram = gsKit_vram_alloc(gs, gsKit_texture_size(RNRR_LARGURA, RNRR_ALTURA, texture.PSM),
                                   GSKIT_ALLOC_USERBUFFER);
  quadro_tex.Width = FORMATO_W;
  quadro_tex.Height = FORMATO_H;
  quadro_tex.PSM = GS_PSM_CT32;
  quadro_tex.Filter = GS_FILTER_NEAREST;
  quadro_tex.TBW = FORMATO_W / 64;
  quadro_tex.Mem = (u32 *)quadro;
  quadro_tex.Vram = gsKit_vram_alloc(gs, gsKit_texture_size(FORMATO_W, FORMATO_H, GS_PSM_CT32),
                                     GSKIT_ALLOC_USERBUFFER);
  if (texture.Vram == GSKIT_ALLOC_ERROR || quadro_tex.Vram == GSKIT_ALLOC_ERROR)
    stop_with("Sem memoria de video para a textura.");
  video.modo = modo;
  video.p480 = modo == KSNES_VIDEO_480P;
  video.compat = compat;
#ifdef RNRR_QUADRO
  /* a VRAM foi zerada: o GS refaz os caches; sem VRAM ou alvo desalinhado, software */
  gs_ps2_prepara(gs, texture.Vram);   /* sempre: o atalho L1 pode ligar depois */
  gs_desenho = gs_quer && gs_ps2_pronto() && rnrr_jogo_gs(gs_ps2_alvo());
  if (!gs_desenho) rnrr_jogo_gs(NULL);
#endif
}

/* Menus (carregando, AJUSTES, "A IMAGEM APARECEU?"): o lado IOP do audsrv
   continua lendo o buffer circular mesmo quando nada novo chega, entao o que
   sobrou la toca de novo a cada ~0,1 s (um bip isolado ficava repetindo).
   Cada quadro de menu manda, portanto, som (o bip ou silencio), mantendo a
   fila no mesmo nivel do jogo (cerca de 3 quadros). */
static void som_menu(void) {
  if (!sound) return;
  int target = 3 * 535 * 4 * SOM_HZ / 32000;   /* v4l: ~3 quadros na taxa de saida */
  if (target > audio_capacity / 2) target = audio_capacity / 2;
  int frames = (target - (audio_capacity - audsrv_available())) / 4;   /* amostras de saida */
  while (frames > 0) {
#ifndef RNRR_SOM_SPU2
    int n = frames * 2 / 3 + 1;   /* entrada de 32 kHz que da ~frames de saida */
    if (n > RNRR_MAX_AMOSTRAS) n = RNRR_MAX_AMOSTRAS;
    ksnes_som_menu(stereo, n);
    const int m = (int)ream_converte(&g_ream, stereo, (unsigned)n, stereo48);
    audsrv_play_audio((const char *)stereo48, m * 4);
    frames -= m;
#else
    int n = frames < RNRR_MAX_AMOSTRAS ? frames : RNRR_MAX_AMOSTRAS;
    ksnes_som_menu(stereo, n);
    audsrv_play_audio((const char *)stereo, n * 4);
    frames -= n;
#endif
  }
}

/* Um quadro de uma tela de ajustes (ja desenhado em quadro). */
static void mostra_quadro(int bright) {
  som_menu();
  ksnes_mostra_quadro(gs, &quadro_tex, quadro, video.p480, bright, 0);
}

/* Mensagens pequenas na tela: de onde os ajustes foram lidos e a
   confirmacao de que foram gravados. Maiusculas de 3x5. */
static void draw_text(unsigned x, unsigned y, const char *msg, uint32_t bg) {
  static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-:.";
  static const unsigned char glyph[][5] = {
    {2,5,7,5,5},{6,5,6,5,6},{3,4,4,4,3},{6,5,5,5,6},{7,4,6,4,7},{7,4,6,4,4},{3,4,5,5,3},
    {5,5,7,5,5},{7,2,2,2,7},{1,1,1,5,2},{5,5,6,5,5},{4,4,4,4,7},{5,7,7,5,5},{6,5,5,5,5},
    {7,5,5,5,7},{6,5,6,4,4},{2,5,5,6,3},{6,5,6,5,5},{3,4,2,1,6},{7,2,2,2,2},{5,5,5,5,7},
    {5,5,5,5,2},{5,5,7,7,5},{5,5,2,5,5},{5,5,2,2,2},{7,1,2,4,7},
    {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,3,1,7},{5,5,7,1,1},
    {7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},{7,5,7,5,7},{7,5,7,1,7},
    {0,0,7,0,0},{0,2,0,2,0},{0,0,0,0,2}
  };
  unsigned width = ((unsigned)strlen(msg) * 4 + 2 + 3) & ~3u;   /* multiplo de 4 (sobe pelo GS) */
  if (x + width > RNRR_LARGURA) width = RNRR_LARGURA - x;
  for (unsigned row = 0; row < 7; ++row)
    for (unsigned col = 0; col < width; ++col)
      pixels[(y + row) * RNRR_LARGURA + x + col] = bg;
  for (unsigned i = 0; msg[i] && x + 1 + i*4 + 3 <= RNRR_LARGURA; ++i) {
    const char *at = msg[i] == ' ' ? NULL : strchr(letters, msg[i]);
    if (!at) continue;  /* caracteres desconhecidos ficam em branco */
    const unsigned char *g = glyph[at - letters];
    for (unsigned row = 0; row < 5; ++row)
      for (unsigned col = 0; col < 3; ++col)
        if (g[row] & (4 >> col)) pixels[(y + 1 + row) * RNRR_LARGURA + x + 1 + i*4 + col] = 0x00ffffff;
  }
#ifdef RNRR_QUADRO
  if (gs_desenho) gs_ps2_sobe_ret(pixels, RNRR_LARGURA, x, y, width, 7);   /* por cima do quadro do GS */
#endif
}

/* "AJUSTES CARREGADOS: ..." e "AJUSTES SALVOS: ...", por 4 segundos. Dentro da area segura da TV (estudos de
   SNES, 04/12/2026): antes em (8, altura - 16), perto demais da borda que uma TV de tubo corta. */
enum { AVISO_X = 16, AVISO_Y = RNRR_ALTURA - 24 };
static void draw_notice(void) {
  static unsigned shown_serial = ~0u, frames;
  unsigned serial;
  const char *text = ksnes_notice(&serial);
  if (serial != shown_serial) shown_serial = serial, frames = 240;
  if (aviso_16_9_quadros) {   /* o aviso do 16:9 por cima do outro */
    --aviso_16_9_quadros;
    draw_text(AVISO_X, AVISO_Y, "16:9 SO NO 480P", 0x00104010);
    return;
  }
  if (!frames || !text[0]) return;
  --frames;
  draw_text(AVISO_X, AVISO_Y, text, 0x00104010);
}

/* v3i: troca de tela sem parar o EE. O gsKit_sync_flip esperava o vsync com o EE
   parado (8-10 ms por imagem no medidor), mesmo com o jogo atrasado. Agora o present
   so pede a troca; a interrupcao do vsync mostra o buffer desenhado, e o proximo present
   espera esse pedido (raro: entre duas imagens o EE leva mais de um vsync) antes de
   passar a desenhar no outro buffer. */
static volatile int flip_pedido;
static bool flip_trocar;
static int flip_id = -1;
static int flip_vsync(int causa) {
  (void)causa;
  if (flip_pedido) {
    gsKit_display_buffer(gs);
    flip_pedido = 0;
  }
  ExitHandler();
  return 0;
}
/* Desliga (tela de erro, ou vsync que nao chegou): tira o tratador antes de mexer nos
   pedidos, sem esperar a interrupcao. */
static void flip_assincrono(bool ligado) {
  if (ligado && flip_id < 0) flip_id = gsKit_add_vsync_handler(flip_vsync);
  if (!ligado && flip_id >= 0) {
    gsKit_remove_vsync_handler(flip_id);
    flip_id = -1;
    flip_pedido = 0;
    flip_trocar = false;
  }
}

/* Espera a troca pedida antes (no maximo ~3 campos); false se o vsync nao veio. */
static bool flip_espera(void) {
  const uint32_t ini = kit_relogio();
  while (flip_pedido)
    if (kit_relogio() - ini > 50u * KIT_CICLOS_POR_MS) return false;   /* ~3 campos */
  return true;
}

static void present(void) {
  KIT_MARCA(SEC_APRESENTA);
#ifdef RNRR_QUADRO
  gs_ps2_devolve();   /* v4l: o envio do quadro ao GS termina e o gsKit volta (antes de qualquer gsKit) */
#endif
  if (flip_id >= 0 && flip_trocar) {   /* a imagem anterior ja foi para a TV? */
    const uint32_t w = kit_relogio();
    KIT_MARCA(SEC_ESPERA);
    if (flip_espera()) {
      gsKit_switch_context(gs);
      flip_trocar = false;
    } else {
      LOG("RNRR: o vsync nao chegou; troca de tela volta a esperar a TV\n");
      flip_assincrono(false);
      gsKit_switch_context(gs);
    }
    perf.vsync_ticks += kit_relogio() - w;
    KIT_MARCA(SEC_APRESENTA);
  }
  const uint32_t t0 = kit_relogio();
  draw_notice();
  if (perf.on && perf.text[0]) draw_text(AVISO_X, AVISO_Y - 10, perf.text, 0x00402000);   /* acima do aviso (7 linhas + 3) */
#ifdef RNRR_QUADRO
  gs_ps2_devolve();   /* v4l: os avisos (gs_ps2_sobe_ret) tambem saem sem esperar; antes da checagem abaixo */
  if (gs_desenho && !gs_ps2_pronto()) {   /* o GIF nao respondeu: volta ao desenhador do EE */
    gs_desenho = false;
    rnrr_jogo_gs(NULL);
  }
#endif
  if (!gs_desenho) SyncDCache(pixels, pixels + RNRR_LARGURA * RNRR_ALTURA);
  gs->PrimAlphaEnable = GS_SETTING_OFF;
  gsKit_clear(gs, GS_SETREG_RGBAQ(0, 0, 0, 0, 0));
  if (!gs_desenho)   /* com o GS, o quadro ja esta na textura */
    gsKit_texture_send_inline(gs, texture.Mem, texture.Width, texture.Height,
                              texture.Vram, texture.PSM, texture.TBW, GS_CLUT_NONE);
  /* 480p: 224 linhas do SNES -> 448 da TV, centradas nas 480 visiveis. */
  float top = video.p480 ? 16.0f : 0.0f;
  float height = video.p480 ? 2.0f * RNRR_ALTURA : (float)gs->Height;
  /* 16:9: a imagem 4:3 so nos 3/4 do meio da largura (faixas pretas dos
     lados); a TV em modo largo estica de volta e a proporcao fica certa. */
  float x0 = video.wide ? gs->Width / 8.0f : 0.0f;
  float x1 = video.wide ? gs->Width * 7.0f / 8.0f : (float)gs->Width;
  ksnes_sprite_suave(gs, &texture, x0, top, x1, top + height, RNRR_LARGURA, RNRR_ALTURA, 0);   /* v4m: sempre nitido */
  gsKit_queue_exec(gs);
  gsKit_finish();
  const uint32_t t1 = kit_relogio();
  if (flip_id >= 0) {
    flip_trocar = true;
    flip_pedido = 1;
  } else {
    KIT_MARCA(SEC_ESPERA);
    gsKit_sync_flip(gs);
    perf.vsync_ticks += kit_relogio() - t1;
  }
  ++perf.presents;
  perf.present_ticks += t1 - t0;
  KIT_MARCA(SEC_CAMADA);
}

/* v4m: L2+R2 + SELECT: lista de trapacas (o laco do jogo pausa e a abre). Sairam o L2+R2 +
   Quadrado (scanlines) e o L2+R2 + Circulo (suavizacao).
   L2+R2 + Triangulo: medidor de desempenho. L2+R2 + Xis: 4:3 / 16:9 (tela). L2+R2 + L1: desenho pelo GS / pelo EE.
   Enquanto L2+R2 estao apertados o controle nao manda nada ao jogo. */
static bool abre_trapacas;   /* v4m: L2+R2+SELECT apertado no jogo */
static uint16_t video_hotkeys(uint16_t game, uint16_t raw, uint16_t *previous) {
  uint16_t pressed = raw & ~*previous;
  *previous = raw;
  if ((raw & (PAD_L2 | PAD_R2)) != (PAD_L2 | PAD_R2)) return game;
  if (pressed & PAD_SELECT) abre_trapacas = true;   /* o laco do jogo pausa e abre a lista */
#ifdef RNRR_COM_LOG   /* ferramentas de teste: so no RNRR_LOG.ELF (ps2/log.h) */
  if (pressed & PAD_TRIANGLE) perf.on = !perf.on, perf.text[0] = 0;
#endif
#if defined(RNRR_QUADRO) && defined(RNRR_COM_LOG)
  if (pressed & PAD_L1) {   /* GS <-> desenhador de software */
    gs_quer = !gs_quer;
    if (gs_quer) gs_ps2_tudo_sujo();
    gs_desenho = gs_quer && gs_ps2_pronto() && rnrr_jogo_gs(gs_ps2_alvo());
    if (!gs_desenho) rnrr_jogo_gs(NULL);
  }
#endif
  if ((pressed & PAD_CROSS) && !tela_16_9_vale(video.modo)) {
    aviso_16_9_quadros = 240;
    LOG("RNRR: L2+R2+X fora do 480p: 16:9 so no 480p\n");
  } else if (pressed & PAD_CROSS) {
    video.wide = !video.wide;
    opcoes.tela = video.wide;
    ksnes_options_changed(&opcoes);
    opcoes_trocadas = true;
  }
  return 0;
}

/* Um passo do jogo em ticks do EE: o quadro do SNES NTSC (~60,0988 por segundo). Definido aqui, antes
   do primeiro uso (o step_game); o ritmo pelo som usa o mesmo. O numero e o de sempre (4.907.130 =
   60,09867 por segundo; a conta exata com 60,0988 daria 4.907.120): fica o valor medido e calibrado
   do ritmo, e a conferencia abaixo garante que ele e o quadro do SNES no relogio do kit (erro < 0,001%). */
#define RITMO_PASSO_TICKS 4907130u
_Static_assert((RITMO_PASSO_TICKS * 600988ull > KIT_CICLOS_POR_MS * 10000000ull
                    ? RITMO_PASSO_TICKS * 600988ull - KIT_CICLOS_POR_MS * 10000000ull
                    : KIT_CICLOS_POR_MS * 10000000ull - RITMO_PASSO_TICKS * 600988ull)
                   < KIT_CICLOS_POR_MS * 100ull, "RITMO_PASSO_TICKS longe do quadro do SNES no relogio do kit");

/* O Count do EE roda a 294,912 MHz (KIT_CICLOS_POR_MS por ms): os medidores mostram decimos e centesimos de ms. */
#define TICKS_DECIMO_MS (KIT_CICLOS_POR_MS / 10u)
#define TICKS_CENTESIMO_MS (KIT_CICLOS_POR_MS / 100u)
static void perf_step(bool draw, uint32_t ticks) {
#ifndef RNRR_COM_LOG
  (void)draw; (void)ticks;   /* sem log: o medidor nao existe, nada a contar */
  return;
#endif
  ++perf.steps;
  if (draw) ++perf.drawn, perf.draw_ticks += ticks;
  else perf.logic_ticks += ticks;
  if (perf.steps < 60) return;
  unsigned skipped = perf.steps - perf.drawn;
  unsigned d = perf.drawn ? perf.draw_ticks / perf.drawn / TICKS_DECIMO_MS : 0;
  unsigned a = perf.presents ? perf.present_ticks / perf.presents / TICKS_DECIMO_MS : 0;
  if (skipped) {
    unsigned l = perf.logic_ticks / skipped / TICKS_DECIMO_MS;
    snprintf(perf.text, sizeof(perf.text), "TELA %u - DESENHO %u.%u - LOGICA %u.%u - APRES %u.%u MS",
             perf.drawn, d / 10, d % 10, l / 10, l % 10, a / 10, a % 10);
  } else {
    snprintf(perf.text, sizeof(perf.text), "TELA %u - DESENHO %u.%u - APRES %u.%u MS",
             perf.drawn, d / 10, d % 10, a / 10, a % 10);
  }
#ifdef RNRR_PERF_LOG
  {
    /* SOM: envio ao audsrv por passo (fora do LOGICA/DESENHO). REAL: passos por segundo pelo
     * relogio entre duas linhas (tudo junto: jogo, som, controles, apresentacao, TV). */
    const uint32_t agora = kit_relogio(), dt = agora - perf.inicio;
    unsigned v = perf.presents ? perf.vsync_ticks / perf.presents / TICKS_DECIMO_MS : 0;
    unsigned s = perf.som_ticks / 60u / TICKS_CENTESIMO_MS;   /* centesimos de ms */
    unsigned r = perf.inicio && dt ? (unsigned)(60ull * KIT_CICLOS_POR_MS * 1000ull * 10ull / dt) : 0;
    LOG("RNRR perf: %s - TV %u.%u MS - SOM %u.%02u MS - REAL %u.%u PASSOS/S - FILA %d-%d ESPERA %u MS PULOS %d"
#ifdef RNRR_CONTADORES_PORT
           " - FALHAS I %u D %u POR PASSO"
#endif
           "\n",
           perf.text, v / 10, v % 10, s / 100, s % 100, r / 10, r % 10, perf.fila_min, perf.fila_max,
           (unsigned)(perf.espera_ticks / KIT_CICLOS_POR_MS), perf.pulos   /* so na bancada */
#ifdef RNRR_CONTADORES_PORT
           , (unsigned)(perf.falhas_i / 60u), (unsigned)(perf.falhas_d / 60u)
#endif
           );
#ifdef RNRR_CONTADORES_PORT
    perf.falhas_i = perf.falhas_d = 0;
#endif
#ifdef RNRR_PILHA_SPR
    LOG("RNRR spr: pilha usada %u de %u bytes\n", spr_usado(), SPR_TAM);
#endif
#ifdef RNRR_SOM_SPU2
    { static unsigned antes;
      LOG("RNRR faltas de som: %u blocos neste segundo (%u desde a partida)\n", som_spu2_faltas - antes, som_spu2_faltas);
      antes = som_spu2_faltas; }
#endif
#ifdef RNRR_MEDE_PARTES
    {
      /* v4b (nucleo/medida.h): centesimos de ms. Som e rotinas: por passo (60 passos por
       * linha); desenho: por passo desenhado. */
#define MED_CPP(i) ((unsigned)(g_medida[i] / 60u / TICKS_CENTESIMO_MS))
#define MED_CPD(i) (perf.drawn ? (unsigned)(g_medida[i] / perf.drawn / TICKS_CENTESIMO_MS) : 0u)
#define MED_MS(c) (c) / 100u, (c) % 100u
      LOG("RNRR medida: SOM %u.%02u (nas rotinas %u.%02u) - FC4F %u.%02u x%u - FC94 %u.%02u x%u"
             " - F9F6 %u.%02u x%u - FA38 %u.%02u x%u MS/PASSO\n",
             MED_MS(MED_CPP(MED_SOM)), MED_MS(MED_CPP(MED_SOM_NAS_ROTINAS)),
             MED_MS(MED_CPP(MED_FC4F)), (unsigned)g_medida_vezes[MED_FC4F],
             MED_MS(MED_CPP(MED_FC94)), (unsigned)g_medida_vezes[MED_FC94],
             MED_MS(MED_CPP(MED_F9F6)), (unsigned)g_medida_vezes[MED_F9F6],
             MED_MS(MED_CPP(MED_FA38)), (unsigned)g_medida_vezes[MED_FA38]);
      LOG("RNRR medida som: SPC700 %u.%02u - DSP %u.%02u (VOZES SPU2/MUDAS %u.%02u, INTEIRAS %u.%02u, ECO %u.%02u) - ENTREGA %u.%02u MS/PASSO\n",
             MED_MS(MED_CPP(MED_SPC)), MED_MS(MED_CPP(MED_DSP)), MED_MS(MED_CPP(MED_DSP_CURTA)), MED_MS(MED_CPP(MED_DSP_INTEIRA)),
             MED_MS(MED_CPP(MED_DSP_ECO)), MED_MS(MED_CPP(MED_DRENO)));
      LOG("RNRR medida dsp: CHAMADAS %u - LOTES %u (%u.%02u, ESTADO GLOBAL %u.%02u) MS/PASSO\n",
             (unsigned)(g_medida_vezes[MED_DSP] / 60u), (unsigned)(g_medida_vezes[MED_DSP_LOTE] / 60u),
             MED_MS(MED_CPP(MED_DSP_LOTE)), MED_MS(MED_CPP(MED_DSP_CTX)));
      LOG("RNRR medida desenho: LINHAS %u.%02u (OBJ DA LINHA %u.%02u, COPIA OBJ %u.%02u)"
             " - TILES %u.%02u - FIM %u.%02u - ESPERA DO GIF %u.%02u MS/IMAGEM\n",
             MED_MS(MED_CPD(MED_LINHA)), MED_MS(MED_CPD(MED_OBJ_LINHA)), MED_MS(MED_CPD(MED_OBJ_COPIA)),
             MED_MS(MED_CPD(MED_PENDENTES)), MED_MS(MED_CPD(MED_FIM_QUADRO)), MED_MS(MED_CPD(MED_GIF_ESPERA)));
#undef MED_CPP
#undef MED_CPD
#undef MED_MS
      memset(g_medida, 0, sizeof(g_medida));
      memset(g_medida_vezes, 0, sizeof(g_medida_vezes));
    }
#endif
    perf.inicio = agora;
    perf.som_ticks = 0;
    perf.espera_ticks = 0; perf.fila_min = 1 << 30; perf.fila_max = -1; perf.pulos = 0;
  }
#endif
  perf.steps = perf.drawn = perf.presents = 0;
  perf.draw_ticks = perf.logic_ticks = perf.present_ticks = perf.vsync_ticks = 0;
}

static void ritmo_entregue(int amostras);   /* v3y: ritmo pelo som (mais abaixo) */
#ifdef RNRR_SOM_SPU2
static void ritmo_acerta(unsigned fila);    /* v4e (so com o SPU2: o nivel vem no RPC dos eventos) */
#endif

/* v3y: entrega o som do passo ao audsrv sem jogar nada fora: em pedacos de ate 4 KB, esperando
   lugar no anel (o ritmo do laco o mantem perto do alvo, entao quase nunca espera). A espera tem
   prazo (100 ms): se o audsrv parar de consumir, o resto deste passo fica de fora em vez de travar
   o jogo. Devolve as amostras aceitas. Antes, sem lugar, o passo inteiro sumia. */
static int envia_som(const int16_t *s, int amostras) {
  const int bytes = amostras * 4;
  const uint32_t t0 = kit_relogio();
  int feitos = 0;
  while (feitos < bytes) {
    if (kit_relogio() - t0 > 100u * KIT_CICLOS_POR_MS) break;   /* 100 ms sem conseguir: o audsrv parou */
    const int disp = audsrv_available();
    int n = bytes - feitos;
    if (disp < 0) break;
    if (n > 4096) n = 4096;
    if (disp < n) {
      DelayThread(2000);   /* 2 ms: consultar mais vezes tira o tempo do audsrv no IOP */
      continue;
    }
    const int r = audsrv_play_audio((const char *)s + feitos, n);
    if (r < 4) break;      /* erro, ou menos que uma amostra estereo: nao insiste */
    feitos += r & ~3;
  }
  return feitos / 4;
}
#ifdef RNRR_PILHA_SPR
/* v3z: o passo do jogo (rnrr_jogo_quadro) roda com a pilha na scratchpad do EE (16 KB em
   0x70000000, memoria rapida fora do cache: a pilha do nucleo nao disputa mais o cache de dados
   com os dados globais, e nenhuma mudanca no tamanho do codigo ou dos dados mexe nisso). Medido
   no console: logica da corrida ~1 ms menor e ~20% menos faltas de cache de dados; o nucleo usa
   ~2,2 KB da pilha (o log da bancada mostra o maximo). Ninguem mais usa a scratchpad (nem o
   gsKit neste port); o passo nao faz DMA de dados da pilha (o g_pac do GS e global). A troca e
   feita numa funcao em assembly (rnrr_na_spr, abaixo), que para o C e uma chamada comum.
   Cuidado ao mexer no que roda dentro do passo: nada de DMA, SIF ou RPC com buffers na pilha
   (a DMA nao enxerga a scratchpad como RAM) e nada que espere outra thread que use a
   scratchpad. A pilha tem 16 KB fixos: o fim de baixo tem uma marca conferida depois de cada
   passo (spr_confere) que para o jogo com aviso se a pilha chegar perto do fim. O linkfile do
   port recusa qualquer variavel na secao .spad (a scratchpad e toda da pilha). */
struct passo_args {
  uint16_t p1, p2; uint32_t *pixels; int16_t *stereo; int *amostras; const char **erro; int ok;
};
__attribute__((noinline, used)) static void passo_na_spr(void *p) {
  struct passo_args *a = p;
  a->ok = rnrr_jogo_quadro(a->p1, a->p2, a->pixels, RNRR_LARGURA, a->stereo, RNRR_MAX_AMOSTRAS,
                           a->amostras, a->erro);
}
/* rnrr_na_spr(arg, topo, f): chama f(arg) com $sp = topo. Guarda $ra e $s0 (64 bits) na pilha
   normal, guarda o $sp antigo em $s0 (a funcao chamada o preserva) e volta com ele. ABI n32 do
   ee-gcc: argumentos em $a0-$a2, $t9 com o endereco chamado, pilha alinhada em 16. */
void rnrr_na_spr(void *arg, uint32_t topo, void (*f)(void *));
__asm__(".pushsection .text\n\t.align 3\n\t.globl rnrr_na_spr\n\t.type rnrr_na_spr, @function\n\t"
        ".set push\n\t.set noreorder\n"
        "rnrr_na_spr:\n\t"
        "addiu $sp, $sp, -32\n\t"
        "sd $ra, 0($sp)\n\t"
        "sd $s0, 8($sp)\n\t"
        "move $s0, $sp\n\t"
        "move $sp, $a1\n\t"
        "move $t9, $a2\n\t"
        "jalr $t9\n\t"
        "nop\n\t"
        "move $sp, $s0\n\t"
        "ld $s0, 8($sp)\n\t"
        "ld $ra, 0($sp)\n\t"
        "jr $ra\n\t"
        "addiu $sp, $sp, 32\n\t"
        ".set pop\n\t.size rnrr_na_spr, .-rnrr_na_spr\n\t.popsection");
static void chama_na_spr(struct passo_args *a) { rnrr_na_spr(a, SPR_BASE + SPR_TAM - 64u, passo_na_spr); }
#define SPR_MARCA 0xA55AA55Au
#define SPR_GUARDA 256u   /* bytes do fim de baixo que a pilha nunca deve tocar */
static void spr_marca(void) {
  volatile uint32_t *p = (volatile uint32_t *)SPR_BASE;
  const unsigned n = (SPR_TAM - 64u) / 4u;
  for (unsigned i = 0; i < n; i++) p[i] = SPR_MARCA;
}
static void spr_confere(void) {
  volatile const uint32_t *p = (volatile const uint32_t *)SPR_BASE;
  for (unsigned i = 0; i < SPR_GUARDA / 4u; i++)
    if (p[i] != SPR_MARCA) stop_with("A pilha do jogo passou do limite da scratchpad.");
}
#ifdef RNRR_PERF_LOG
/* quanto da scratchpad a pilha ja usou, medido do topo usado (o resto ainda tem a marca) */
static unsigned spr_usado(void) {
  volatile const uint32_t *p = (volatile const uint32_t *)SPR_BASE;
  const unsigned n = (SPR_TAM - 64u) / 4u;
  unsigned i = 0;
  while (i < n && p[i] == SPR_MARCA) i++;
  return (n - i) * 4u;
}
#endif
#endif
/* v4n: telas lentas de desenhar (o menu de jogadores e o de dificuldade: o logo usa a mistura de
   cor, que o GS ainda nao faz, e a tela inteira vai pelo desenhador do EE: 40 ms por imagem,
   medido no console em 240p). Com a reserva de som de 2 passos (33 ms) o som acabava durante cada
   imagem dessas: engasgava e a musica ficava lenta (53-57 passos/s). Um passo desenhado com mais
   de 1,5 passo de tempo (25 ms) liga a reserva maior (4 passos, 67 ms) por 3 s; na corrida (10-12
   ms por imagem) a reserva continua de 2 passos. */
static int ritmo_lento;   /* passos que faltam com a reserva maior */
static void step_game(bool draw) {
  KIT_MON_QUADRO();   /* fecha o passo anterior (com a apresentacao e as esperas dele) */
  KIT_MARCA(SEC_CAMADA);
  static uint16_t previous[2];
  unsigned connected = 0;
  uint16_t raw1 = 0, raw2 = 0;
  uint16_t p1 = read_pad(0, &connected, &raw1), p2 = read_pad(1, &connected, &raw2);
  p1 = video_hotkeys(p1, raw1, &previous[0]);
  p2 = video_hotkeys(p2, raw2, &previous[1]);
  int amostras = 0;
  const char *erro = NULL;
#ifdef RNRR_CONTADORES_PORT
  uint32_t ci0, cd0, ci1, cd1;
  contadores_le(&ci0, &cd0);
#endif
  uint32_t start = kit_relogio();
#ifdef RNRR_PILHA_SPR
  struct passo_args pa = {p1, p2, draw ? pixels : NULL, stereo, &amostras, &erro, 0};
  chama_na_spr(&pa);
  bool ok = pa.ok != 0;
#else
  bool ok = rnrr_jogo_quadro(p1, p2, draw ? pixels : NULL, RNRR_LARGURA, stereo, RNRR_MAX_AMOSTRAS,
                             &amostras, &erro);
#endif
  const uint32_t gasto = kit_relogio() - start;
  KIT_MARCA(SEC_CAMADA);
#ifdef RNRR_CONTADORES_PORT
  contadores_le(&ci1, &cd1);
  perf.falhas_i += (ci1 - ci0) & 0x7FFFFFFFu; perf.falhas_d += (cd1 - cd0) & 0x7FFFFFFFu;
  contadores_zera();
#endif
#ifdef RNRR_PILHA_SPR
  spr_confere();   /* a marca do fim da scratchpad, depois de cada passo (fora das medidas) */
#endif
  perf_step(draw, gasto);
  if (draw && gasto > RITMO_PASSO_TICKS * 3u / 2u) ritmo_lento = 180;   /* 1,5 passo; 3 s */
  else if (ritmo_lento > 0) --ritmo_lento;
  if (!ok) {
    char msg[128];
    snprintf(msg, sizeof(msg), "O jogo parou: %s", erro ? erro : "erro desconhecido");
    stop_with(msg);
  }
  /* v3y: o som do passo vai ao audsrv (envia_som) e o que foi aceito marca o ritmo do laco
     (ritmo_entregue / ritmo_passos_a_pular). */
  int aceitas = 0;
  if (sound && amostras > 0) {
    KIT_MARCA(SEC_AUDSRV);
#ifdef RNRR_PERF_LOG
    const uint32_t s0 = kit_relogio();
#endif
#ifndef RNRR_SOM_SPU2
    aceitas = envia_som(stereo48, (int)ream_converte(&g_ream, stereo, (unsigned)amostras, stereo48));   /* v4l: 48 kHz */
#else
    aceitas = envia_som(stereo, amostras);
#endif
#ifdef RNRR_PERF_LOG
    perf.som_ticks += kit_relogio() - s0;
#endif
    KIT_MARCA(SEC_CAMADA);
  }
  ritmo_entregue(aceitas);
#ifdef RNRR_SOM_SPU2
  som_spu2_passo(sound && amostras > aceitas ? (unsigned)(amostras - aceitas) : 0u);   /* v4a */
  if (som_spu2_fila_nova) { if (sound) ritmo_acerta(som_spu2_fila); som_spu2_fila_nova = 0; }   /* v4e */
#endif
}

/* v3y: ritmo do jogo pelo som. O "nivel" e quanto som ja foi entregue e ainda nao tocou, em
   ticks do EE: cada amostra entregue soma 1/32000 s (v4l: 1/48000 s no som exato) e o relogio do EE desconta o que passou.
   Com mais que o alvo o jogo esta adiantado e espera (fica na velocidade do SNES, pelo
   relogio do audio); com menos, esta atrasado e pula desenhos para alcancar. A estimativa e
   do EE: consultar o IOP a cada espera tirava o tempo do proprio audsrv e o som parava, e o
   audsrv_queued() logo depois de faltar som le o anel quase cheio (o leitor passou o escritor).
   Os relogios do EE e do SPU2 diferem em poucos bytes por hora. Sem som, cada passo soma
   1/60,0988 s.
   Antes o laco arredondava cada volta para quadros inteiros da TV e perdia a fracao: na
   corrida chegava a 71 passos por segundo, e o som que nao cabia era jogado fora. */
/* o audsrv deste port consome 1.364 bytes por bloco de 512 pontos a 48 kHz: 31.968,75 amostras
   estereo por segundo (ps2/audsrv/src/upsamplers.c), nao 32.000; com 32.000 a estimativa ficava
   125 bytes por segundo abaixo e o anel enchia em um ou dois minutos */
#ifdef RNRR_SOM_SPU2
#define RITMO_TICKS_AMOSTRA (KIT_CICLOS_POR_MS * 1000u * 4u / 127875u)   /* / 31.968,75 = 9.225 exatos */
#else
/* v4l: o som exato vai a 48 kHz, que o audsrv toca sem converter (512 pontos por bloco = 48.000
   amostras por segundo exatas): as amostras entregues e o ritmo contam na taxa de saida */
#define RITMO_TICKS_AMOSTRA (KIT_CICLOS_POR_MS * 1000u / 48000u)   /* = 6.144 exatos */
#endif
/* v4e: 2 passos (~33 ms); com o anel do audsrv comecando vazio e o leitor parando quando falta
   som, o nivel estimado e o nivel real (antes havia ~53 ms escondidos e o anel ficava cheio) */
#define RITMO_ALVO_TICKS (2u * RITMO_PASSO_TICKS)
#define RITMO_MAX_TICKS (6u * RITMO_PASSO_TICKS)
#define RITMO_ALVO_LENTO_TICKS (4u * RITMO_PASSO_TICKS)   /* v4n: telas lentas (ritmo_lento) */
static uint32_t ritmo_alvo(void) { return ritmo_lento ? RITMO_ALVO_LENTO_TICKS : RITMO_ALVO_TICKS; }
static uint32_t ritmo_nivel_ticks, ritmo_ultimo;
/* Desconta o tempo que passou desde a ultima vez. */
static uint32_t ritmo_nivel(void) {
  const uint32_t agora = kit_relogio(), dt = agora - ritmo_ultimo;
  ritmo_ultimo = agora;
  ritmo_nivel_ticks = ritmo_nivel_ticks > dt ? ritmo_nivel_ticks - dt : 0;
  return ritmo_nivel_ticks;
}
/* Espera enquanto adiantado; devolve quantos passos pular antes do proximo desenhado (0-2). */
static int ritmo_passos_a_pular(void) {
  uint32_t q = ritmo_nivel();
  const uint32_t alvo = ritmo_alvo();   /* v4n */
#ifdef RNRR_PERF_LOG
  const uint32_t e0 = kit_relogio();
  { const int qb = (int)(q / RITMO_TICKS_AMOSTRA) * 4;
    if (qb < perf.fila_min) perf.fila_min = qb;
    if (qb > perf.fila_max) perf.fila_max = qb; }
#endif
  KIT_MARCA(SEC_ESPERA);
  while (q > alvo) {
    DelayThread(500);
    q = ritmo_nivel();
  }
  KIT_MARCA(SEC_CAMADA);
  /* passos abaixo do alvo, arredondado: pula 2 com menos de meio passo de som, 1 com menos de 1,5
     (v4e: com o alvo de 2 passos, falta 2 e 1; os mesmos limites de antes) */
  const uint32_t falta = (alvo - q + RITMO_PASSO_TICKS / 2u) / RITMO_PASSO_TICKS;
  /* v4e: nas telas que desenham devagar (abertura e titulo: ate 45 ms por imagem, desenhador de
     software) pular 2 nao bastava: o jogo ficava a 33-40 passos/s e o som faltava (46-73 blocos
     em silencio por segundo, medido). Com menos de 1 passo de som (o audsrv so toca blocos inteiros
     de 341 amostras: abaixo disso ja ha bloco em silencio), cada desenho seguido nessa situacao pula
     um a mais (ate 6): o som e o jogo ficam a 60, a imagem dessas telas com menos quadros. */
  /* (revisao) comeca em 2 (o maximo de antes) e cresce 1 por desenho seguido com pouco som, ate 6;
     com som de novo, desce 1 por desenho (sem o dente de serra 6 -> 0 nas telas lentas) */
  static int seguidos;
  const int pouco = q < alvo / 2u;   /* v4n: metade do alvo (1 passo com o alvo normal) */
  seguidos = pouco ? (seguidos < 5 ? seguidos + 1 : 5) : (seguidos > 0 ? seguidos - 1 : 0);
  /* (revisao 2) descendo, so pula enquanto ainda falta som para o alvo */
  /* (revisao v4f) descendo, no maximo o que falta para o alvo (0-2): sem rajada depois da tela lenta */
  const int desce = seguidos > 1 ? seguidos : 1;
  const int pular = pouco ? 1 + seguidos : (int)falta < desce ? (int)falta : desce;
#ifdef RNRR_PERF_LOG
  perf.espera_ticks += kit_relogio() - e0;
  perf.pulos += pular;
#endif
  return pular;
}
/* O que cada passo entregou: as amostras de som (com som) ou o tempo de um passo (sem). */
/* v4e: o nivel real do anel do audsrv (amostras; confiavel agora que o leitor para quando falta
   som) acerta a estimativa, que descia enquanto o IOP segurava som num bloco em silencio. */
#ifdef RNRR_SOM_SPU2
static void ritmo_acerta(unsigned fila) {
  ritmo_nivel();
  ritmo_nivel_ticks = fila >= RITMO_MAX_TICKS / RITMO_TICKS_AMOSTRA ? RITMO_MAX_TICKS : fila * RITMO_TICKS_AMOSTRA;
}
#endif
static void ritmo_entregue(int amostras) {
  static unsigned sem_som_aceito;   /* passos seguidos sem o audsrv aceitar nada */
  if (sound) {
    sem_som_aceito = amostras > 0 ? 0u : sem_som_aceito + 1u;
    if (sem_som_aceito >= 10u) {   /* o audsrv parou: o ritmo passa ao relogio do EE */
      LOG("RNRR: o audsrv parou de aceitar som; o jogo segue sem som\n");
      sound = false;
      audsrv_stop_audio();   /* revisao v4f: o resto do anel nao fica tocando */
#ifdef RNRR_SOM_SPU2
      som_spu2_para();
#endif
    }
  }
  const uint32_t t = !sound ? RITMO_PASSO_TICKS : amostras > 0 ? (uint32_t)amostras * RITMO_TICKS_AMOSTRA : 0u;
  ritmo_nivel();
  ritmo_nivel_ticks = t >= RITMO_MAX_TICKS - ritmo_nivel_ticks ? RITMO_MAX_TICKS : ritmo_nivel_ticks + t;
}

/* Botoes do PS2 apertados em qualquer controle (1 = apertado). */
static unsigned botoes(void) {
  unsigned connected = 0;
  uint16_t r0 = 0, r1 = 0;
  read_pad(0, &connected, &r0);
  read_pad(1, &connected, &r1);
  return (unsigned)(r0 | r1);
}

static void carregando(const char *etapa, int passo) {
  formato_carregando(quadro, msx, etapa, passo, 5, 0);
  mostra_quadro(128);
}

/* kit 0.21: com a cena do jogo atras, a tela AJUSTES entra e sai em circulo (kit_tema_iris), como no
   Mario; sem ela, o escurecer de sempre. */
static bool tema_iris;
/* a cada 30 quadros da captura: a tela de carregando de novo (anda) e, no log, quanto ja levou. O relogio
   do EE da a volta em 14,5 s: a conta soma os pedacos (cada um bem menor que isso). */
typedef struct { uint32_t ultimo, ms; } TemaTempo;
static void tema_tempo_anda(TemaTempo *t) {
  const uint32_t agora = kit_relogio();
  t->ms += (agora - t->ultimo) / KIT_CICLOS_POR_MS;
  t->ultimo = agora;
}
static void tema_passo(void *ctx, int feito, int total) {
  tema_tempo_anda(ctx);
  LOG("RNRR: tema: quadro %d de %d em %u ms\n", feito, total, (unsigned)((TemaTempo *)ctx)->ms);
  (void)total;
  formato_carregando(quadro, msx, "Lendo a arte do jogo...", 3, 5, feito / 30);
  mostra_quadro(128);
}

/* ---- trapacas (v4m, como no Mario): TRAPACAS.TXT, as ligadas no TRAPACAS.LIG ---- */
static Trapacas trapacas;
static char trapacas_lugar[40];
static bool trapacas_mudou;
static int trapacas_on;
static void aplica_trapacas(uint8_t *wram) {
  if (trapacas_on) trapacas_aplica(&trapacas, wram);
}

/* Le o TRAPACAS.TXT (o do lugar do save, os outros, o CD da ISO) e liga as que estao no
   TRAPACAS.LIG. Depois de rnrr_jogo_inicia. */
static void trapacas_carrega(void) {
  static char texto[TRAPACAS_BYTES + 1];  /* o TRAPACAS.TXT, depois o TRAPACAS.LIG */
  trapacas.n = 0;
  int n = ksnes_read_text("TRAPACAS.TXT", texto, sizeof(texto), true, trapacas_lugar, sizeof(trapacas_lugar));
  if (n <= 0) {
    trapacas_lugar[0] = '\0';
    LOG("RNRR: trapacas: sem TRAPACAS.TXT\n");
  } else {
    trapacas_le(&trapacas, texto, trapacas_corte(texto, (size_t)n));
    int sem_codigo = 0, recusados = 0;
    for (int i = 0; i < trapacas.n; ++i) {
      sem_codigo += trapacas.t[i].codigos == 0;
      recusados += trapacas.t[i].recusados;
    }
    LOG("RNRR: trapacas: %d no TRAPACAS.TXT (%s); %d sem codigo valido, %d codigos recusados%s\n",
           trapacas.n, trapacas_lugar, sem_codigo, recusados, trapacas.ignoradas ? ", linhas demais" : "");
    int m = ksnes_read_text("TRAPACAS.LIG", texto, sizeof(texto), false, NULL, 0);
    if (m > 0) trapacas_liga_salvas(&trapacas, texto, trapacas_corte(texto, (size_t)m));
  }
  trapacas_on = trapacas_ligadas(&trapacas);
  LOG("RNRR: trapacas ligadas: %d\n", trapacas_on);
  rnrr_jogo_antes_quadro(aplica_trapacas);
}

/* As ligadas vao para o TRAPACAS.LIG (so se mudou). */
static void trapacas_grava(void) {
  if (!trapacas_mudou) return;
  static char texto[TRAPACAS_BYTES];
  int n = trapacas_texto_ligadas(&trapacas, texto, sizeof(texto));
  bool ok = ksnes_write_text("TRAPACAS.LIG", texto, n);
  LOG("RNRR: trapacas ligadas: %d (TRAPACAS.LIG %s)\n", trapacas_ligadas(&trapacas), ok ? "gravado" : "nao gravado");
  if (ok) trapacas_mudou = false;
}

/* Lista de trapacas: X liga e desliga, CIRCULO (ou TRIANGULO, START, e no jogo SELECT) volta;
   cima/baixo andam, esquerda/direita pulam 10. */
static void tela_trapacas(bool no_jogo, int idioma) {
  static FormatoTrapaca itens[TRAPACA_MAX];
  ListaTrapacas l = {.itens = itens, .n = trapacas.n, .marcada = 0, .idioma = idioma,
                     .lugar = NULL, .no_jogo = no_jogo};
  /* revisao: a lista ja preenchida antes do primeiro quadro (voltar logo no comeco desenhava
     itens vazios, com nome NULL, na espera de soltar os botoes) */
  for (int i = 0; i < l.n; ++i)
    itens[i] = (FormatoTrapaca){trapacas.t[i].nome, trapacas.t[i].ligada, trapacas.t[i].codigos > 0};
  static char lugar[64];
  if (trapacas_lugar[0]) {
    snprintf(lugar, sizeof(lugar), idioma == 1 ? "File: %s" : "Arquivo: %s", trapacas_lugar);
    l.lugar = lugar;
  }
  unsigned held = botoes();
  const unsigned voltar = PAD_CIRCLE | PAD_TRIANGLE | PAD_START | (no_jogo ? PAD_SELECT : 0);
  for (int frame = 0;; ++frame) {
    unsigned agora = botoes(), apertou = agora & ~held;
    held = agora;
    if (apertou & voltar) break;
    if (l.n > 0) {
      if (apertou & PAD_UP) l.marcada = (l.marcada + l.n - 1) % l.n, ksnes_blip(sound);
      if (apertou & PAD_DOWN) l.marcada = (l.marcada + 1) % l.n, ksnes_blip(sound);
      if (apertou & PAD_LEFT) l.marcada = l.marcada >= 10 ? l.marcada - 10 : 0, ksnes_blip(sound);
      if (apertou & PAD_RIGHT) l.marcada = l.marcada + 10 < l.n ? l.marcada + 10 : l.n - 1, ksnes_blip(sound);
      Trapaca *t = &trapacas.t[l.marcada];
      if ((apertou & PAD_CROSS) && t->codigos > 0) {
        t->ligada = !t->ligada;
        trapacas_on = trapacas_ligadas(&trapacas);
        trapacas_mudou = true;
        LOG("RNRR: trapaca %s: %s\n", t->ligada ? "ligada" : "desligada", t->nome);
        ksnes_blip(sound);
      }
    }
    for (int i = 0; i < l.n; ++i)
      itens[i] = (FormatoTrapaca){trapacas.t[i].nome, trapacas.t[i].ligada, trapacas.t[i].codigos > 0};
    formato_trapacas(quadro, msx, &l, frame, NULL);
    mostra_quadro(128);
  }
  /* Espera soltar os botoes: o que voltou nao pode chegar no jogo. */
  for (int i = 0; i < 60 && botoes(); ++i) {
    formato_trapacas(quadro, msx, &l, 0, NULL);
    mostra_quadro(128);
  }
}

/* Tela AJUSTES. contagem: comeca sozinha em 5 s (ajustes ja salvos) ate o
   jogador apertar um botao. Volta com X ou START (ou no fim da contagem). */
static void tela_ajustes(KsnesOptions *o, bool contagem, const char *aviso, const char *situacao) {
  Ajustes a = {contagem ? AJUSTE_JOGAR : AJUSTE_VIDEO, o->video == KSNES_VIDEO_480P, o->tela, o->idioma,
               -1, trapacas_on, trapacas.n, aviso, situacao};
  unsigned held = botoes();
  int saindo = -1;
  bool mexeu_video = false;   /* v4m: sem mexer, fica o modo que veio (o 480i do teste da bancada) */
  for (int frame = 0;; ++frame) {
    unsigned agora = botoes(), apertou = agora & ~held;
    held = agora;
    if (saindo < 0 && apertou) {
      contagem = false;
      int dir = (apertou & PAD_LEFT) ? -1 : (apertou & PAD_RIGHT) ? 1 : 0;
      if (a.linha == AJUSTE_TRAPACAS && (apertou & (PAD_CROSS | PAD_RIGHT))) {   /* v4m */
        ksnes_blip(sound);
        tela_trapacas(false, a.idioma);
        trapacas_grava();
        a.trapacas = trapacas_on;
        held = botoes();
      } else if (apertou & (PAD_CROSS | PAD_START)) {
        saindo = frame;
      } else if (apertou & (PAD_UP | PAD_DOWN)) {
        a.linha = (a.linha + ((apertou & PAD_UP) ? AJUSTE_LINHAS - 1 : 1)) % AJUSTE_LINHAS;
        ksnes_blip(sound);
      } else if (dir && a.linha != AJUSTE_JOGAR && a.linha != AJUSTE_TRAPACAS) {
        if (a.linha == AJUSTE_VIDEO) a.video = !a.video, mexeu_video = true;   /* so 240p e 480p na tela (v4m) */
        if (a.linha == AJUSTE_TELA && formato_16_9_vale(a.video)) a.tela = !a.tela;   /* 16:9 so no 480p */
        if (a.linha == AJUSTE_IDIOMA) a.idioma = !a.idioma;
        a.aviso = NULL;
        ksnes_blip(sound);
      }
    }
    if (saindo < 0 && contagem && frame >= 5 * 60) saindo = frame;
    a.segundos = contagem ? 5 - frame / 60 : -1;
    formato_ajustes(quadro, msx, &a, frame);   /* kit 0.9.6: no 240p a linha Tela fica 4:3, cinza, com o aviso */
    int bright = frame < 15 ? frame * 128 / 15 : 128;
    if (saindo >= 0) {
      bright = 128 - (frame - saindo) * 128 / 15;
      if (frame - saindo > 15) break;
    }
    if (tema_iris) {   /* kit 0.21: circulo de 0 a 200 pontos (o canto fica a 196 do meio) em 15 quadros */
      const int raio = saindo >= 0 ? 200 - (frame - saindo) * 200 / 15 : frame < 15 ? frame * 200 / 15 : 200;
      if (raio < 200) kit_tema_iris(quadro, FORMATO_W, FORMATO_H, raio < 0 ? 0 : raio);
      bright = 128;
    }
    mostra_quadro(bright < 0 ? 0 : bright);
  }
  if (mexeu_video) o->video = a.video ? KSNES_VIDEO_480P : KSNES_VIDEO_240P;
  o->tela = a.tela, o->idioma = a.idioma;
}

/* No modo novo: X ou START em 10 s confirma que a TV mostra a imagem. */
static bool confirma_video(int idioma) {
  unsigned held = botoes();
  for (int frame = 0; frame < 10 * 60; ++frame) {
    unsigned agora = botoes(), apertou = agora & ~held;
    held = agora;
    if (frame > 20 && (apertou & (PAD_CROSS | PAD_START))) return true;
    formato_confirma(quadro, msx, video.modo, idioma, 10 - frame / 60, frame);
    mostra_quadro(frame < 15 ? frame * 128 / 15 : 128);
  }
  return false;
}

static bool mesmas_opcoes(const KsnesOptions *a, const KsnesOptions *b) {
  return a->tela == b->tela && a->video == b->video && a->idioma == b->idioma &&
         (a->compat == 1) == (b->compat == 1);
}

/* v4m: L2+R2+SELECT no jogo. Pausa o laco (o flip assincrono e o envio ao GS terminam antes),
   mostra a lista de trapacas no mesmo modo de video e volta com o ritmo zerado (o tempo parado
   nao vira passos a pular). */
static void trapacas_no_jogo(void) {
  /* Revisao geral 03/12: o revisor sugeriu um gsKit_switch_context aqui (a lista comeca no buffer
     que esta na TV). Ele troca tambem o PrimContext do gsKit; nos dois testes com ele a lista nao
     apareceu na corrida (nao ficou provado que foi ele: o momento do botao tambem mudou). Ficou a
     versao abaixo, conferida no PS2 com a lista aberta e fechada na corrida. */
  flip_espera();
  flip_assincrono(false);
#ifdef RNRR_QUADRO
  gs_ps2_devolve();
#endif
  tela_trapacas(true, opcoes.idioma);
  trapacas_grava();
#ifdef RNRR_QUADRO
  if (gs_desenho) gs_ps2_tudo_sujo();   /* a lista usou a VRAM: o desenho do GS refaz o cache */
#endif
  flip_assincrono(true);
  ritmo_ultimo = kit_relogio();
  ritmo_nivel_ticks = 0;
}

int main(int argc, char **argv) {
  char folder[KSNES_PATH] = "", actual[KSNES_PATH] = "", report[1024], msg[KSNES_PATH + 128];   /* caminho inteiro + o texto (o -Wformat-truncation apontou corte) */
  if (argc && argv && argv[0]) ksnes_boot_folder(argv[0], folder);
  bool from_disc = ksnes_path_is_disc(folder);
  video_abre(VIDEO_AJUSTES, false);
  carregando(from_disc ? "Controles e Memory Card..." : "Pendrive, controles e Memory Card...", 1);
  start_drivers(from_disc, strncmp(folder, "host", 4) == 0);
  if (!sound) LOG("RNRR: audio indisponivel, continuando.\n");
  {   /* kit 0.22: qual PS2 (BIOS, regiao, IOP provavel), para separar erro do port de erro de um console */
    KitConsole ps2;
    char linha[KIT_CONSOLE_RESUMO_TAM];
    kit_console_ler(&ps2);
    LOG("RNRR: %s\n", kit_console_resumo(&ps2, linha, sizeof linha));
    (void)linha;
  }
#ifdef KIT_MONITOR
  {   /* monitor (so no ELF de teste): o IOP ja esta pronto (drivers e audsrv carregados) */
    const int mon = KIT_MON_INICIAR(NULL);
    LOG("RNRR: monitor %d\n", mon);
    (void)mon;
#define RNRR_NOMEIA_SECAO(n, c, s) if (c) KIT_MON_NOME(c, s);   /* a 0 (resto) o monitor ja conhece */
    RNRR_SECOES(RNRR_NOMEIA_SECAO)
#undef RNRR_NOMEIA_SECAO
  }
#endif
  carregando("Procurando o jogo...", 2);
  uint8_t *rom = NULL;
  uint32_t crc = 0;
  RomResult result = ROM_MISSING;
  for (int i = 0; i < 25 && result == ROM_MISSING; ++i) {
    result = ksnes_find_rom(folder, &rom, actual, &crc);
    if (result == ROM_MISSING) usleep(200000);
  }
  if (result == ROM_MISSING)
    stop_with("Coloque " JOGO_SNES_ROM_NOME ".zip ou " JOGO_SNES_ROM_CURTA ".SFC\nem APPS/" JOGO_SNES_PASTA
              " no pendrive\n(FAT32 ou exFAT) e abra o ELF de novo.");   /* desembaracar G: tudo do jogo_snes.h */
  if (result != ROM_GOOD) {
    const char *motivo =
        result == ROM_BAD_ZIP ? "ZIP invalido ou sem arquivo .sfc/.smc."
        : result == ROM_BAD_SIZE ? "Tamanho incorreto. Use o jogo USA de SNES, 1 MiB (" JOGO_SNES_ROM_BYTES_TXT " bytes),\nsem cabecalho de copiador."
        : result == ROM_NO_MEMORY ? "Memoria insuficiente." : "Erro de leitura da midia.";
    if (result == ROM_BAD_CRC)
      snprintf(msg, sizeof(msg), "%s\nCRC32 lido: %08lX  |  Esperado: " JOGO_SNES_ROM_CRC_TXT "\nEsta versao precisa do cartucho USA original.",
               actual, (unsigned long)crc);
    else
      snprintf(msg, sizeof(msg), "%s\n%s", actual, motivo);
    stop_with(msg);
  }
  carregando("Ligando o SNES...", 3);
  /* kit 0.21: as telas com a cara do jogo. A captura liga o jogo do jogador e o roda sem tela e sem som
     ate o menu (tema_rnrr.h), guardando a tela-titulo, a fonte e a caveira; o jogo continua dali depois
     da abertura (decisao do Guilherme, 06/12/2026: religar do zero cobraria de novo os ~12 s da captura).
     Se o jogo parar na captura, liga de novo do zero, com as telas de sempre.
     A ROM nao e liberada: o nucleo continua lendo dela. */
  {
    TemaTempo tempo = {kit_relogio(), 0};
#ifdef RNRR_SOM_SPU2
    som_spu2_captura(1);   /* revisao: a fila de eventos do SPU2 nao enche durante a captura */
#endif
    int tem = tema_rnrr_captura(rom, tema_passo, &tempo);
#ifdef RNRR_SOM_SPU2
    som_spu2_captura(0);
#endif
    tema_tempo_anda(&tempo);
    LOG("RNRR: tema: cena %d, fonte %d, icone %d (%d quadros do jogo em %u ms)%s\n", tem > 0 && (tem & TEMA_RNRR_CENA),
        tem > 0 && (tem & TEMA_RNRR_FONTE), tem > 0 && (tem & TEMA_RNRR_ICONE), TEMA_RNRR_QUADROS,
        (unsigned)tempo.ms, tem < 0 ? "; o jogo parou: ligado de novo" : "");
    if (tem < 0) {
      tem = 0;
      carregando("Ligando o SNES de novo...", 4);
      if (!rnrr_jogo_inicia(rom)) stop_with("O nucleo recusou a ROM.");
    }
    if (tem) {
      KitTema t;
      tema_rnrr_monta(&t);
      kit_tema(&t);
    }
    tema_iris = (tem & TEMA_RNRR_CENA) != 0;
#ifdef RNRR_MEDE_TEMA   /* so para medir (PS2_OPT): quanto custa desenhar as telas com o tema */
    {
      static const Ajustes a = {AJUSTE_VIDEO, 1, 0, 0, -1, 0, 0, NULL, "Ajustes: teste"};
      uint32_t t1 = kit_relogio();
      for (int i = 0; i < 30; ++i) kit_tema_fundo(quadro, FORMATO_W, FORMATO_H, i, kit_tema_atual()->escurece);
      const uint32_t t2 = kit_relogio();
      for (int i = 0; i < 30; ++i) formato_ajustes(quadro, msx, &a, i);
      const uint32_t t3 = kit_relogio();
      for (int i = 0; i < 30; ++i) kit_tema_texto(quadro, FORMATO_W, FORMATO_H, msx, 10, 10,
                                                  "Este port e gratuito e sempre vai ser.", 0xFFFFFF, 1);
      const uint32_t t4 = kit_relogio();
#define RNRR_US(d) ((unsigned)((d) / 30u / (KIT_CICLOS_POR_MS / 1000u)))
      LOG("RNRR: tema: fundo %u us, AJUSTES inteira %u us, uma linha de texto %u us (por quadro)\n",
          RNRR_US(t2 - t1), RNRR_US(t3 - t2), RNRR_US(t4 - t3));
#undef RNRR_US
    }
#endif
  }
  carregando("Pronto!", 5);

  /* Ajustes: o padrao, depois o RNRR.CFG (Gravador no PC) e por cima o
     RNRR.OPT (o que foi escolhido no PS2). Com tudo salvo, a tela AJUSTES
     comeca sozinha em 5 s. */
  KsnesOptions cfg, salvo;
  ksnes_read_config(&cfg);
  ksnes_options_clear(&salvo);
  ksnes_read_saved_options(&salvo);
  /* Os relatorios depois da leitura: antes dela o lugar ainda nao e conhecido. */
  ksnes_storage_report(report, sizeof(report));
  LOG("RNRR: drivers de controle e Memory Card: %s\n%s", card_drivers, report);
  ksnes_load_report(report, sizeof(report));
  LOG("RNRR: %sOs ajustes vao para: %s\n", report, ksnes_save_location());
  trapacas_carrega();   /* v4m: depois de achar o lugar do save (o TRAPACAS.TXT fica ao lado) */
  opcoes = (KsnesOptions){0, KSNES_VIDEO_240P, 0, 0, 0};
  const KsnesOptions *fontes[2] = {&cfg, &salvo};
  for (int i = 0; i < 2; ++i) {
    if (fontes[i]->tela >= 0) opcoes.tela = fontes[i]->tela;
    if (fontes[i]->video >= 0) opcoes.video = fontes[i]->video == KSNES_VIDEO_480I ? KSNES_VIDEO_240P : fontes[i]->video;
    if (fontes[i]->idioma >= 0) opcoes.idioma = fontes[i]->idioma;
    if (fontes[i]->compat >= 0) opcoes.compat = fontes[i]->compat;
  }
  /* revisao v4m: um 480i salvo (o modo saiu da tela) abre como 240p, mas nao vale como confirmado:
     a tela AJUSTES aparece sem contagem e o 240p passa pelo "a imagem apareceu?" (volta sozinho). */
  if (salvo.video == KSNES_VIDEO_480I) salvo.video = KSNES_OPT_ASK;
  {   /* kit 0.17: so no ELF de teste da bancada (-DKIT_TESTE_VIDEO, testes/rodar_port_ps2.sh e o
         kit/ferramentas/bancada/matriz_video.sh): o modo do teste, largura normal (1280: o cartao da bancada
         tem compat=1 e o teste nao herda), sem confirmar e sem gravar (o salvo fica igual ao usado) */
    int tv_video = opcoes.video == KSNES_VIDEO_480P, tv_tela = opcoes.tela, tv_entrelacado = 0;
    if (kit_teste_video(&tv_video, &tv_tela, &tv_entrelacado)) {
      opcoes.video = tv_entrelacado ? KSNES_VIDEO_480I : tv_video ? KSNES_VIDEO_480P : KSNES_VIDEO_240P;
      opcoes.tela = tv_tela;
      opcoes.compat = 0;
      salvo.video = opcoes.video, salvo.tela = opcoes.tela, salvo.compat = 0;
#ifdef KIT_TESTE_VIDEO
      LOG("RNRR: teste de video: %s (largura normal)\n", kit_teste_video_nome(KIT_TESTE_VIDEO));
#endif
    }
  }
  const bool conhecido = salvo.video >= 0 && salvo.tela >= 0;
  const KsnesOptions inicio = opcoes;
  const char *lugar = ksnes_save_location();
  char situacao[96], aviso_texto[64];
  if (strncmp(lugar, "NENHUM", 6) == 0)
    snprintf(situacao, sizeof(situacao), "Sem lugar para salvar os ajustes.");
  else
    snprintf(situacao, sizeof(situacao), "Ajustes: %s", lugar);
  const char *aviso = NULL;
  bool contagem = conhecido;
  for (;;) {
    tela_ajustes(&opcoes, contagem, aviso, situacao);
    contagem = false;
    aviso = NULL;
    /* O modo que ja foi confirmado nesta TV entra direto; um modo novo
       pergunta se a imagem apareceu. Se 1280 colunas nao aparecerem, tenta
       a largura antiga (512, ou 640 no 480p) antes de voltar para os
       ajustes. */
    if (conhecido && opcoes.video == salvo.video) {
      /* A largura confirmada antes (um teste que falhou zera opcoes.compat). */
      opcoes.compat = inicio.compat;
      video_abre(opcoes.video, opcoes.compat == 1);
      break;
    }
    opcoes.compat = 0;
    video_abre(opcoes.video, false);
    if (confirma_video(opcoes.idioma)) break;
    video_abre(opcoes.video, true);
    if (confirma_video(opcoes.idioma)) {
      opcoes.compat = 1;
      break;
    }
    static const char *const nomes[] = {"240p", "480p", "480i"};
    snprintf(aviso_texto, sizeof(aviso_texto),
             opcoes.idioma == 1 ? "The TV did not show %s. Pick another." : "A TV não mostrou o %s. Escolha outro.",
             nomes[opcoes.video]);
    aviso = aviso_texto;
    video_abre(VIDEO_AJUSTES, false);
  }
  /* Se nao gravou agora (sem lugar ainda), o laco tenta de novo a cada 300 quadros. */
  /* kit 0.17 (revisao): o ELF de teste nunca grava (o save do cartao da bancada fica como esta) */
  if (!KIT_TESTE_VIDEO_ATIVO && (!conhecido || !mesmas_opcoes(&opcoes, &inicio)) && !ksnes_save_options(&opcoes))
    opcoes_trocadas = true;
  /* v4m: Idioma = portugues traduz o jogo tambem (ptbr.c: textos na copia da ROM em memoria e
     letras acentuadas na VRAM); em ingles a ROM fica como veio. */
  if (!ptbr_rom(rom, RNRR_ROM_BYTES, opcoes.idioma == 0)) LOG("RNRR: traducao nao aplicada (ROM diferente)\n");

  /* kit 0.9.5: a abertura desenha na textura da tela de AJUSTES (320 x 224 CT32, livre agora e enviada de
     novo a cada quadro de menu). Antes ela pedia 286.720 bytes ao gsKit: no 480p sobravam 81.920 e a
     abertura era pulada ("Not enough VRAM"); no 240p ficava presa ate o proximo video_abre. */
  _Static_assert(FORMATO_W * FORMATO_H * 4u >= KSNES_INTRO_VRAM_BYTES, "textura dos AJUSTES menor que a abertura");
  /* no log, o comeco e o fim da abertura (pulada: as duas linhas juntas; mostrada: 8 s ate a tela de
     apoio e mais ate o botao). O relogio do EE da a volta em 14,5 s, entao o tempo fica com quem le o log. */
  LOG("RNRR: abertura: comeca\n");
  ksnes_intro_em(gs, quadro_tex.Vram, video.p480, sound, RNRR_VERSAO, 0);
  LOG("RNRR: abertura: terminou\n");
  video.wide = opcoes.tela == 1 && tela_16_9_vale(video.modo);   /* 16:9 so no 480p */
#ifdef RNRR_CONTADORES_PORT
  contadores_liga();
#endif
#ifdef RNRR_PILHA_SPR
  spr_marca();
#endif
  /* v3z: a pilha do laco do jogo fica sempre na mesma posicao em relacao aos dados globais
     (_fbss), modulo 4 KB (cada via do cache de dados do EE: 8 KB, 2 vias). Os dados vem logo
     depois do codigo, entao qualquer mudanca no tamanho do codigo os movia em relacao a pilha
     (que fica no topo da memoria); em algumas posicoes algum dado global quente caia nas mesmas
     linhas do cache que a pilha e o nucleo ia de ~11 mil para 60 a 100 mil faltas de cache de
     dados por passo (logica de 13 para ate 21 ms, medido com -DRNRR_CONTADORES_PORT). Medido no
     console (posicao do $sp aqui): 224, 736, 1760 e 3808 bons; ~350 e 2784 ruins. 736 e a de
     todos os testes ate a v3y. A ancora e o _fbss, nao os dados quentes em si: uma mudanca
     grande nos dados globais ainda pode pedir outra medida. O alloca vale ate o fim do main
     (nao trocar por vetor de tamanho variavel: esse devolve a pilha no fim do bloco). Com a
     pilha do passo na scratchpad (RNRR_PILHA_SPR, padrao) isto vale para o resto do laco (som,
     apresentacao) e para a versao com -DRNRR_PILHA_NORMAL. */
#ifndef RNRR_PILHA_REL
#define RNRR_PILHA_REL 736u
#endif
  {
    extern char _fbss[];
    uintptr_t sp;
    __asm__ __volatile__("move %0, $sp" : "=r"(sp));
    const unsigned rel = (unsigned)((sp - (uintptr_t)_fbss) & 4095u);
    const unsigned ajuste = ((rel - RNRR_PILHA_REL) & 4095u) & ~15u;
    if (ajuste) { volatile char *desce = __builtin_alloca(ajuste); desce[0] = 0; }
#ifdef RNRR_PERF_LOG
    __asm__ __volatile__("move %0, $sp" : "=r"(sp));
    LOG("RNRR pilha: fbss %08x antes %u ajuste %u agora %u\n", (unsigned)(uintptr_t)_fbss, rel, ajuste,
           (unsigned)((sp - (uintptr_t)_fbss) & 4095u));
#endif
  }
  flip_assincrono(true);
  ritmo_ultimo = kit_relogio();
  ritmo_nivel_ticks = 0;
  unsigned desde_flush = 300;
  for (;;) {
    /* v3y: o ritmo vem do som (ritmo_passos_a_pular): espera se adiantado, pula ate 2
       desenhos se atrasado. */
    const int pending = ritmo_passos_a_pular();
    /* revisao v4f: para de pular assim que o som chega ao alvo (o passo desenhado nao atrasa) */
    for (int i = 0; i < pending; ++i) {
      step_game(false);
      if (sound && ritmo_nivel() >= ritmo_alvo()) break;
    }
    step_game(true);
    present();
    if (abre_trapacas) {   /* v4m: o jogo espera enquanto a lista esta aberta */
      abre_trapacas = false;
      trapacas_no_jogo();
    }
    /* Ajuste trocado no jogo: grava no maximo uma vez a cada 300 quadros. */
    if (desde_flush < 300) ++desde_flush;
    if (opcoes_trocadas && desde_flush >= 300) {
      if (ksnes_options_flush()) opcoes_trocadas = false;
      desde_flush = 0;
    }
  }
}
