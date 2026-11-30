/* snes.h - mudanca do port RNRR (v4a): vozes do SNES no SPU2 (veja snes.c). */
#ifndef RNRR_AUDSRV_SNES_H
#define RNRR_AUDSRV_SNES_H
#include <types.h>

/* comandos RPC novos (rpc_server.c); os do audsrv original vao ate ~0x20 */
#define AUDSRV_SNES_LIGA    0x200
#define AUDSRV_SNES_PARA    0x201
#define AUDSRV_SNES_ENVIO   0x202   /* data[0] endereco, data[1] bytes, dados a partir do byte 64 */
#define AUDSRV_SNES_EVENTOS 0x203   /* data[0] fim, data[1] n, eventos a partir do byte 16 */

/* os mesmos valores de nucleo/v10_2_audio/spu2/spu2_som.h */
#define SNES_EV_KON   1
#define SNES_EV_KOFF  2
#define SNES_EV_VOL   3
#define SNES_EV_PITCH 4

/* o mesmo layout de Spu2Evento (12 bytes) */
typedef struct { u32 tempo; u8 tipo, voz; u16 valor; u32 extra; } snes_evento_ee;

int snes_liga(void);
int snes_para(void);
int snes_envio(u32 endereco, const void *dados, u32 bytes);
int snes_eventos(u32 fim, const snes_evento_ee *ev, int n);
void snes_bloco_gerado(u32 lidas);
void snes_bloco_comecou(u32 inicio_do_proximo, int tem_pcm);   /* v4e: tem_pcm = 0 num bloco em silencio por falta de som */
int audsrv_snes_faltas(void);   /* v4e: blocos em silencio por falta de som desde a partida */
u32 snes_pos_lida(void);
int audsrv_snes_queued(void);   /* audsrv.c: amostras de 32 kHz no anel ainda nao lidas */
#endif
