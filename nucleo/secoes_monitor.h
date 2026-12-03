/* secoes_monitor.h - as secoes do monitor do kit (KIT_MARCA) no port, num lugar so
 * (desembaracar G, 03/12/2026). Antes os numeros estavam no ps2/main.c (KIT_MARCA e KIT_MON_NOME),
 * no nucleo/quadro.c e quadro_rotinas.inc (Q_MON) e no testes/analisar_monitor.py (lista de nomes),
 * sem nada ligando os tres. O testes/analisar_monitor.py le os nomes deste arquivo.
 * Fica no nucleo/ porque o nucleo e a camada de baixo (o ps2/ inclui o nucleo, nao o contrario).
 * Mudar um numero muda o significado das colunas secaoN_ms dos CSV antigos do rgmon. */
#ifndef RNRR_SECOES_MONITOR_H
#define RNRR_SECOES_MONITOR_H

/* X(numero, constante, nome no rgmon) */
#define RNRR_SECOES(X)                  \
    X(0, SEC_RESTO, "resto")            \
    X(1, SEC_65816, "65816")            \
    X(2, SEC_PPU_GS, "PPU>GS")          \
    X(3, SEC_SOM, "som")                \
    X(4, SEC_ESPERA, "espera")          \
    X(5, SEC_APRESENTA, "apresenta")    \
    X(6, SEC_AUDSRV, "audsrv")          \
    X(7, SEC_CAMADA, "camada")

#define RNRR_SECAO_ENUM_(n, c, s) c = n,
enum { RNRR_SECOES(RNRR_SECAO_ENUM_) };
#undef RNRR_SECAO_ENUM_

#endif
