/* corpos_unidade.c - PS2 v3p: os modelos de corpo do 65816 e as funcoes auxiliares numa
 * unidade de compilacao so.
 *
 * Cada instrucao do 65816 passa por js_v10_2_compact_execute (um switch pelo modelo) e o
 * modelo chama de 3 a 5 funcoes auxiliares do v05c_static_cpu.c (endereco, leitura ou
 * escrita, operacao, conferencia do sucessor). Em arquivos separados o compilador nao pode
 * por essas chamadas em linha. Aqui os dois arquivos entram juntos: o codigo e o mesmo
 * (o resultado tambem), so muda o que o GCC consegue juntar.
 * O testes/fontes_nucleo.sh usa esta unidade no lugar dos dois arquivos (fora do BASE=1;
 * -DRNRR_SEM_UNIDADE no OPT volta aos dois separados, para comparar).
 * Cuidado: os nomes static e as macros do v05c_static_cpu.c ficam visiveis no arquivo gerado
 * da base; use prefixo (js_) neles para nao colidir. O ganho do console vem de por em linha;
 * se a base crescer muito, conferir de novo contra o -DRNRR_SEM_UNIDADE (cache de 16 KB). */
#include "v05c_static_cpu.c"
#include "js_v10_2_compact_templates.c"
