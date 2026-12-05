/* rede.c - liga a rede do PS2 (veja rede.h). */
#include "rede.h"

#include <kernel.h>
#include <netman.h>
#include <ps2ip.h>

static void acorda(s32 alarme, u16 tempo, void *comum) {
    (void)alarme; (void)tempo;
    iWakeupThread(*(int *)comum);
}

static void dorme_ms(int ms) {   /* SetAlarm conta em linhas (HSYNC): ~16 por ms no NTSC */
    int eu = GetThreadId();
    SetAlarm(ms * 16, acorda, &eu);
    SleepThread();
}

static int cabo_ok(void) {
    return NetManIoctl(NETMAN_NETIF_IOCTL_GET_LINK_STATUS, NULL, 0, NULL, 0) == NETMAN_NETIF_ETH_LINK_STATE_UP;
}

static int dhcp_ok(void) {
    t_ip_info i;
    if (ps2ip_getconfig("sm0", &i) < 0 || !i.dhcp_enabled) return 0;
    return i.dhcp_status == DHCP_STATE_BOUND;
}

static int espera(int (*pronto)(void), int segundos) {
    for (int t = 0; t < segundos * 4; t++) {
        if (pronto()) return 1;
        dorme_ms(250);
    }
    return pronto();
}

int rede_iniciar(RedeInfo *info, int espera_cabo_s, int espera_dhcp_s) {
    struct ip4_addr zero;
    t_ip_info i;

    if (NetManInit() != 0) return REDE_ERRO;
    ip4_addr_set_zero(&zero);
    if (ps2ipInit(&zero, &zero, &zero) != 0) return REDE_ERRO;
    if (ps2ip_getconfig("sm0", &i) < 0) return REDE_ERRO;
    i.dhcp_enabled = 1;
    if (ps2ip_setconfig(&i) < 0) return REDE_ERRO;

    if (!espera(cabo_ok, espera_cabo_s)) return REDE_SEM_CABO;
    if (!espera(dhcp_ok, espera_dhcp_s)) return REDE_SEM_DHCP;

    if (info && ps2ip_getconfig("sm0", &i) >= 0) {
        const ip_addr_t *d = dns_getserver(0);
        const struct ip4_addr *ip = (const struct ip4_addr *)&i.ipaddr, *nm = (const struct ip4_addr *)&i.netmask,
                              *gw = (const struct ip4_addr *)&i.gw;
        unsigned char *v[4] = { info->ip, info->mascara, info->gateway, info->dns };
        const struct ip4_addr *a[4] = { ip, nm, gw, (const struct ip4_addr *)d };
        for (int k = 0; k < 4; k++) {
            v[k][0] = ip4_addr1(a[k]); v[k][1] = ip4_addr2(a[k]);
            v[k][2] = ip4_addr3(a[k]); v[k][3] = ip4_addr4(a[k]);
        }
    }
    return REDE_OK;
}

const char *rede_erro_texto(int erro) {
    switch (erro) {
    case REDE_OK: return "rede ligada";
    case REDE_SEM_CABO: return "cabo de rede desconectado (ou adaptador ausente)";
    case REDE_SEM_DHCP: return "o roteador nao deu IP (DHCP)";
    default: return "falha ao ligar a rede";
    }
}

void rede_desligar(void) {
    ps2ipDeinit();
    NetManDeinit();
}
