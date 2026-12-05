/* ws.c - cliente WebSocket mínimo para o PS2 (veja ws.h). */
#include "ws.h"

#include <stdio.h>
#include <string.h>
#ifdef _EE
#include <ps2ip.h>
#include <netdb.h>
#include <timer.h>
#define semente_inicial() ((uint32_t)GetTimerSystemTime())
#else   /* PC (testes: o outro jogador no PC) */
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#define closesocket close
static uint32_t semente_inicial(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_nsec ^ (t.tv_sec * 2654435761u));
}
#endif

static uint32_t aleatorio(WsConexao *c) {   /* xorshift32; só para a máscara e a chave */
    uint32_t x = c->semente;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return c->semente = x;
}

static void base64(const uint8_t *in, int n, char *out) {
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int i, o = 0;
    for (i = 0; i + 2 < n; i += 3) {
        uint32_t v = ((uint32_t)in[i] << 16) | (in[i + 1] << 8) | in[i + 2];
        out[o++] = t[v >> 18]; out[o++] = t[(v >> 12) & 63]; out[o++] = t[(v >> 6) & 63]; out[o++] = t[v & 63];
    }
    if (n - i == 1) {
        uint32_t v = (uint32_t)in[i] << 16;
        out[o++] = t[v >> 18]; out[o++] = t[(v >> 12) & 63]; out[o++] = '='; out[o++] = '=';
    } else if (n - i == 2) {
        uint32_t v = ((uint32_t)in[i] << 16) | (in[i + 1] << 8);
        out[o++] = t[v >> 18]; out[o++] = t[(v >> 12) & 63]; out[o++] = t[(v >> 6) & 63]; out[o++] = '=';
    }
    out[o] = 0;
}

static int envia_tudo(int fd, const void *p, int n) {
    const uint8_t *b = p;
    while (n > 0) {
        int r = send(fd, b, n, 0);
        if (r <= 0) return -1;
        b += r; n -= r;
    }
    return 0;
}

/* Espera dados no socket por até ms milissegundos. 1 = tem dados, 0 = tempo esgotado, -1 = erro. */
static int espera_dados(int fd, int ms) {
    fd_set l;
    struct timeval tv;
    FD_ZERO(&l); FD_SET(fd, &l);
    tv.tv_sec = ms / 1000; tv.tv_usec = (ms % 1000) * 1000;
    int r = select(fd + 1, &l, NULL, NULL, &tv);
    return r < 0 ? -1 : r > 0;
}

int ws_conectar(WsConexao *c, const char *host, int porta, const char *caminho, char *erro, int nerro) {
    memset(c, 0, sizeof(*c));
    c->fd = -1;
    c->semente = semente_inicial() | 1u;

    struct hostent *h = gethostbyname(host);
    if (!h || !h->h_addr_list || !h->h_addr_list[0]) { snprintf(erro, nerro, "DNS: nao achei %s", host); return -1; }
    struct sockaddr_in end;
    memset(&end, 0, sizeof(end));
    end.sin_family = AF_INET;
    end.sin_port = htons(porta);
    memcpy(&end.sin_addr, h->h_addr_list[0], 4);

    c->fd = socket(AF_INET, SOCK_STREAM, 0);
    if (c->fd < 0) { snprintf(erro, nerro, "socket falhou"); return -1; }
    if (connect(c->fd, (struct sockaddr *)&end, sizeof(end)) < 0) {
        snprintf(erro, nerro, "nao conectou em %s:%d", host, porta); ws_fechar(c); return -1;
    }
    int um = 1;
    setsockopt(c->fd, IPPROTO_TCP, TCP_NODELAY, &um, sizeof(um));

    uint8_t chave[16];
    char chave64[32], pedido[512];
    for (int i = 0; i < 16; i++) chave[i] = (uint8_t)aleatorio(c);
    base64(chave, 16, chave64);
    int n = snprintf(pedido, sizeof(pedido),
                     "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                     "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\nUser-Agent: RetrogamesPS2\r\n\r\n",
                     caminho, host, chave64);
    if (envia_tudo(c->fd, pedido, n) < 0) { snprintf(erro, nerro, "envio do pedido falhou"); ws_fechar(c); return -1; }

    /* Lê a resposta até o fim dos cabeçalhos; o que vier depois já é do primeiro quadro. */
    int lido = 0;
    char *fim = NULL;
    while (!fim) {
        if (lido >= WS_BUF - 1 || espera_dados(c->fd, 10000) <= 0) {
            snprintf(erro, nerro, "servidor nao respondeu ao aperto de mao"); ws_fechar(c); return -1;
        }
        int r = recv(c->fd, c->buf + lido, WS_BUF - 1 - lido, 0);
        if (r <= 0) { snprintf(erro, nerro, "conexao caiu no aperto de mao"); ws_fechar(c); return -1; }
        lido += r;
        c->buf[lido] = 0;
        fim = strstr((char *)c->buf, "\r\n\r\n");
    }
    if (strncmp((char *)c->buf, "HTTP/1.1 101", 12) != 0) {
        char linha[64];
        int k = 0;
        while (k < 63 && c->buf[k] && c->buf[k] != '\r') { linha[k] = c->buf[k]; k++; }
        linha[k] = 0;
        snprintf(erro, nerro, "recusado: %s", linha); ws_fechar(c); return -1;
    }
    int cab = (int)(fim + 4 - (char *)c->buf);
    c->len = lido - cab;
    memmove(c->buf, c->buf + cab, c->len);
    return 0;
}

static int envia_quadro(WsConexao *c, int opcode, const void *dados, int n) {
    uint8_t q[8 + 1024];
    if (n < 0 || n > 1024) return -1;
    int k = 0;
    q[k++] = 0x80 | opcode;
    if (n < 126) q[k++] = 0x80 | n;
    else { q[k++] = 0x80 | 126; q[k++] = n >> 8; q[k++] = n & 255; }
    uint32_t m = aleatorio(c);
    uint8_t mask[4] = { m >> 24, m >> 16, m >> 8, m };
    memcpy(q + k, mask, 4); k += 4;
    const uint8_t *d = dados;
    for (int i = 0; i < n; i++) q[k + i] = d[i] ^ mask[i & 3];
    return envia_tudo(c->fd, q, k + n);
}

int ws_enviar(WsConexao *c, int binario, const void *dados, int n) {
    if (c->fd < 0) return -1;
    return envia_quadro(c, binario ? 0x2 : 0x1, dados, n);
}

/* Tenta tirar um quadro inteiro do buffer. Devolve o tipo, ou WS_NADA se ainda falta chegar. */
static int tira_quadro(WsConexao *c, uint8_t *dst, int max, int *n) {
    for (;;) {
        if (c->len < 2) return WS_NADA;
        int op = c->buf[0] & 0x0F, k = 2;
        uint32_t tam = c->buf[1] & 0x7F;
        int mascarado = c->buf[1] & 0x80;
        if (tam == 126) { if (c->len < 4) return WS_NADA; tam = (c->buf[2] << 8) | c->buf[3]; k = 4; }
        else if (tam == 127) return WS_FECHOU;            /* o servidor nunca manda isso: protocolo errado */
        if (mascarado) k += 4;                            /* servidor não deveria mascarar; aceita mesmo assim */
        if (tam > WS_BUF - 16) return WS_FECHOU;
        if (c->len < k + (int)tam) return WS_NADA;
        uint8_t *p = c->buf + k;
        if (mascarado) for (uint32_t i = 0; i < tam; i++) p[i] ^= c->buf[k - 4 + (i & 3)];
        int tipo = WS_NADA;
        if (op == 0x1 || op == 0x2) {
            int copia = (int)tam < max ? (int)tam : max;
            memcpy(dst, p, copia);
            *n = copia;
            tipo = op == 0x1 ? WS_TEXTO : WS_BINARIO;
        } else if (op == 0x9) {
            envia_quadro(c, 0xA, p, tam);                 /* ping -> pong com o mesmo conteúdo */
        } else if (op == 0x8) {
            return WS_FECHOU;
        }
        c->len -= k + tam;
        memmove(c->buf, c->buf + k + tam, c->len);
        if (tipo != WS_NADA) return tipo;
    }
}

int ws_receber(WsConexao *c, uint8_t *dst, int max, int *n, int espera_ms) {
    if (c->fd < 0) return WS_FECHOU;
    int t = tira_quadro(c, dst, max, n);
    if (t != WS_NADA) return t;
    for (;;) {
        int e = espera_dados(c->fd, espera_ms);
        if (e < 0) return WS_FECHOU;
        if (e == 0) return WS_NADA;
        if (c->len >= WS_BUF) return WS_FECHOU;
        int r = recv(c->fd, c->buf + c->len, WS_BUF - c->len, 0);
        if (r <= 0) return WS_FECHOU;
        c->len += r;
        t = tira_quadro(c, dst, max, n);
        if (t != WS_NADA) return t;
        espera_ms = 0;                                    /* já esperou: só junta o que estiver lá */
    }
}

void ws_fechar(WsConexao *c) {
    if (c->fd >= 0) {
        uint8_t q[6] = { 0x88, 0x80, 0, 0, 0, 0 };
        send(c->fd, q, 6, 0);
        closesocket(c->fd);
    }
    c->fd = -1;
}
