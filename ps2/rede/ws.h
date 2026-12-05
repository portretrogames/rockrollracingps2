/* ws.h - cliente WebSocket mínimo para o PS2 (online do port).
 *
 * Só o necessário para falar com o servidor de repasse (PS2/servidor-online/repasse): conexão TCP
 * em HTTP simples (o PS2 não faz TLS), aperto de mão do RFC 6455, quadros de texto e binários
 * (o cliente sempre mascara), resposta ao ping e fechamento. TCP_NODELAY ligado: cada mensagem sai
 * na hora (os botões de um quadro não podem esperar o próximo).
 * Usa os sockets do lwIP do EE (libps2ip, via ps2ip.h / sys/socket.h).
 */
#ifndef RNRR_WS_H
#define RNRR_WS_H

#include <stdint.h>

enum { WS_BUF = 4096 };

typedef struct {
    int fd;
    int len;                 /* bytes guardados em buf (quadro ainda incompleto) */
    uint32_t semente;        /* para as máscaras */
    uint8_t buf[WS_BUF];
} WsConexao;

/* Tipos devolvidos por ws_receber */
enum { WS_NADA = 0, WS_TEXTO = 1, WS_BINARIO = 2, WS_FECHOU = -1 };

/* Resolve o host, conecta na porta e faz o aperto de mão no caminho (ex.: "/sala/ABCD").
   Devolve 0, ou -1 com a explicação em erro. */
int ws_conectar(WsConexao *c, const char *host, int porta, const char *caminho, char *erro, int nerro);

/* Envia uma mensagem binária ou de texto (até 1024 bytes). Devolve 0 ou -1. */
int ws_enviar(WsConexao *c, int binario, const void *dados, int n);

/* Espera até espera_ms (0 = só olha) por uma mensagem completa. Copia até max bytes em dst,
   põe o tamanho em *n e devolve WS_TEXTO/WS_BINARIO; WS_NADA se não chegou nada; WS_FECHOU se a
   conexão caiu ou fechou. Pings são respondidos aqui dentro. */
int ws_receber(WsConexao *c, uint8_t *dst, int max, int *n, int espera_ms);

void ws_fechar(WsConexao *c);

#endif
