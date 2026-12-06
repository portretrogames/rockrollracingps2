/* som_spu2.c - v4a: leva ao IOP (ps2/audsrv/src/snes.c) as amostras e os eventos das vozes do SNES
 * que tocam no SPU2 (nucleo/v10_2_audio/spu2/spu2_som.c). Uma chamada RPC por passo do jogo, depois
 * do som do passo ir para o audsrv: o IOP converte o tempo dos eventos na posicao do fluxo PCM. */
#include <kernel.h>
#include <sifrpc.h>
#include <string.h>
#include <stdio.h>
#include "log.h"
#include "som_spu2.h"
#include "v10_2_audio/spu2/spu2_som.h"

#define AUDSRV_IRX 0x870884e
#define SNES_LIGA 0x200
#define SNES_PARA 0x201
#define SNES_ENVIO 0x202
#define SNES_EVENTOS 0x203
#define BUF_BYTES 17920u                  /* cabe no buffer do RPC do IOP (18000) */
#define ENVIO_MAX (BUF_BYTES - 64u)       /* dados por ENVIO (multiplo de 64) */
#define EVENTOS_MAX ((BUF_BYTES - 16u) / sizeof(Spu2Evento))

static SifRpcClientData_t g_cliente __attribute__((aligned(64)));
static uint8_t g_buf[BUF_BYTES] __attribute__((aligned(64)));
static uint32_t g_ret[16] __attribute__((aligned(64)));
static int g_ok;
unsigned som_spu2_faltas, som_spu2_fila;   /* v4e (som_spu2.h) */
int som_spu2_fila_nova;
static Spu2Evento g_ev[SPU2_MAX_EVENTOS];
static Spu2Envio g_env[64];

static int chama(int funcao, unsigned bytes) {
    bytes = (bytes + 15u) & ~15u;
    if (SifCallRpc(&g_cliente, funcao, 0, g_buf, (int)bytes, g_ret, 16, NULL, NULL) < 0) return -1;
    return (int)g_ret[0];
}

int som_spu2_liga(void) {
    int tentativas = 0;
    memset(&g_cliente, 0, sizeof(g_cliente));
    while (SifBindRpc(&g_cliente, AUDSRV_IRX, 0) < 0 || g_cliente.server == NULL) {
        if (++tentativas > 100) { LOG("RNRR spu2: audsrv sem resposta\n"); return -1; }
        nopdelay();
    }
    g_ok = chama(SNES_LIGA, 16) == 0;
    spu2_som_ativa(g_ok);   /* sem o IOP as vozes ficam no DSP do EE */
    LOG("RNRR spu2: %s\n", g_ok ? "vozes do SNES no SPU2" : "o audsrv nao ligou as vozes do SNES");
    return g_ok ? 0 : -1;
}

void som_spu2_para(void) {
    if (g_ok) chama(SNES_PARA, 16);
}

/* kit 0.21 (revisao): na captura do tema o jogo roda sem som; as vozes ficam no DSP do EE (cujo som e
   descartado) para a fila de eventos do SPU2 nao encher com as vinhetas e a musica do titulo. Depois, as
   notas novas voltam ao SPU2; as que ja tocavam seguem no EE ate acabar. */
void som_spu2_captura(int capturando) {
    spu2_som_ativa(capturando ? 0 : g_ok);
}

/* uma chamada falhou: daqui em diante as vozes ficam no EE (as que tocam no SPU2 param) */
static void desliga_por_erro(const char *o_que) {
    LOG("RNRR spu2: %s falhou; as vozes voltam ao DSP do EE\n", o_que);
    spu2_som_ativa(0);
    som_spu2_para();
    g_ok = 0;
}

void som_spu2_passo(unsigned nao_aceitas) {
    unsigned n, i;
    /* sem o IOP (sem som): so esvazia as filas */
    if (!g_ok) {
        while (spu2_som_envios(g_env, 64)) {}
        while (spu2_som_eventos(g_ev, SPU2_MAX_EVENTOS)) {}
        return;
    }
    while ((n = spu2_som_envios(g_env, 64)) != 0) {
        for (i = 0; i < n; i++) {
            uint32_t feito = 0;
            while (feito < g_env[i].bytes) {
                uint32_t k = g_env[i].bytes - feito;
                if (k > ENVIO_MAX) k = ENVIO_MAX;
                ((uint32_t *)g_buf)[0] = g_env[i].endereco + feito;
                ((uint32_t *)g_buf)[1] = k;
                memcpy(g_buf + 64, g_env[i].dados + feito, k);
                const int r = chama(SNES_ENVIO, 64u + k);
                if (r != 0) { LOG("RNRR spu2: envio %08lx (%lu bytes) devolveu %d\n", (unsigned long)(g_env[i].endereco + feito), (unsigned long)k, r); desliga_por_erro("o envio de amostra"); return; }
                feito += k;
            }
        }
    }
    {
        /* o fim do passo e a ultima amostra que o audsrv aceitou (as nao aceitas nao vao tocar) */
        const uint32_t fim = spu2_som_agora() - nao_aceitas;
        const unsigned total = spu2_som_eventos(g_ev, SPU2_MAX_EVENTOS);   /* tudo, em ordem de tempo */
        for (unsigned feitos = 0; feitos < total; feitos += n) {
            n = total - feitos;
            if (n > EVENTOS_MAX) n = (unsigned)EVENTOS_MAX;
            ((uint32_t *)g_buf)[0] = fim;
            ((uint32_t *)g_buf)[1] = n;
            memcpy(g_buf + 16, g_ev + feitos, n * sizeof(Spu2Evento));
            if (chama(SNES_EVENTOS, 16u + n * (unsigned)sizeof(Spu2Evento)) != (int)n) { desliga_por_erro("o envio de eventos"); return; }
            som_spu2_faltas = g_ret[1];
            som_spu2_fila = g_ret[2]; som_spu2_fila_nova = 1;
        }
    }
}
