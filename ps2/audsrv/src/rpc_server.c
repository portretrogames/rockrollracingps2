/*
# _____     ___ ____     ___ ____
#  ____|   |    ____|   |        | |____|
# |     ___|   |____ ___|    ____| |    \    PS2DEV Open Source Project.
#-----------------------------------------------------------------------
# Copyright 2005, ps2dev - http://www.ps2dev.org
# Licenced under GNU Library General Public License version 2
*/

/**
 * @file
 * audsrv iop rpc server.
 */

#include <stdio.h>
#include <thbase.h>
#include <thsemap.h>
#include <loadcore.h>
#include <sysmem.h>
#include <intrman.h>
#include <sifcmd.h>

#include <audsrv.h>
#include "audsrv_internal.h"
#include "common.h"
#include "rpc_client.h"
#include "debug_printf.h"
#include "snes.h"   /* mudanca do port RNRR (v4a) */

/* rpc server variables */
/** buffer for RPC DMA */
static int rpc_buffer[18000/4] __attribute__((__aligned__(64)));   /* RNRR v4a: 64 para o DMA das amostras */
/** RPC thread variables */
static SifRpcDataQueue_t qd;
/** RPC thread variables */
static SifRpcServerData_t sd0;


/** RPC command handler.
 * @param func     command (one of AUDSRV_x)
 * @param data     pointer to data array
 * @param size     size of data array (in bytes)
 * @returns value depends on function invoked
 *
 * This is a single rpc handler, it unpacks the data array and calls
 * local functions.
 */
static void *rpc_command(int func, unsigned *data, int size)
{
	int ret;


	/* DPRINTF("rpc command %d\n", func); */
	switch(func)
	{
		case AUDSRV_INIT:
		ret = audsrv_init();
		initialize_rpc_client();
		break;

		case AUDSRV_FORMAT_OK:
		ret = audsrv_format_ok(data[0], data[1], data[2]);
		break;

		case AUDSRV_SET_FORMAT:
		ret = audsrv_set_format(data[0], data[1], data[2]);
		break;

		case AUDSRV_WAIT_AUDIO:
		ret = audsrv_wait_audio(data[0]);
		break;

		case AUDSRV_PLAY_AUDIO:
		ret = audsrv_play_audio((const char *)&data[1], data[0]);
		break;

		case AUDSRV_STOP_AUDIO:
		ret = audsrv_stop_audio();
		break;

		case AUDSRV_SET_VOLUME:
		ret = audsrv_set_volume(data[0]);
		break;

		case AUDSRV_QUIT:
		ret = audsrv_quit();
		break;

		case AUDSRV_PLAY_CD:
		ret = audsrv_play_cd(data[0]);
		break;

		case AUDSRV_STOP_CD:
		ret = audsrv_stop_cd();
		break;

		case AUDSRV_GET_CDPOS:
		ret = audsrv_get_cdpos();
		break;

		case AUDSRV_GET_TRACKPOS:
		ret = audsrv_get_trackpos();
		break;

		case AUDSRV_SET_THRESHOLD:
		ret = audsrv_set_threshold(data[0]);
		break;

		case AUDSRV_GET_NUMTRACKS:
		ret = audsrv_get_numtracks();
		break;

		case AUDSRV_GET_TRACKOFFSET:
		ret = audsrv_get_track_offset(data[0]);
		break;

		case AUDSRV_PLAY_SECTORS:
		ret = audsrv_cd_play_sectors(data[0], data[1]);
		break;

		case AUDSRV_GET_CD_STATUS:
		ret = audsrv_get_cd_status();
		break;

		case AUDSRV_GET_CD_TYPE:
		ret = audsrv_get_cd_type();
		break;

		case AUDSRV_PAUSE_CD:
		ret = audsrv_cd_pause();
		break;

		case AUDSRV_RESUME_CD:
		ret = audsrv_cd_resume();
		break;

		case AUDSRV_INIT_ADPCM:
		ret = audsrv_adpcm_init();
		break;

		case AUDSRV_LOAD_ADPCM:
		return audsrv_load_adpcm((u32*)data[0], data[1], data[2]);

		case AUDSRV_PLAY_ADPCM:
		ret = audsrv_ch_play_adpcm(data[0], data[1]);
		break;

		case AUDSRV_IS_ADPCM_PLAYING:
		ret = audsrv_is_adpcm_playing(data[0], data[1]);
		break;

		case AUDSRV_FREE_ADPCM:
		ret = free_sample(data[0]);
		break;

		case AUDSRV_SET_ADPCM_VOL:
		ret = audsrv_adpcm_set_volume(data[0], data[1], data[2]);
		break;

		case AUDSRV_AVAILABLE:
		ret = audsrv_available();
		break;

		case AUDSRV_QUEUED:
		ret = audsrv_queued();
		break;

		/* RNRR v4a: vozes do SNES no SPU2 (snes.c) */
		case AUDSRV_SNES_LIGA:
		ret = snes_liga();
		break;

		case AUDSRV_SNES_PARA:
		ret = snes_para();
		break;

		case AUDSRV_SNES_ENVIO:
		/* o pacote tem de trazer os bytes que diz ter */
		ret = (size >= 64 && data[1] <= sizeof(rpc_buffer) - 64 && (u32)size >= 64 + data[1])
		      ? snes_envio(data[0], (const u8 *)data + 64, data[1]) : -1;
		break;

		case AUDSRV_SNES_EVENTOS:
		ret = (size >= 16 && data[1] <= (sizeof(rpc_buffer) - 16) / sizeof(snes_evento_ee) &&
		       (u32)size >= 16 + data[1] * sizeof(snes_evento_ee))
		      ? snes_eventos(data[0], (const snes_evento_ee *)(data + 4), (int)data[1]) : -1;
		data[1] = audsrv_snes_faltas();       /* RNRR v4e: faltas de som (log da bancada) */
		data[2] = audsrv_snes_queued();       /* RNRR v4e: nivel real do anel (amostras), para o ritmo do EE */
		break;

		default:
		ret = -1;
		break;
	}

	data[0] = ret;
	return data;
}

/** RPC listener thread
 * @param arg   not used

 * This is the main RPC thread. Nothing fancy here.
 */
static void rpc_server_thread(void *arg)
{
	(void)arg;

	sceSifInitRpc(0);

	DPRINTF("creating rpc server\n");

	sceSifSetRpcQueue(&qd, GetThreadId());
	sceSifRegisterRpc(&sd0, AUDSRV_IRX, (void *)rpc_command, rpc_buffer, NULL, NULL, &qd);
	sceSifRpcLoop(&qd);
}

int initialize_rpc_thread()
{
	int rpc_tid = create_thread(rpc_server_thread, 40, 0);
	DPRINTF("rpc server thread 0x%x started\n", rpc_tid);
	return (rpc_tid > 0);
}
