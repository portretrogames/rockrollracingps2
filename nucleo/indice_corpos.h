/* indice_corpos.h - PS2: indice unico chave do contexto -> corpo gerado (modelo e
 * parametros), montado na compilacao por testes/gerar_indice_corpos.py a partir dos
 * blocos js_v10_2_compact_group_*.c da base (que fazem busca binaria cada um). */
#ifndef RNRR_INDICE_CORPOS_H
#define RNRR_INDICE_CORPOS_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct JSV10_2Corpo {
    uint32_t chave;      /* js_cpu_context_key */
    uint16_t modelo;     /* template_id de js_v10_2_compact_execute */
    uint32_t parametro;  /* posicao no vetor de parametros */
} JSV10_2Corpo;
/* Devolve 0 se a chave nao existe (o bloco devolveria JS_EXEC_NOT_MINE). */
const JSV10_2Corpo *jsv10_2_corpo(uint32_t chave, const uint32_t **parametros);
#ifdef __cplusplus
}
#endif
#endif
