/* Log da camada do PS2 (mensagens "RNRR: ..." no PS2LINK/ps2client).
   O testes/compilar_port_ps2.sh gera sempre as duas versoes:
   - RNRR.ELF: sem log (a do pacote). LOG() vira nada: o compilador tira a chamada e os
     textos, mas os argumentos continuam conferidos (sem avisos de variavel sem uso).
   - RNRR_LOG.ELF: -DRNRR_COM_LOG, com o log e as ferramentas de teste (medidor de
     desempenho L2+R2+Triangulo e troca GS/EE L2+R2+L1).
   A tela de erro (scr_printf) aparece nas duas. */
#ifndef RNRR_LOG_H
#define RNRR_LOG_H
#include <stdio.h>
#ifdef RNRR_COM_LOG
#define LOG(...) printf(__VA_ARGS__)
#else
#define LOG(...) do { if (0) printf(__VA_ARGS__); } while (0)
#endif
#endif
