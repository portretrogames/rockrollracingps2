/* sinc.c - etapa 2 do online: os dois lados rodam o jogo inteiro (ps2/jogo.c, sem desenhar) e trocam
 * só os botões pelo servidor de repasse; cada quadro só roda quando os botões dos dois chegaram.
 * A cada 60 quadros cada lado manda um resumo (CRC32) da memória do jogo (WRAM, 128 KB); se os
 * resumos diferirem, os dois jogos divergiram.
 *
 * O mesmo arquivo compila para o PC (o "outro jogador") e para o PS2 (testes/rede/compilar_sinc.sh).
 *   PC:  sinc <rom.sfc> <host> <porta> <sala> <quadros> <semente> [atraso]
 *   PS2: lê host:rom.sfc ANTES de reiniciar o IOP (o host: do PS2LINK some depois); host, porta, sala,
 *        quadros e semente fixos abaixo (o teste da bancada).
 * Botões de cada lado: sequência pseudoaleatória da semente (START de tempos em tempos, para sair do
 * título e entrar nos menus; direcional e botões trocando a cada meio segundo).
 *
 * Mensagens (binárias):  'B' quadro(u32) botoes(u16)  |  'H' quadro(u32) crc(u32)  |
 *                        'F' quadros(u32) divergencias(u32)   — números em little-endian.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../ps2/jogo.h"
#include "../../ps2/rede/ws.h"

#ifdef _EE
#include <kernel.h>
#include <iopcontrol.h>
#include <iopheap.h>
#include <loadfile.h>
#include <sifrpc.h>
#include <sbv_patches.h>
#include <debug.h>
#include <timer.h>
#include "../../ps2/rede/rede.h"
extern unsigned char DEV9_irx[];   extern unsigned int size_DEV9_irx;
extern unsigned char NETMAN_irx[]; extern unsigned int size_NETMAN_irx;
extern unsigned char SMAP_irx[];   extern unsigned int size_SMAP_irx;
#define SAIDA scr_printf
static uint64_t agora_us(void) {
    u32 s, us;
    TimerBusClock2USec(GetTimerSystemTime(), &s, &us);
    return (uint64_t)s * 1000000u + us;
}
#else
#include <time.h>
#define SAIDA printf
static uint64_t agora_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}
#endif

enum { ANEL = 512, MAX_HASH = 4096 };

static WsConexao con;
static uint16_t meus[ANEL], dele[ANEL];
static uint8_t tem_dele[ANEL];
static uint32_t hash_meu[MAX_HASH], hash_dele[MAX_HASH];
static uint8_t tem_hash_meu[MAX_HASH], tem_hash_dele[MAX_HASH];
static uint8_t *g_wram;
static uint32_t tab[256];

static void pega_wram(uint8_t *w) { g_wram = w; }

static uint32_t crc32(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    while (n--) c = tab[(c ^ *p++) & 0xFFu] ^ (c >> 8);
    return ~c;
}

static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static uint32_t get32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

/* Botões do lado "semente" no quadro q: os mesmos para quem gera e (pela rede) para o outro. */
static uint16_t botoes(uint32_t semente, uint32_t q) {
    if (q % 180u >= 150u && q % 180u < 156u) return 0x0008;          /* START por 6 quadros a cada 3 s */
    uint32_t x = semente * 2654435761u ^ (q / 30u) * 40503u;            /* troca a cada meio segundo */
    x ^= x >> 13; x *= 0x5bd1e995u; x ^= x >> 15;
    return (uint16_t)(x & 0x0FF3u);                                     /* sem START/SELECT no resto */
}

static int divergiu_em = -1;
static unsigned divergencias, hashes_conferidos;

static void confere(uint32_t i) {
    if (i < MAX_HASH && tem_hash_meu[i] && tem_hash_dele[i]) {
        hashes_conferidos++;
        if (hash_meu[i] != hash_dele[i]) {
            divergencias++;
            if (divergiu_em < 0) divergiu_em = (int)(i * 60u + 59u);
        }
        tem_hash_meu[i] = tem_hash_dele[i] = 0;
    }
}

static int fim_dele;

/* Processa uma mensagem que chegou. */
static void chegou(const uint8_t *m, int n) {
    if (n == 7 && m[0] == 'B') {
        uint32_t q = get32(m + 1);
        dele[q % ANEL] = (uint16_t)(m[5] | (m[6] << 8));
        tem_dele[q % ANEL] = 1;
    } else if (n == 9 && m[0] == 'H') {
        uint32_t i = get32(m + 1) / 60u;
        if (i < MAX_HASH) { hash_dele[i] = get32(m + 5); tem_hash_dele[i] = 1; confere(i); }
    } else if (n == 9 && m[0] == 'F') {
        fim_dele = 1;
    }
}

static int envia_botoes(uint32_t q, uint16_t b) {
    uint8_t m[7] = { 'B' };
    put32(m + 1, q); m[5] = b; m[6] = b >> 8;
    return ws_enviar(&con, 1, m, 7);
}

/* Roda o teste. Devolve 0 se terminou sem divergir. */
static int roda(const uint8_t *rom, const char *host, int porta, const char *sala, unsigned quadros,
                uint32_t semente, unsigned atraso, char *res, int nres) {
    char erro[128], caminho[40];
    uint8_t m[512];
    int n;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
        tab[i] = c;
    }
    if (!rnrr_jogo_inicia(rom)) { snprintf(res, nres, "o nucleo recusou a ROM"); return 1; }
    rnrr_jogo_antes_quadro(pega_wram);

    snprintf(caminho, sizeof(caminho), "/sala/%s", sala);
    if (ws_conectar(&con, host, porta, caminho, erro, sizeof(erro)) != 0) { snprintf(res, nres, "%s", erro); return 1; }
    int jogador = 0;
    for (int i = 0; i < 600 && !jogador; i++) {                       /* espera o outro até 5 min */
        int t = ws_receber(&con, m, sizeof(m) - 1, &n, 500);
        if (t == WS_FECHOU) { snprintf(res, nres, "caiu esperando o outro"); return 1; }
        if (t == WS_TEXTO) { m[n] = 0; if (!strncmp((char *)m, "COMECOU ", 8)) jogador = m[8] - '0'; }
    }
    if (jogador != 1 && jogador != 2) { snprintf(res, nres, "o outro nao entrou"); ws_fechar(&con); return 1; }
    SAIDA("sou o jogador %d; atraso %u quadros; %u quadros\n", jogador, atraso, quadros);

    for (unsigned q = 0; q < atraso; q++) { meus[q % ANEL] = 0; envia_botoes(q, 0); }

    uint64_t inicio = agora_us(), espera_total = 0, pior_espera = 0;
    unsigned quadros_esperando = 0, lentos = 0;
    uint64_t nucleo_total = 0, nucleo_pior = 0, crc_pior = 0;
    int16_t som[2 * RNRR_MAX_AMOSTRAS];
    for (unsigned q = 0; q < quadros; q++) {
        unsigned qa = q + atraso;
        meus[qa % ANEL] = botoes(semente, qa);
        if (envia_botoes(qa, meus[qa % ANEL]) != 0) { snprintf(res, nres, "caiu no quadro %u (envio)", q); return 1; }

        /* espera os botões do outro para o quadro q */
        uint64_t t0 = agora_us();
        while (!tem_dele[q % ANEL]) {
            int t = ws_receber(&con, m, sizeof(m), &n, 1000);
            if (t == WS_FECHOU) { snprintf(res, nres, "caiu no quadro %u", q); return 1; }
            if (t == WS_BINARIO) chegou(m, n);
            if (agora_us() - t0 > 10000000u) { snprintf(res, nres, "10 s sem os botoes do quadro %u", q); return 1; }
        }
        uint64_t esperou = agora_us() - t0;
        if (esperou > 1000) { quadros_esperando++; espera_total += esperou; }
        if (esperou > pior_espera) pior_espera = esperou;
        /* recolhe o que mais tiver chegado, sem esperar */
        while (ws_receber(&con, m, sizeof(m), &n, 0) == WS_BINARIO) chegou(m, n);

        uint16_t p_meu = meus[q % ANEL], p_dele = dele[q % ANEL];
        tem_dele[q % ANEL] = 0;
        const char *e = NULL;
        int amostras;
        uint64_t tn = agora_us();
        if (!rnrr_jogo_quadro(jogador == 1 ? p_meu : p_dele, jogador == 1 ? p_dele : p_meu, NULL, 0, som,
                              RNRR_MAX_AMOSTRAS, &amostras, &e)) {
            snprintf(res, nres, "o jogo parou no quadro %u: %s", q, e ? e : "?"); return 1;
        }
        tn = agora_us() - tn;
        nucleo_total += tn;
        if (tn > nucleo_pior) nucleo_pior = tn;
        if (tn > 16639u) lentos++;
#ifndef _EE
        {   /* teste do próprio teste: SINC_ESTRAGA=q muda um byte da WRAM só deste lado nesse quadro */
            static long estraga = -2;
            if (estraga == -2) { const char *e = getenv("SINC_ESTRAGA"); estraga = e ? atol(e) : -1; }
            if (estraga == (long)q && g_wram) g_wram[0x100] ^= 0x5A;
        }
#endif
        if (q % 60u == 59u && g_wram) {
            uint64_t tc = agora_us();
            uint32_t i = q / 60u, h = crc32(g_wram, 128u * 1024u);
            tc = agora_us() - tc;
            if (tc > crc_pior) crc_pior = tc;
            uint8_t hm[9] = { 'H' };
            put32(hm + 1, q); put32(hm + 5, h);
            ws_enviar(&con, 1, hm, 9);
            if (i < MAX_HASH) { hash_meu[i] = h; tem_hash_meu[i] = 1; confere(i); }
        }
        /* ritmo de 60 quadros por segundo, como no jogo de verdade */
        uint64_t alvo = inicio + (uint64_t)(q + 1) * 16639u;   /* 60,0988 Hz do SNES NTSC */
        while (agora_us() < alvo) {
            int64_t falta = (int64_t)(alvo - agora_us());
            if (ws_receber(&con, m, sizeof(m), &n, (int)(falta / 1000)) == WS_BINARIO) chegou(m, n);
        }
    }
    /* avisa o fim e espera o do outro (até 5 s), para conferir os últimos resumos */
    uint8_t fm[9] = { 'F' };
    put32(fm + 1, quadros); put32(fm + 5, divergencias);
    ws_enviar(&con, 1, fm, 9);
    for (uint64_t lim = agora_us() + 5000000u; !fim_dele && agora_us() < lim;) {
        int t = ws_receber(&con, m, sizeof(m), &n, 200);
        if (t == WS_FECHOU) break;
        if (t == WS_BINARIO) chegou(m, n);
    }
    ws_fechar(&con);
    double seg = (agora_us() - inicio) / 1e6;
    snprintf(res, nres, "%u quadros em %.1f s | resumos conferidos %u, divergencias %u | esperou o outro em %u quadros "
             "(total %.0f ms, pior %.1f ms)",
             quadros, seg, hashes_conferidos, divergencias,
             quadros_esperando, espera_total / 1000.0, pior_espera / 1000.0);
    {
        size_t k = strlen(res);
        snprintf(res + k, nres - k, " | jogo por quadro: media %.1f ms, pior %.1f ms, %u acima de 16,6 ms | resumo %.1f ms",
                 quadros ? nucleo_total / 1000.0 / quadros : 0.0, nucleo_pior / 1000.0, lentos, crc_pior / 1000.0);
    }
    if (divergiu_em >= 0) {
        size_t k = strlen(res);
        snprintf(res + k, nres - k, " | DIVERGIU no quadro %d", divergiu_em);
    }
    return divergencias ? 2 : 0;
}

#ifdef _EE
int main(void) {
    static uint8_t rom[RNRR_ROM_BYTES];
    char res[400];
    unsigned atraso = 3, quadros = 3600;
    sceSifInitRpc(0);
    init_scr();
    scr_printf("RETROGAMES | TESTE DE SINCRONIA DO ONLINE (etapa 2)\n");
    scr_printf("lendo host:rom.sfc...\n");
    FILE *f = fopen("host:rom.sfc", "rb");      /* antes de reiniciar o IOP */
    size_t lido = 0;
    if (f) {
        size_t r;
        while (lido < sizeof(rom) && (r = fread(rom + lido, 1, 65536, f)) > 0) lido += r;
        fclose(f);
    }
    {   /* opcional: host:sinc.txt com "atraso quadros" */
        FILE *c = fopen("host:sinc.txt", "r");
        if (c) { unsigned a, b; if (fscanf(c, "%u %u", &a, &b) == 2 && a < 60 && b) { atraso = a; quadros = b; } fclose(c); }
    }
    scr_printf("ROM: %u bytes; atraso %u, %u quadros; reiniciando o IOP...\n", (unsigned)lido, atraso, quadros);
    while (!SifIopReset("", 0)) {}
    while (!SifIopSync()) {}
    sceSifInitRpc(0);
    SifLoadFileInit();
    SifInitIopHeap();
    sbv_patch_enable_lmb();
    int r1 = SifExecModuleBuffer(DEV9_irx, size_DEV9_irx, 0, NULL, NULL);
    int r2 = SifExecModuleBuffer(NETMAN_irx, size_NETMAN_irx, 0, NULL, NULL);
    int r3 = SifExecModuleBuffer(SMAP_irx, size_SMAP_irx, 0, NULL, NULL);
    scr_printf("modulos: %d %d %d\n", r1, r2, r3);
    if (lido != RNRR_ROM_BYTES) { scr_printf("ERRO: nao li host:rom.sfc (%u bytes)\n", (unsigned)lido); SleepThread(); }
    RedeInfo info;
    int r = rede_iniciar(&info, 10, 20);
    if (r != REDE_OK) { scr_printf("ERRO: %s\n", rede_erro_texto(r)); SleepThread(); }
    scr_printf("IP %d.%d.%d.%d\n", info.ip[0], info.ip[1], info.ip[2], info.ip[3]);
    int x = roda(rom, "jogo.retrogamesbr.com.br", 80, "SINC", quadros, 1111, atraso, res, sizeof(res));
    scr_printf("%s: %s\n", x == 0 ? "OK" : x == 2 ? "DIVERGIU" : "ERRO", res);
    /* o resultado também vai para o outro lado, por uma sala só de aviso */
    char erro[64];
    if (ws_conectar(&con, "jogo.retrogamesbr.com.br", 80, "/sala/SINCRES", erro, sizeof(erro)) == 0) {
        uint8_t m[64]; int n;
        for (int i = 0; i < 20; i++) if (ws_receber(&con, m, sizeof(m), &n, 250) == WS_TEXTO && n >= 7 && !memcmp(m, "COMECOU", 7)) break;
        char msg[420];
        snprintf(msg, sizeof(msg), "RPS2 %s: %s", x == 0 ? "OK" : x == 2 ? "DIVERGIU" : "ERRO", res);
        ws_enviar(&con, 1, msg, strlen(msg));
        ws_fechar(&con);
    }
    scr_printf("FIM\n");
    SleepThread();
    return 0;
}
#else
int main(int argc, char **argv) {
    if (argc < 7) {
        fprintf(stderr, "uso: %s rom.sfc host porta sala quadros semente [atraso]\n", argv[0]);
        return 2;
    }
    static uint8_t rom[RNRR_ROM_BYTES + 1];
    FILE *f = fopen(argv[1], "rb");
    if (!f || fread(rom, 1, sizeof(rom), f) != RNRR_ROM_BYTES) { fprintf(stderr, "ROM invalida\n"); return 2; }
    fclose(f);
    char res[400];
    int x = roda(rom, argv[2], atoi(argv[3]), argv[4], (uint32_t)strtoul(argv[5], NULL, 10),
                 (uint32_t)strtoul(argv[6], NULL, 10), argc > 7 ? (uint32_t)atoi(argv[7]) : 3, res, sizeof(res));
    printf("%s: %s\n", x == 0 ? "OK" : x == 2 ? "DIVERGIU" : "ERRO", res);
    return x;
}
#endif
