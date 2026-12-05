/* rede.h - liga a rede do PS2 (cabo) para o online do port.
 *
 * Os módulos do IOP (ps2dev9, netman, smap) já devem estar carregados. Aqui: NETMAN do lado do EE,
 * a pilha TCP/IP do EE (lwIP, libps2ip), o pedido de IP ao roteador (DHCP) e a espera pelo cabo.
 * Base: samples/network/tcpip-dhcp do PS2SDK.
 */
#ifndef RNRR_REDE_H
#define RNRR_REDE_H

typedef struct {
    unsigned char ip[4], mascara[4], gateway[4], dns[4];
} RedeInfo;

enum { REDE_OK = 0, REDE_SEM_CABO = -1, REDE_SEM_DHCP = -2, REDE_ERRO = -3 };

/* Liga a rede e espera o cabo (até espera_cabo_s) e o IP do roteador (até espera_dhcp_s).
   Devolve REDE_OK e preenche info, ou um dos erros. */
int rede_iniciar(RedeInfo *info, int espera_cabo_s, int espera_dhcp_s);

/* Texto curto para a tela, para cada resultado de rede_iniciar. */
const char *rede_erro_texto(int erro);

void rede_desligar(void);

#endif
