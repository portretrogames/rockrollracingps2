/* bench_pc.c - roda o nucleo estatico do Rock n' Roll Racing sem tela (PC ou PS2).
 *
 * Uso: bench_pc <rom.sfc> <quadros> [pasta_saida] [roteiro] [medir_desde]
 *   rom.sfc: a ROM USA sem cabecalho, exatamente 1.048.576 bytes.
 *   roteiro: "quadro:botoes,quadro:botoes,..." em ordem crescente de quadro (botoes
 *            em hexa no formato do SNES: B=8000 Y=4000 Select=2000 Start=1000
 *            Cima=0800 Baixo=0400 Esq=0200 Dir=0100 A=0080 X=0040 L=0020 R=0010);
 *            cada entrada vale a partir daquele quadro ate a proxima.
 *   medir_desde: so mede tempo e perfil a partir desse quadro (para medir a corrida
 *            de demonstracao, ~2100, sem o comeco do jogo). Pasta/roteiro vazios: "-".
 * Mede so o tempo do nucleo (CRC, PPM e printf ficam fora da medida), conta as
 * amostras de som e grava PPM a cada 300 quadros (e o ultimo) na pasta de saida.
 * Sai com 0 se rodou todos os quadros, 1 se o nucleo parou ou deu erro, 2 se o uso
 * estiver errado. A ROM nunca e alterada nem copiada.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#ifdef RNRR_QUADRO
#include "ptbr.h"   /* v4m; so no modo quadro (BASE=1 nao tem) */
#endif
#ifndef _EE
#include "../kit/snes/trapacas.h"   /* v4m: RNRR_TRAPACAS (so no PC) */
#endif
#include "v10_2_machine.h"
#ifdef RNRR_SOM_SPU2
#include "../nucleo/v10_2_audio/spu2/spu2_som.h"
#endif
#ifdef RNRR_QUADRO
#include "quadro.h"
#endif
#if defined(RNRR_CONFERE_ROTINAS) && (defined(RNRR_CONFERIR) || defined(RNRR_SEM_ROTINAS_C) || !defined(RNRR_QUADRO))
#error "RNRR_CONFERE_ROTINAS precisa do modo quadro com os lacos em C (sem RNRR_CONFERIR nem RNRR_SEM_ROTINAS_C)"
#endif
#ifdef RNRR_CALLGRIND
#include <valgrind/callgrind.h>   /* valgrind --tool=callgrind --instr-atstart=no */
#endif
#ifdef RNRR_PERFIL
#include "perfil.h"   /* so existe no nucleo/ (BASE=1 nao tem perfil) */
#endif
#ifdef RNRR_PERFIL_MODELO
#include "perfil.h"   /* g_perfil_modelo (perfil.c) */
#endif
#ifdef RNRR_PERFIL_SPC
/* Perfil por endereco do SPC700 (PC): grava <pasta>/perfil_spc.csv ("AAAA,execucoes"). */
uint32_t g_perfil_spc[65536];
#endif
#ifdef RNRR_PERFIL_PC
/* Contagem por endereco de instrucao (nucleo/v10_2_machine.c), desde medir_desde.
 * Grava <pasta>/perfil_pc.csv ("endereco,execucoes"), para testes/mapa/gerar_mapa.py. */
uint32_t *g_perfil_pc;
#endif

static uint32_t g_tab_crc[256];
static uint64_t g_amostras;
static uint32_t g_crc_som = 0xFFFFFFFFu;

static void crc_inicia(void) {
    for (uint32_t i = 0; i < 256u; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
        g_tab_crc[i] = c;
    }
}

static uint32_t crc32_add(uint32_t c, const void *d, size_t n) {
    const uint8_t *p = (const uint8_t *)d;
    while (n--) c = g_tab_crc[(c ^ *p++) & 0xFFu] ^ (c >> 8);
    return c;
}

#if defined(RNRR_SOM_SPU2) && !defined(_EE)
/* v4a: as vozes no SPU2 tocadas pelo simulador (testes/spu2_sim.c); RNRR_PCM48=arquivo grava o
 * som delas a 48 kHz (s16 estereo). O RNRR_PCM continua com o que sai do DSP do EE (o locutor). */
#include "spu2_sim.h"
static FILE *g_pcm48;
static uint64_t g_gerado48;
static void spu2_passo_pc(void) {
    static Spu2Envio env[64];
    static Spu2Evento ev[SPU2_MAX_EVENTOS];
    static int16_t buf[2 * 4096];
    static int aberto;
    unsigned n, i;
    if (!aberto) {
        const char *nome = getenv("RNRR_PCM48");
        aberto = 1;
        spu2sim_liga();
        spu2_som_ativa(1);
        if (nome && *nome && !(g_pcm48 = fopen(nome, "wb"))) fprintf(stderr, "RNRR_PCM48: nao abriu %s\n", nome);
    }
    while ((n = spu2_som_envios(env, 64)) != 0)
        for (i = 0; i < n; i++) spu2sim_envio(env[i].endereco, env[i].dados, env[i].bytes);
    while ((n = spu2_som_eventos(ev, SPU2_MAX_EVENTOS)) != 0)
        for (i = 0; i < n; i++) spu2sim_evento(&ev[i]);
    {
        static uint64_t ultimo32, total32;
        const uint32_t agora = spu2_som_agora();
        total32 += (uint32_t)(agora - (uint32_t)ultimo32);
        ultimo32 = agora;
        uint64_t alvo = total32 * 3u / 2u;
        while (g_gerado48 < alvo) {
            unsigned k = (unsigned)((alvo - g_gerado48) > 4096u ? 4096u : (alvo - g_gerado48));
            spu2sim_gera(buf, k);
            if (g_pcm48) fwrite(buf, 4, k, g_pcm48);
            g_gerado48 += k;
        }
    }
}
#endif
#ifndef _EE
static FILE *g_pcm;   /* RNRR_PCM=arquivo: grava o som (s16 estereo) para comparar (testes/compara_pcm.py) */
#endif
static void som(void *ctx, int16_t l, int16_t r) {
    int16_t s[2] = {l, r};
    (void)ctx;
    g_amostras++;
    g_crc_som = crc32_add(g_crc_som, s, sizeof(s));
#ifndef _EE
    {
        static int aberto;
        if (!aberto) {
            const char *n = getenv("RNRR_PCM");
            aberto = 1;
            if (n && *n && !(g_pcm = fopen(n, "wb"))) fprintf(stderr, "RNRR_PCM: nao abriu %s\n", n);
        }
        if (g_pcm) fwrite(s, sizeof(s), 1, g_pcm);
    }
#endif
}

static double agora(void) {
#ifdef _EE
    return (double)clock() / CLOCKS_PER_SEC;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
#endif
}

/* Grava o quadro publicado em PPM, uma linha por fwrite. Devolve 0 se falhar. */
static int grava_ppm(const JSV10_2Machine *m, const char *pasta, unsigned q) {
    char nome[1024];
    uint8_t linha[256u * 3u];
    unsigned h = m->ppu.overscan ? 239u : 224u;
    int n = snprintf(nome, sizeof(nome), "%s/quadro_%05u.ppm", pasta, q);
    if (n < 0 || (size_t)n >= sizeof(nome)) return 0;
    FILE *f = fopen(nome, "wb");
    if (!f) { perror(nome); return 0; }
    int ok = fprintf(f, "P6\n256 %u\n255\n", h) > 0;
    for (unsigned y = 0; ok && y < h; y++) {
        for (unsigned x = 0; x < 256u; x++) {
            size_t i = ((size_t)y * 256u + x) * 2u;
            uint16_t c = (uint16_t)(m->published_framebuffer[i] |
                                    (m->published_framebuffer[i + 1] << 8));
            linha[x * 3u] = (uint8_t)((c & 31u) * 255u / 31u);
            linha[x * 3u + 1u] = (uint8_t)(((c >> 5) & 31u) * 255u / 31u);
            linha[x * 3u + 2u] = (uint8_t)(((c >> 10) & 31u) * 255u / 31u);
        }
        ok = fwrite(linha, 1, sizeof(linha), f) == sizeof(linha);
    }
    if (fclose(f) != 0) ok = 0;
    if (!ok) fprintf(stderr, "erro ao gravar %s\n", nome);
    return ok;
}

/* Le a ROM: exatamente JSV10_2_ROM_SIZE bytes (uma .smc com cabecalho e recusada). */
static uint8_t *le_rom(const char *caminho) {
    FILE *f = fopen(caminho, "rb");
    if (!f) { perror(caminho); return NULL; }
    uint8_t *rom = malloc(JSV10_2_ROM_SIZE);
    if (!rom) { fprintf(stderr, "sem memoria para a ROM\n"); fclose(f); return NULL; }
    size_t lidos = fread(rom, 1, JSV10_2_ROM_SIZE, f);
    int sobra = fgetc(f) != EOF;
    fclose(f);
    if (lidos != JSV10_2_ROM_SIZE || sobra) {
        fprintf(stderr, "ROM com tamanho errado (precisa de %u bytes, sem cabecalho)\n",
                (unsigned)JSV10_2_ROM_SIZE);
        free(rom);
        return NULL;
    }
    return rom;
}


#if defined(_EE) && defined(RNRR_CONTADORES)
/* Contadores de desempenho do EE (COP0 PCCR/PCR0/PCR1). EVENTO0 e EVENTO1 escolhem o que
 * PCR0 e PCR1 contam (tabela do manual do EE Core, cap. "Performance Counter"):
 *   PCR0: 1 ciclos, 6 falha no cache de instrucoes, 12 instrucoes completadas
 *   PCR1: 1 ciclos, 3 desvio mal previsto, 6 falha no cache de dados, 12 instrucoes
 * Conta em modo usuario, supervisor, kernel e EXL. Os contadores tem 31 bits (o bit 31
 * marca estouro); o bench zera no inicio da medida e le no fim. */
#ifndef EVENTO0
#define EVENTO0 6
#endif
#ifndef EVENTO1
#define EVENTO1 6
#endif
static void contadores_liga(void) {
    uint32_t pccr = (1u << 31) | ((uint32_t)EVENTO1 << 15) | (0xFu << 11) | ((uint32_t)EVENTO0 << 5) | (0xFu << 1);
    uint32_t zero = 0;
    /* v4k: para a contagem, zera e so depois liga, sem interrupcao no meio. Antes ligava primeiro e
     * zerava depois: um contador com o valor velho perto de 0x7FFFFFFF passava do bit 31 nesse
     * intervalo (excecao de estouro do contador) e o bench travava as vezes no quadro em que liga. */
    __asm__ __volatile__("di\n\tsync.p\n\tmtps %1, 0\n\tsync.p\n\tmtpc %1, 0\n\tmtpc %1, 1\n\tsync.p\n\t"
                         "mtps %0, 0\n\tsync.p\n\tei" : : "r"(pccr), "r"(zero) : "memory");
}
static void contadores_le(uint32_t *c0, uint32_t *c1) {
    uint32_t a, b;
    __asm__ __volatile__("mfpc %0, 0\n\tmfpc %1, 1" : "=r"(a), "=r"(b));
    *c0 = a; *c1 = b;
}
/* So o tempo do nucleo entra na soma (CRC, PPM e printf ficam fora, como no tempo).
 * Diferencas em 31 bits: o estouro de um contador nao estraga a soma. */
static uint32_t g_pc0_base, g_pc1_base;
static uint64_t g_pc0_soma, g_pc1_soma;
static void contadores_base(void) { contadores_le(&g_pc0_base, &g_pc1_base); }
static void contadores_soma(void) {
    uint32_t a, b;
    contadores_le(&a, &b);
    g_pc0_soma += (a - g_pc0_base) & 0x7FFFFFFFu;
    g_pc1_soma += (b - g_pc1_base) & 0x7FFFFFFFu;
}
#endif

typedef struct { unsigned quadro; uint16_t botoes, botoes2; uint8_t tem2; } Passo;   /* v4l: botoes2 = controle 2 */

/* Le o roteiro ("quadro:botoes" em hexa, ou "quadro:botoes/botoes2" para os dois controles, v4l);
 * devolve o numero de passos ou -1 se estiver malformado. */
static int le_roteiro(const char *texto, Passo *rot, unsigned max) {
    unsigned n = 0;
    const char *p = texto;
    while (*p) {
        char *fim;
        unsigned long q = strtoul(p, &fim, 10);
        if (fim == p || *fim != ':') return -1;
        p = fim + 1;
        unsigned long b = strtoul(p, &fim, 16), b2 = 0;
        int tem2 = 0;
        if (fim == p || b > 0xFFFFul) return -1;
        if (*fim == '/') {
            const char *p2 = fim + 1;
            b2 = strtoul(p2, &fim, 16);
            if (fim == p2 || b2 > 0xFFFFul) return -1;
            tem2 = 1;
        }
        if (*fim != ',' && *fim != '\0') return -1;
        if (n == max || (n > 0 && q < rot[n - 1].quadro)) return -1;
        rot[n].quadro = (unsigned)q;
        rot[n].botoes = (uint16_t)b;
        rot[n].botoes2 = (uint16_t)b2;
        rot[n].tem2 = (uint8_t)tem2;
        n++;
        p = *fim ? fim + 1 : fim;
    }
    return (int)n;
}

#ifdef RNRR_GS_PC
#include "gs_pc.h"
static unsigned gs_quadros_dif;
#endif
/* 03/12/2026: no PS2 o main de verdade e o do fim do arquivo (ele nunca volta: veja la). */
#ifdef _EE
#define BENCH_MAIN bench_main
static int fim_impresso;   /* o "fim do bench" ja saiu */
#else
#define BENCH_MAIN main
#endif
int BENCH_MAIN(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "uso: %s rom.sfc quadros [pasta] [roteiro]\n", argv[0]);
        return 2;
    }
    char *fim;
    unsigned long quadros_l = strtoul(argv[2], &fim, 10);
    if (*fim || quadros_l == 0 || quadros_l > 10000000ul) {
        fprintf(stderr, "quadros invalido: %s\n", argv[2]);
        return 2;
    }
    unsigned quadros = (unsigned)quadros_l;
    /* "" ou "-" = sem pasta / sem roteiro (o ps2client nao passa argumento vazio) */
    const char *pasta = argc > 3 && argv[3][0] && strcmp(argv[3], "-") ? argv[3] : NULL;
    unsigned cada_ppm = 300u;   /* v4j: no PC, RNRR_PPM_CADA=n grava o PPM a cada n quadros */
#ifndef _EE
    { const char *e = getenv("RNRR_PPM_CADA"); if (e && atoi(e) > 0) cada_ppm = (unsigned)atoi(e); }
#endif
    static Passo roteiro[256];
    int nrot = 0;
    if (argc > 4 && argv[4][0] && strcmp(argv[4], "-") && (nrot = le_roteiro(argv[4], roteiro, 256u)) < 0) {
        fprintf(stderr, "roteiro invalido (quadro:botoes em hexa, quadros em ordem, ate 256)\n");
        return 2;
    }
    unsigned medir_desde = 0;
    if (argc > 5) {
        unsigned long v = strtoul(argv[5], &fim, 10);
        if (*fim || v >= quadros) { fprintf(stderr, "medir_desde invalido: %s\n", argv[5]); return 2; }
        medir_desde = (unsigned)v;
    }
    crc_inicia();
    uint8_t *rom = le_rom(argv[1]);
    if (!rom) return 1;
#ifdef RNRR_QUADRO
    { const char *e = getenv("RNRR_PTBR");   /* v4m: traducao PT-BR na copia da ROM */
      if (e && atoi(e) > 0) {
          if (!ptbr_rom(rom, JSV10_2_ROM_SIZE, 1)) { fprintf(stderr, "ptbr: a ROM nao tem o formato esperado\n"); free(rom); return 1; }
          printf("traducao PT-BR ligada\n");
      } }
#endif

    static JSV10_2Machine m;  /* 511 KB: fica fora da pilha */
#ifdef RNRR_PERFIL_PC
    g_perfil_pc = calloc(1u << 24, sizeof(uint32_t));
    if (!g_perfil_pc) { fprintf(stderr, "sem memoria para o perfil\n"); return 1; }
#endif
    /* A mesma partida do ps2/jogo.c (rnrr_jogo_inicia: set_sink, power_on, js_quadro_liga). O bench nao
     * usa a ponte porque tem os modos BASE/EXATO e o GS do PC; mudando a partida num, mude no outro
     * (desembaracar I, 03/12/2026; o testes/teste_jogo_pc.c usa a ponte e confere os mesmos CRCs). */
    js_v10_2_apu_set_sink(som, NULL);
    if (!js_v10_2_power_on(&m, rom, JSV10_2_ROM_SIZE, NULL)) {
        fprintf(stderr, "power_on falhou\n");
        free(rom);
        return 1;
    }
    printf("tamanho da maquina: %u bytes\n", (unsigned)sizeof(m));
#ifdef RNRR_QUADRO
    js_quadro_liga(&m);
#ifdef RNRR_GS_PC
    gs_liga(&m.ppu, &gs_pc_alvo, 1);   /* os dois desenham; cada quadro e comparado */
#endif
    printf("modo quadro\n");
#endif

#if defined(_EE) && defined(RNRR_CONTADORES)
    if (medir_desde == 0) contadores_liga();
    contadores_base();
#endif
#ifdef RNRR_CALLGRIND
    if (medir_desde == 0) CALLGRIND_START_INSTRUMENTATION;
#endif
#ifndef _EE
    const char *despeja = getenv("RNRR_DESPEJA");   /* v4m: lido uma vez (veja o fim do quadro) */
#endif
    /* v4m: RNRR_TRAPACAS="7E13BC:99+7E02E1:03" liga esses codigos (formato do TRAPACAS.TXT) em todo
       quadro, como no PS2; para conferir os codigos da lista. */
#ifndef _EE
    static Trapacas trap;
    int trap_on = 0;
    { const char *e = getenv("RNRR_TRAPACAS");
      if (e && *e) {
          char linha[600];
          snprintf(linha, sizeof linha, "teste = %s\n", e);
          trapacas_le(&trap, linha, strlen(linha));
          if (trap.n == 1 && trap.t[0].codigos > 0 && !trap.t[0].recusados) {
              trap.t[0].ligada = true; trap_on = 1;
              printf("trapacas: %d codigos ligados\n", trap.t[0].codigos);
          } else { fprintf(stderr, "RNRR_TRAPACAS invalido: %s\n", e); free(rom); return 2; }
      } }
#endif
    double nucleo = 0, pior = 0, tq = agora(), inicio = tq;
    unsigned q = 0, ir = 0;
    uint64_t passos = 0;
    uint32_t crc_img = 0xFFFFFFFFu;
    int erro = 0;
    JSV10_2Stop stop;
    while (q < quadros) {
        while (ir < (unsigned)nrot && roteiro[ir].quadro <= q) {
            js_v10_2_set_controller_state(&m, 0, roteiro[ir].botoes);
            if (roteiro[ir].tem2) js_v10_2_set_controller_state(&m, 1, roteiro[ir].botoes2);
            ir++;
        }
#ifndef _EE
        if (trap_on) trapacas_aplica(&trap, m.wram);   /* v4m: como o rnrr_jogo_antes_quadro do PS2 */
#endif
#if defined(RNRR_SO_LOGICA)
        m.ppu.ps2_sem_desenho = 1;   /* nenhum quadro desenhado: mede so a logica (no port o desenho e pelo GS) */
#elif defined(RNRR_DESENHA_1_EM_2)
        m.ppu.ps2_sem_desenho = (uint8_t)(q & 1u);   /* v3: so os quadros pares sao desenhados */
#endif
        js_v10_2_stop_clear(&stop);
#ifdef RNRR_QUADRO
        /* modo quadro (nucleo/quadro.c): um quadro por chamada */
        JSExecResult r = js_quadro_roda(&m, !(m.ppu.ps2_sem_desenho), &stop) ? JS_EXEC_OK : JS_EXEC_STOP;
#else
        JSExecResult r = js_v10_2_step(&m, &stop);
#endif
        passos++;
        if (r != JS_EXEC_OK) {
            printf("PAROU no quadro %u: resultado %d motivo %d endereco %06X linha %u\n",
                   q, (int)r, (int)stop.reason, (unsigned)stop.address, (unsigned)stop.scanline);
            erro = 1;
            break;
        }
        if (js_v10_2_frame_ready(&m)) {
            double t = agora(), dq = t - tq;  /* so o nucleo desde o fim do quadro anterior */
#if defined(_EE) && defined(RNRR_CONTADORES)
            if (q >= medir_desde) contadores_soma();
#endif
            if (q >= medir_desde) {
                nucleo += dq;
                if (dq > pior) pior = dq;
            }
#ifdef RNRR_PERFIL
            if (q + 1u == medir_desde) { memset(g_perfil, 0, sizeof(g_perfil)); memset(g_perfil_vezes, 0, sizeof(g_perfil_vezes)); }
#endif
#ifdef RNRR_ESTAT_PPU
            { extern int js_ppu_estat_ativo; if (q + 1u == medir_desde || medir_desde == 0) js_ppu_estat_ativo = 1; }
#endif
#ifdef RNRR_PERFIL_PC
            if (q + 1u == medir_desde) memset(g_perfil_pc, 0, (1u << 24) * sizeof(uint32_t));
#endif
#ifdef RNRR_PERFIL_SPC
            if (q + 1u == medir_desde) memset(g_perfil_spc, 0, sizeof(g_perfil_spc));
#endif
#ifdef RNRR_PERFIL_MODELO
            if (q + 1u == medir_desde) memset(g_perfil_modelo, 0, sizeof(g_perfil_modelo));
#endif
#if defined(_EE) && defined(RNRR_CONTADORES)
            if (q + 1u == medir_desde) contadores_liga();
#endif
#ifdef RNRR_CALLGRIND
            if (q + 1u == medir_desde) CALLGRIND_START_INSTRUMENTATION;
#endif
#ifdef RNRR_GS_PC
            if (memcmp(m.published_framebuffer, gs_pc_imagem, sizeof(gs_pc_imagem))) {
                unsigned k, dif = 0, pri = 0;
                for (k = 0; k < sizeof(gs_pc_imagem) / 2u; k++)
                    if (m.published_framebuffer[k * 2u] != gs_pc_imagem[k * 2u] || m.published_framebuffer[k * 2u + 1u] != gs_pc_imagem[k * 2u + 1u]) { if (!dif) pri = k; dif++; }
                if (gs_quadros_dif++ < 8u)
                    printf("GS: quadro %u difere em %u pontos (primeiro x=%u y=%u: soft %04X gs %04X)\n", q, dif, pri % 256u, pri / 256u,
                           (unsigned)(m.published_framebuffer[pri * 2u] | (m.published_framebuffer[pri * 2u + 1u] << 8)),
                           (unsigned)(gs_pc_imagem[pri * 2u] | (gs_pc_imagem[pri * 2u + 1u] << 8)));
            }
#endif
#if defined(RNRR_GS_PC) && defined(RNRR_MOTIVO_SOFT)
            if (q % 60u == 59u) {   /* diagnostico: linhas pelo software por motivo, a cada segundo */
                extern unsigned gs_motivo_soft[12];
                unsigned k, t = 0;
                static unsigned long lotes_ant;
                const GsInfo *gi = gs_info();
                for (k = 0; k < 10u; k++) t += gs_motivo_soft[k];
                if (t) {
                    printf("MOTIVO q%u:", q);
                    for (k = 0; k < 8u; k++) printf(" %u", gs_motivo_soft[k]);
                    printf(" | vram %u cgram %u lotes %lu (antes da vram: so apagadas %u, com imagem %u)\n", gs_motivo_soft[8], gs_motivo_soft[9], gi->lotes - lotes_ant, gs_motivo_soft[10], gs_motivo_soft[11]);
                }
                lotes_ant = gi->lotes;
                memset(gs_motivo_soft, 0, sizeof(gs_motivo_soft));
            }
#endif
            crc_img = crc32_add(crc_img, m.published_framebuffer, sizeof(m.published_framebuffer));
            if (pasta && (q % cada_ppm == 0u || q + 1u == quadros) && !grava_ppm(&m, pasta, q)) erro = 1;
#ifndef _EE
            /* traducao (v4m): RNRR_DESPEJA="q1,q2,...:prefixo" grava a VRAM, a CGRAM, a OAM, os
               registros $2100-$213F da PPU e a WRAM (128 KB) nesses quadros (prefixo_<q>.ppu), para estudar a fonte */
            { const char *e = despeja, *dp = e ? strchr(e, ':') : NULL;
              if (dp) {
                  for (const char *c = e; c < dp; ) {
                      char *f2; unsigned long v = strtoul(c, &f2, 10);
                      if (f2 == c) break;
                      if (v == q) {
                          char nome[512]; snprintf(nome, sizeof nome, "%s_%u.ppu", dp + 1, q);
                          FILE *fp = fopen(nome, "wb");
                          int ok = fp && fwrite(m.ppu.vram, 1, sizeof m.ppu.vram, fp) == sizeof m.ppu.vram &&
                              fwrite(m.ppu.cgram, 1, sizeof m.ppu.cgram, fp) == sizeof m.ppu.cgram &&
                              fwrite(m.ppu.oam, 1, sizeof m.ppu.oam, fp) == sizeof m.ppu.oam &&
                              fwrite(m.ppu.registers, 1, sizeof m.ppu.registers, fp) == sizeof m.ppu.registers &&
                              fwrite(m.wram, 1, sizeof m.wram, fp) == sizeof m.wram;   /* v4m: WRAM no fim */
                          if (fp && fclose(fp)) ok = 0;   /* revisao: fecha tambem quando a escrita falha */
                          if (!ok) { perror(nome); erro = 1; }
                      }
                      c = *f2 == ',' ? f2 + 1 : f2;
                  }
              } }
#endif
            js_v10_2_frame_acknowledge(&m);
#if defined(RNRR_SOM_SPU2) && !defined(_EE)
            spu2_passo_pc();
#endif
            q++;
#ifdef _EE
            if (q % 10u == 0u)
                printf("quadro %u: %.1f ms por quadro (so o nucleo)\n", q,
                       q > medir_desde ? nucleo * 1000.0 / (q - medir_desde) : 0.0);
#endif
            tq = agora();
#if defined(_EE) && defined(RNRR_CONTADORES)
            contadores_base();
#endif
        }
    }
#if defined(_EE) && defined(RNRR_CONTADORES)
    {
        unsigned nq = q > medir_desde ? q - medir_desde : 1;
        printf("contadores (evento0 %d, evento1 %d) por quadro, so o nucleo: PCR0 %.0f, PCR1 %.0f\n", EVENTO0, EVENTO1,
               (double)g_pc0_soma / nq, (double)g_pc1_soma / nq);
    }
#endif
    double total = agora() - inicio;
    unsigned qm = q > medir_desde ? q - medir_desde : 0;   /* quadros medidos */
    double ms = qm ? nucleo * 1000.0 / qm : 0.0;
    printf("quadros %u (medidos %u, desde o %u): nucleo %.3f ms por quadro (pior %.3f ms), %.2fx o tempo real; total com CRC/PPM %.1f s\n",
           q, qm, medir_desde, ms, pior * 1000.0, nucleo > 0.0 ? (qm / 60.0988) / nucleo : 0.0, total);
    printf("passos %llu (%.0f por quadro; no modo rapido um passo faz varias instrucoes)\n", (unsigned long long)passos,
           q ? (double)passos / q : 0.0);
    printf("som: %llu amostras (%.1f por quadro) crc %08X\n", (unsigned long long)g_amostras,
           q ? (double)g_amostras / q : 0.0, (unsigned)~g_crc_som);
    printf("imagem: crc %08X\n", (unsigned)~crc_img);
#ifdef RNRR_PERFIL_PC
    {
        char nome[1024];
        snprintf(nome, sizeof(nome), "%s/perfil_pc.csv", pasta ? pasta : ".");
        FILE *f = fopen(nome, "w");
        if (!f) { perror(nome); erro = 1; }
        else {
            unsigned long long total = 0;
            fprintf(f, "endereco,execucoes\n");
            for (uint32_t a = 0; a < (1u << 24); a++)
                if (g_perfil_pc[a]) { fprintf(f, "%02X:%04X,%u\n", (unsigned)(a >> 16), (unsigned)(a & 0xFFFFu), g_perfil_pc[a]); total += g_perfil_pc[a]; }
            if (fclose(f) != 0) erro = 1;
            printf("perfil por endereco: %s (%llu instrucoes, %.0f por quadro medido)\n", nome, total,
                   (double)total / (q > medir_desde ? q - medir_desde : 1));
        }
    }
#endif
#ifdef RNRR_PERFIL_SPC
    {
        char nome[1024];
        snprintf(nome, sizeof(nome), "%s/perfil_spc.csv", pasta ? pasta : ".");
        FILE *f = fopen(nome, "w");
        if (!f) { perror(nome); erro = 1; }
        else {
            unsigned long long total = 0;
            fprintf(f, "endereco,execucoes\n");
            for (uint32_t a = 0; a < 65536u; a++)
                if (g_perfil_spc[a]) { fprintf(f, "%04X,%u\n", (unsigned)a, g_perfil_spc[a]); total += g_perfil_spc[a]; }
            if (fclose(f) != 0) erro = 1;
            printf("perfil do SPC700: %s (%llu instrucoes, %.0f por quadro medido)\n", nome, total,
                   (double)total / (q > medir_desde ? q - medir_desde : 1));
        }
    }
#endif
#ifdef RNRR_PERFIL_MODELO
    { unsigned long long tot = 0; for (unsigned k = 0; k < 65536u; k++) tot += g_perfil_modelo[k];
      for (unsigned n = 0; n < 25u; n++) { unsigned mk = 0; for (unsigned k = 1; k < 65536u; k++) if (g_perfil_modelo[k] > g_perfil_modelo[mk]) mk = k;
        if (!g_perfil_modelo[mk]) break;
        printf("modelo %5u: %10u execucoes (%.1f%%)\n", mk, g_perfil_modelo[mk], tot ? 100.0 * g_perfil_modelo[mk] / tot : 0.0); g_perfil_modelo[mk] = 0; } }
#endif
#ifdef RNRR_CONTA_LENTOS
    { extern unsigned long g_lentos[8]; static const char *mot[8]={"need_irq","irq H/V ligada","irq_level","hclock<=10","autojoy no bit","evento da linha","desenho","outro"};
      for (int k = 0; k < 8; k++) printf("passos lentos %-16s %.0f por quadro (todos os quadros)\n", mot[k], (double)g_lentos[k] / (q ? q : 1)); }
#endif
#ifdef RNRR_PERFIL
    if (qm) {
#if defined(_EE) && defined(RNRR_PERFIL_INSTR)
        const double por_ms = 1000.0;     /* aqui "ms" = milhares de instrucoes do EE */
        printf("perfil em MILHARES DE INSTRUCOES (nao ms) por quadro:\n");
#elif defined(_EE) && defined(RNRR_PERFIL_DCACHE)
        const double por_ms = 1000.0;     /* aqui "ms" = milhares de faltas de cache de dados */
        printf("perfil em MILHARES DE FALTAS DE CACHE DE DADOS (nao ms) por quadro:\n");
#elif defined(_EE)
        const double por_ms = 294912.0;   /* ciclos do EE por ms */
#else
        const double por_ms = 1000000.0;  /* ns por ms */
#endif
        const double nq = qm ? qm : 1;
        double d = g_perfil[PERFIL_DESENHO] / por_ms / nq;
        double s = g_perfil[PERFIL_SOM] / por_ms / nq;
        double dsp = g_perfil[PERFIL_SOM_DSP] / por_ms / nq;
        double total = ms;   /* o "resto" na mesma unidade das partes */
#if defined(_EE) && defined(RNRR_PERFIL_DCACHE)
        total = (double)g_pc1_soma / nq / 1000.0;
#elif defined(_EE) && defined(RNRR_PERFIL_INSTR)
        total = (double)g_pc0_soma / nq / 1000.0;
#endif
#if defined(_EE) && (defined(RNRR_PERFIL_DCACHE) || defined(RNRR_PERFIL_INSTR))
        const char *un = "mil";   /* milhares de faltas ou de instrucoes (veja o cabecalho acima) */
#else
        const char *un = "ms";
#endif
        printf("perfil por quadro: desenho %.2f %s, som %.2f %s (SPC700 %.2f + DSP %.2f), "
               "resto (65816, relogio, DMA) %.2f %s\n", d, un, s, un, s - dsp, dsp, total - d - s, un);
        printf("perfil chamadas por quadro: linhas %.0f, sincronizacoes %.0f, passos do DSP %.0f\n",
               g_perfil_vezes[PERFIL_DESENHO] / nq, g_perfil_vezes[PERFIL_SOM] / nq,
               g_perfil_vezes[PERFIL_SOM_DSP] / nq);
        /* Partes aninhadas: o corpo inclui os acessos (relogio, desenho, som) feitos
         * pela instrucao; o relogio inclui o desenho e o som que acontecem nele. */
        static const char *nome[] = {"desenho", "som", "som DSP", "busca do plano",
                                                  "corpo da instrucao", "relogio", "passo inteiro",
                                                  "busca dos bytes", "lacos em C", "som no corpo",
                                                  "som nos eventos", "som nos lacos em C",
                                                  "DSP: amostras (com o eco)", "DSP: eco e mistura", "laco do 65816"};
        _Static_assert(sizeof nome / sizeof nome[0] == PERFIL_PARTES, "um nome para cada parte do perfil");
        for (int k = 0; k < PERFIL_PARTES; k++)
            printf("perfil %-20s %8.2f %s por quadro, %8.0f chamadas por quadro\n", nome[k],
                   g_perfil[k] / por_ms / nq, un, g_perfil_vezes[k] / nq);
    }
#endif
#ifdef RNRR_CONFERE_ROTINAS
    { extern unsigned long js_quadro_rotinas_resumo(void); if (js_quadro_rotinas_resumo()) erro = 1; }
#endif
#ifdef RNRR_CONTA_DSP
    { extern void dspr_conta_imprime(void); dspr_conta_imprime(); }
    { extern unsigned long g_cd_le[128]; unsigned i; printf("DSP leituras:"); for (i = 0; i < 128u; i++) if (g_cd_le[i]) printf(" %02X=%lu", i, g_cd_le[i]); printf("\n"); }
#endif
#ifdef RNRR_SOM_SPU2
    printf("spu2: amostras %u (%u bytes ADPCM), key-on no SPU2 %u, no EE %u, eventos %u, descartados %u, ram cheia %u, erros %u\n",
           (unsigned)spu2_stats.amostras, (unsigned)spu2_stats.bytes_adpcm, (unsigned)spu2_stats.key_ons_spu2,
           (unsigned)spu2_stats.key_ons_ee, (unsigned)spu2_stats.eventos, (unsigned)spu2_stats.descartados,
           (unsigned)spu2_stats.ram_cheia, (unsigned)spu2_stats.erros);
    {   /* v4j: o resumo e feito na saida da fila: o resto dela entra tambem */
        static Spu2Evento resto[SPU2_MAX_EVENTOS];
        while (spu2_som_eventos(resto, SPU2_MAX_EVENTOS)) {}
    }
    printf("spu2: resumo dos eventos %08X\n", (unsigned)spu2_stats.hash);
    printf("spu2: volume maximo %04X, eventos por faixa de 0x800:", (unsigned)spu2_stats.vol_max);
    for (int k = 0; k < 8; k++) printf(" %u", (unsigned)spu2_stats.vol_hist[k]);
    printf("\n");
#endif
    js_v10_2_shutdown(&m);
    free(rom);
    /* Ultima linha: o medir_ps2.sh espera por ela para saber que a saida acabou. */
#ifdef RNRR_ESTAT_PPU
    { extern void js_ppu_estat_imprime(void); js_ppu_estat_imprime(); }
#endif
#ifdef RNRR_GS_PC
    { const GsInfo *gi = gs_info();
      printf("GS: %lu quadros, %u diferentes; por quadro: %.1f faixas, %.0f tiles, %.1f lotes; linhas GS %lu, software %lu\n",
             gi->quadros, gs_quadros_dif, gi->quadros ? (double)gi->faixas / gi->quadros : 0.0,
             gi->quadros ? (double)gi->tiles / gi->quadros : 0.0, gi->quadros ? (double)gi->lotes / gi->quadros : 0.0,
             gi->linhas_gs, gi->linhas_soft);
      printf("GS: linhas com OBJ por sprites %lu, linha a linha %lu; %lu celulas\n", gi->linhas_obj_gs, gi->linhas_obj_linha, gi->celulas);
      if (gs_quadros_dif) erro = 1; }
#endif
    printf("fim do bench: %s\n", erro ? "ERRO" : "OK");
    fflush(stdout);
#ifdef _EE
    fim_impresso = 1;
#endif
    return erro;
}

#ifdef _EE
/* No PS2 o bench nao volta: saindo do main o console vai ao navegador do sistema, sem a rede do
   PS2LINK, e o desligar_ps2.sh do kit so tem a captura para decidir; no navegador o primeiro "off"
   da ps2bot nao desligou (duas vezes em 03/12/2026: ele volta ao menu). Parado aqui, o ping segue
   e o medir_ps2.sh desliga pelo caminho do ping, que confere e repete. Tambem nas saidas antes do
   fim (argumento ruim, ROM que nao abriu): elas ganham a linha "fim do bench: ERRO", que o
   medir_ps2.sh espera (revisao 03/12/2026). */
int main(int argc, char **argv) {
    extern int SleepThread(void);
    int r = bench_main(argc, argv);
    if (!fim_impresso) printf("fim do bench: ERRO (saiu com %d antes do fim)\n", r);
    fflush(stdout);
    for (;;) SleepThread();
}
#endif
