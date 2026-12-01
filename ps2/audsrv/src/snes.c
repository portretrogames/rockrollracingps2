/*
 * snes.c - mudanca do port Rock n' Roll Racing (Retrogames, v4a): as 8 vozes do SNES tocando nas
 * vozes de hardware do SPU2 (core 1, vozes 16 a 23), dentro do audsrv, que e o unico dono do
 * libsd. Codigo proprio do port (licenca do audsrv: LGPL-2, como o resto desta pasta).
 *
 * O EE manda (rpc_server.c):
 *  - SNES_LIGA: prepara as vozes (envelope de hardware fixo no maximo: o volume vem do EE);
 *  - SNES_ENVIO: amostras ADPCM para a RAM do SPU2 (DMA pelo canal das vozes);
 *  - SNES_EVENTOS: eventos com tempo (amostras de 32 kHz do DSP emulado) e o tempo do fim do passo.
 *
 * Sincronia: o tempo de um evento vira uma posicao no fluxo PCM que o audsrv ja toca (o mesmo
 * relogio que marca o ritmo do jogo no EE). Quando o lote chega, o fim do passo corresponde a
 * ultima amostra PCM que o EE acabou de escrever no anel; o evento com tempo t toca (fim - t)
 * amostras antes dela. O play_thread conta as amostras lidas do anel; uma thread de 1 ms aplica
 * os eventos cuja posicao ja comecou a tocar.
 *
 * Concorrencia (IOP, um processador, threads por prioridade): ticker 38 > play_thread 39 > RPC 40.
 * O ticker nao e interrompido pelas outras duas; o RPC nao interrompe as outras. Os pares de
 * variaveis que uma thread mais alta le no meio da escrita de uma mais baixa vao com as
 * interrupcoes suspensas (CpuSuspendIntr).
 */
#include <stdio.h>
#include <thbase.h>
#include <thsemap.h>
#include <intrman.h>
#include <libsd.h>
#include <sysclib.h>

#include "common.h"
#include "snes.h"
#include "spu.h"

#define VOZ0 16              /* vozes 16..23 do core 1 (as primeiras ficam para o ADPCM do audsrv) */
#define FILA 4096            /* eventos (potencia de 2) */

typedef struct { u32 pos; u8 tipo, voz; u16 valor; u32 extra; } evento_t;
static evento_t fila[FILA];
static volatile u32 fila_le, fila_escreve;

/* posicao do fluxo PCM (amostras de 32 kHz lidas do anel), mantida pelo play_thread */
static volatile u32 pos_lida;          /* total lido do anel */
static volatile u32 tocando_inicio;    /* primeira amostra do bloco que comecou a tocar */
static volatile u32 tocando_t0;        /* quando ele comecou (us) */
static u32 render_inicio_anterior;
static int render_pcm_anterior;        /* v4e: o bloco gerado tinha PCM (sem: falta de som, silencio) */
static volatile int tocando_pcm;   /* v4e: o bloco que toca tem PCM; sem, a posicao fica parada */
static volatile int ligado;
static int ticker_tid;

static u32 agora_us(void)
{
	iop_sys_clock_t c;
	u32 s, us;
	GetSystemTime(&c);
	SysClock2USec(&c, &s, &us);
	return s * 1000000u + us;
}

/* chamado pelo play_thread: antes de gerar um bloco (inicio = pos_lida) e depois de ler n amostras */
void snes_bloco_gerado(u32 lidas)
{
	pos_lida += lidas;
}
/* chamado pelo play_thread quando um bloco acabou e o gerado antes comecou a tocar */
void snes_bloco_comecou(u32 inicio_do_proximo, int tem_pcm)
{
	int estado;
	const u32 t = agora_us();
	CpuSuspendIntr(&estado);   /* o ticker le os tres */
	tocando_inicio = render_inicio_anterior;
	tocando_t0 = t;
	tocando_pcm = render_pcm_anterior;
	CpuResumeIntr(estado);
	render_inicio_anterior = inicio_do_proximo;
	render_pcm_anterior = tem_pcm;
}
u32 snes_pos_lida(void) { return pos_lida; }

static u32 pos_tocando(void)
{
	const u32 t = agora_us();
	int dt = (int)(t - tocando_t0);
	if (!tocando_pcm) return tocando_inicio;   /* v4e: bloco em silencio por falta de som: o fluxo nao anda */
	if (dt < 0) dt = 0;
	if (dt > 20000) dt = 20000;   /* no maximo ~2 blocos */
	return tocando_inicio + ((u32)dt * 32u) / 1000u;   /* 32 amostras por ms */
}

static void aplica(const evento_t *e)
{
	const int v = VOZ0 + (e->voz & 7);
	switch (e->tipo) {
	case SNES_EV_KON:
		sceSdSetParam(SD_CORE_1 | (v << 1) | SD_VPARAM_VOLL, 0);
		sceSdSetParam(SD_CORE_1 | (v << 1) | SD_VPARAM_VOLR, 0);
		sceSdSetAddr(SD_CORE_1 | (v << 1) | SD_VOICE_START, e->extra);
		sceSdSetSwitch(SD_CORE_1 | SD_SWITCH_KON, 1 << v);
		break;
	case SNES_EV_KOFF:
		sceSdSetParam(SD_CORE_1 | (v << 1) | SD_VPARAM_VOLL, 0);
		sceSdSetParam(SD_CORE_1 | (v << 1) | SD_VPARAM_VOLR, 0);
		sceSdSetSwitch(SD_CORE_1 | SD_SWITCH_KOFF, 1 << v);
		break;
	case SNES_EV_VOL:
		/* volume fixo do SPU2: 15 bits com sinal, bit 15 em 0 */
		sceSdSetParam(SD_CORE_1 | (v << 1) | SD_VPARAM_VOLL, e->valor & 0x7fff);
		sceSdSetParam(SD_CORE_1 | (v << 1) | SD_VPARAM_VOLR, e->extra & 0x7fff);
		break;
	case SNES_EV_PITCH:
		sceSdSetParam(SD_CORE_1 | (v << 1) | SD_VPARAM_PITCH, e->valor & 0x3fff);
		break;
	}
}

static void ticker(void *arg)
{
	(void)arg;
	while (1) {
		DelayThread(1000);
		if (!ligado) continue;
		{
			const u32 agora = pos_tocando();
			u32 fim = fila_le, i;
			while (fim != fila_escreve && (int)(fila[fim & (FILA - 1)].pos - agora) <= 0) fim++;
			for (i = fila_le; i != fim && ligado; i++) {
				const evento_t *e = &fila[i & (FILA - 1)];
				if (e->tipo == SNES_EV_KOFF) {
					/* KOFF e KON da mesma voz na mesma rajada: o SPU2 real engole o KON se o KOFF
					 * vier logo antes (precisa de ~2 amostras entre os dois). O KON reinicia a voz:
					 * basta zerar o volume e nao mandar o KOFF. */
					u32 j;
					int tem_kon = 0;
					for (j = i + 1; j != fim; j++) {
						const evento_t *f = &fila[j & (FILA - 1)];
						if (f->voz == e->voz && f->tipo == SNES_EV_KON) { tem_kon = 1; break; }
					}
					if (tem_kon) {
						const int v = VOZ0 + (e->voz & 7);
						sceSdSetParam(SD_CORE_1 | (v << 1) | SD_VPARAM_VOLL, 0);
						sceSdSetParam(SD_CORE_1 | (v << 1) | SD_VPARAM_VOLR, 0);
						continue;
					}
				}
				aplica(e);
			}
			__asm__ __volatile__("" ::: "memory");   /* revisao v4f: as leituras antes de liberar os lugares */
			if (ligado) fila_le = fim;
		}
	}
}

int snes_liga(void)
{
	int v;
	u32 mask = 0;
	ligado = 0;   /* revisao v4f: o ticker para antes de a fila ser zerada */
	fila_le = fila_escreve = 0;
	for (v = VOZ0; v < VOZ0 + 8; v++) {
		mask |= 1u << v;
		sceSdSetParam(SD_CORE_1 | (v << 1) | SD_VPARAM_VOLL, 0);
		sceSdSetParam(SD_CORE_1 | (v << 1) | SD_VPARAM_VOLR, 0);
		/* envelope de hardware: ataque instantaneo, sustenta no maximo, release rapido */
		sceSdSetParam(SD_CORE_1 | (v << 1) | SD_VPARAM_ADSR1, 0x000f);
		sceSdSetParam(SD_CORE_1 | (v << 1) | SD_VPARAM_ADSR2, 0x1fc0);
	}
	sceSdSetSwitch(SD_CORE_1 | SD_SWITCH_KOFF, mask);
	/* as vozes vao para a saida seca (sem o efeito) */
	sceSdSetSwitch(SD_CORE_1 | SD_SWITCH_VMIXL, sceSdGetSwitch(SD_CORE_1 | SD_SWITCH_VMIXL) | mask);
	sceSdSetSwitch(SD_CORE_1 | SD_SWITCH_VMIXR, sceSdGetSwitch(SD_CORE_1 | SD_SWITCH_VMIXR) | mask);
	sceSdSetSwitch(SD_CORE_1 | SD_SWITCH_VMIXEL, sceSdGetSwitch(SD_CORE_1 | SD_SWITCH_VMIXEL) & ~mask);
	sceSdSetSwitch(SD_CORE_1 | SD_SWITCH_VMIXER, sceSdGetSwitch(SD_CORE_1 | SD_SWITCH_VMIXER) & ~mask);
	if (!ticker_tid) ticker_tid = create_thread(ticker, 38, 0);
	ligado = 1;
	return ticker_tid > 0 ? 0 : -1;
}

int snes_para(void)
{
	int v;
	u32 mask = 0;
	ligado = 0;   /* primeiro: o ticker (mais alto) nao aplica mais nada */
	for (v = VOZ0; v < VOZ0 + 8; v++) {
		mask |= 1u << v;
		sceSdSetParam(SD_CORE_1 | (v << 1) | SD_VPARAM_VOLL, 0);
		sceSdSetParam(SD_CORE_1 | (v << 1) | SD_VPARAM_VOLR, 0);
	}
	sceSdSetSwitch(SD_CORE_1 | SD_SWITCH_KOFF, mask);
	fila_le = fila_escreve;
	return 0;
}

int snes_envio(u32 endereco, const void *dados, u32 bytes)
{
	/* a regiao das amostras do port (nucleo/v10_2_audio/spu2/spu2_som.h: 0x80000..0x1C0000). O
	 * modulo do IOP e carregado num endereco alinhado so em 16: o buffer do RPC (e os dados) tambem
	 * (o aligned(64) do rpc_buffer nao vale depois da relocacao; o DMA do SPU2 pede 16). */
	if (bytes == 0 || (bytes & 63) || (endereco & 63) || ((u32)dados & 15) ||
	    endereco < 0x80000 || endereco > 0x1C0000 || bytes > 0x1C0000 - endereco)
		return -1;
	if (sceSdVoiceTrans(0, SD_TRANS_WRITE | SD_TRANS_MODE_DMA, (u8 *)dados, (u32 *)endereco, bytes) < 0)
		return -2;
	sceSdVoiceTransStatus(0, 1);   /* espera o DMA acabar (o buffer do RPC e reusado) */
	return 0;
}

/* o EE acabou de escrever o som do passo no anel: o fim do passo e a ultima amostra escrita */
int snes_eventos(u32 fim, const snes_evento_ee *ev, int n)
{
	int i, postos = 0, estado;
	u32 lida, queued;
	CpuSuspendIntr(&estado);   /* o play_thread muda os dois juntos */
	lida = pos_lida;
	queued = (u32)audsrv_snes_queued();
	CpuResumeIntr(estado);
	for (i = 0; i < n; i++) {
		/* amostras antes do fim do passo (revisao v4f: evento depois do fim aceito, quando o anel
		 * recusou o fim do passo, vai para o fim do que entrou, e nao para o comeco da fila) */
		const int d = (int)(fim - ev[i].tempo);
		u32 atraso = d > 0 ? (u32)d : 0u;
		u32 pos = (atraso < queued) ? lida + queued - atraso : lida;
		evento_t *e;
		if (fila_escreve - fila_le >= FILA) break;   /* cheia: o resto fica de fora */
		e = &fila[fila_escreve & (FILA - 1)];
		e->pos = pos; e->tipo = ev[i].tipo; e->voz = ev[i].voz; e->valor = ev[i].valor; e->extra = ev[i].extra;
		__asm__ __volatile__("" ::: "memory");   /* revisao v4f: o evento inteiro antes do indice (o ticker tem prioridade maior) */
		fila_escreve++;
		postos++;
	}
	return postos;
}
