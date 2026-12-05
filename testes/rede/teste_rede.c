/* teste_rede.c - etapa 1 do online: o PS2 liga a rede, entra numa sala do servidor de repasse e
 * mede o tempo de ida e volta das mensagens (60 por segundo, como os botões de cada quadro).
 *
 * Do outro lado fica o "espelho" no PC (PS2/servidor-online/repasse/espelho.py), que devolve cada
 * mensagem e recebe o resultado no fim. Dois testes seguidos:
 *   LAN: direto no ZimaOS (192.168.18.50:8790), sala BANCLAN;
 *   NET: pelo Cloudflare (jogo.retrogamesbr.com.br:80), sala BANCNET.
 * O resultado aparece na tela e vai para o espelho (mensagem que começa com 'R').
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <kernel.h>
#include <iopcontrol.h>
#include <iopheap.h>
#include <loadfile.h>
#include <sifrpc.h>
#include <sbv_patches.h>
#include <debug.h>
#include <timer.h>

#include "../../ps2/rede/rede.h"
#include "../../ps2/rede/ws.h"

extern unsigned char DEV9_irx[];   extern unsigned int size_DEV9_irx;
extern unsigned char NETMAN_irx[]; extern unsigned int size_NETMAN_irx;
extern unsigned char SMAP_irx[];   extern unsigned int size_SMAP_irx;

enum { N_MSG = 600 };
static WsConexao con;
static uint32_t rtt_us[N_MSG];

static uint64_t agora_us(void) {
    u32 s, us;
    TimerBusClock2USec(GetTimerSystemTime(), &s, &us);
    return (uint64_t)s * 1000000u + us;
}

static int cmp(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

static void teste(const char *nome, const char *host, int porta, const char *sala) {
    char erro[128], caminho[32];
    uint8_t m[256];
    int n;
    snprintf(caminho, sizeof(caminho), "/sala/%s", sala);
    scr_printf("\n[%s] %s:%d%s\n", nome, host, porta, caminho);
    uint64_t t0 = agora_us();
    if (ws_conectar(&con, host, porta, caminho, erro, sizeof(erro)) != 0) {
        scr_printf("  ERRO: %s\n", erro);
        return;
    }
    scr_printf("  conectou em %u ms\n", (unsigned)((agora_us() - t0) / 1000));

    /* espera o espelho (até 20 s) */
    int comecou = 0;
    for (int i = 0; i < 40 && !comecou; i++) {
        int t = ws_receber(&con, m, sizeof(m) - 1, &n, 500);
        if (t == WS_FECHOU) { scr_printf("  ERRO: conexao caiu esperando o outro\n"); ws_fechar(&con); return; }
        if (t == WS_TEXTO) {
            m[n] = 0;
            scr_printf("  servidor: %s\n", (char *)m);
            if (!strncmp((char *)m, "COMECOU", 7)) comecou = 1;
        }
    }
    if (!comecou) { scr_printf("  ERRO: o espelho do PC nao entrou na sala\n"); ws_fechar(&con); return; }

    memset(rtt_us, 0, sizeof(rtt_us));
    int recebidas = 0, caiu = 0;
    uint64_t inicio = agora_us();
    for (int i = 0; i < N_MSG && !caiu; i++) {
        uint8_t p[13];
        uint64_t t = agora_us();
        p[0] = 'P';
        memcpy(p + 1, &i, 4);
        memcpy(p + 5, &t, 8);
        if (ws_enviar(&con, 1, p, sizeof(p)) != 0) { caiu = 1; break; }
        uint64_t proximo = inicio + (uint64_t)(i + 1) * 16667u;
        for (;;) {
            int64_t falta = (int64_t)(proximo - agora_us());
            int tipo = ws_receber(&con, m, sizeof(m), &n, falta > 0 ? (int)(falta / 1000) : 0);
            if (tipo == WS_FECHOU) { caiu = 1; break; }
            if (tipo == WS_BINARIO && n == 13 && m[0] == 'P') {
                int seq; uint64_t ts;
                memcpy(&seq, m + 1, 4); memcpy(&ts, m + 5, 8);
                if (seq >= 0 && seq < N_MSG) { rtt_us[seq] = (uint32_t)(agora_us() - ts); recebidas++; }
                continue;
            }
            if (tipo == WS_NADA && agora_us() >= proximo) break;
        }
    }
    /* recolhe as que ainda estão a caminho (até 2 s) */
    uint64_t limite = agora_us() + 2000000u;
    while (!caiu && recebidas < N_MSG && agora_us() < limite) {
        int tipo = ws_receber(&con, m, sizeof(m), &n, 100);
        if (tipo == WS_FECHOU) { caiu = 1; break; }
        if (tipo == WS_BINARIO && n == 13 && m[0] == 'P') {
            int seq; uint64_t ts;
            memcpy(&seq, m + 1, 4); memcpy(&ts, m + 5, 8);
            if (seq >= 0 && seq < N_MSG) { rtt_us[seq] = (uint32_t)(agora_us() - ts); recebidas++; }
        }
    }

    static uint32_t ord[N_MSG];
    int k = 0;
    for (int i = 0; i < N_MSG; i++) if (rtt_us[i]) ord[k++] = rtt_us[i];
    char res[200];
    if (k) {
        qsort(ord, k, sizeof(ord[0]), cmp);
        snprintf(res, sizeof(res), "R%s: %d/%d voltaram | ida e volta ms: mediana %.1f, 95%% %.1f, pior %.1f%s",
                 nome, k, N_MSG, ord[k / 2] / 1000.0, ord[k * 95 / 100] / 1000.0, ord[k - 1] / 1000.0,
                 caiu ? " | CAIU" : "");
    } else {
        snprintf(res, sizeof(res), "R%s: nenhuma mensagem voltou%s", nome, caiu ? " | CAIU" : "");
    }
    scr_printf("  %s\n", res + 1);
    if (!caiu) ws_enviar(&con, 1, res, strlen(res));
    ws_fechar(&con);
}

int main(int argc, char *argv[]) {
    (void)argc; (void)argv;
    sceSifInitRpc(0);
    while (!SifIopReset("", 0)) {}
    while (!SifIopSync()) {}
    sceSifInitRpc(0);
    SifLoadFileInit();
    SifInitIopHeap();
    sbv_patch_enable_lmb();
    int r1 = SifExecModuleBuffer(DEV9_irx, size_DEV9_irx, 0, NULL, NULL);
    int r2 = SifExecModuleBuffer(NETMAN_irx, size_NETMAN_irx, 0, NULL, NULL);
    int r3 = SifExecModuleBuffer(SMAP_irx, size_SMAP_irx, 0, NULL, NULL);

    init_scr();
    scr_printf("RETROGAMES | TESTE DE REDE DO ONLINE (etapa 1)\n");
    scr_printf("modulos: dev9 %d netman %d smap %d\n", r1, r2, r3);

    RedeInfo info;
    uint64_t t0 = agora_us();
    int r = rede_iniciar(&info, 10, 20);
    if (r != REDE_OK) {
        scr_printf("ERRO: %s\n", rede_erro_texto(r));
        SleepThread();
    }
    scr_printf("IP %d.%d.%d.%d  GW %d.%d.%d.%d  DNS %d.%d.%d.%d  (%u ms)\n",
               info.ip[0], info.ip[1], info.ip[2], info.ip[3], info.gateway[0], info.gateway[1], info.gateway[2],
               info.gateway[3], info.dns[0], info.dns[1], info.dns[2], info.dns[3],
               (unsigned)((agora_us() - t0) / 1000));

    teste("LAN", "192.168.18.50", 8790, "BANCLAN");
    teste("NET", "jogo.retrogamesbr.com.br", 80, "BANCNET");

    scr_printf("\nFIM DO TESTE\n");
    SleepThread();
    return 0;
}
