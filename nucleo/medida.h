/* medida.h - PS2 (v4b): medida leve por parte, so com -DRNRR_MEDE_PARTES (port, com
 * RNRR_PERF_LOG). Usa o Count do COP0 (294,912 MHz) so na entrada e na saida de cada parte,
 * para saber, sem o perfil completo (que distorce os numeros):
 *   - quanto o 65816 passa nas rotinas que falam com o processador de som (80:FC4F voz do
 *     locutor, 80:FC94 silencio do locutor, 80:F9F6 comando de som, 80:FA38 carga do
 *     programa/amostras), contando o SPC700 que roda dentro delas e sem os eventos do quadro;
 *   - quanto todo o som (SPC700 + DSP) custa por passo;
 *   - como o desenho no EE se divide (linha, OBJ da linha, copia dos OBJ, faixas/tiles, fim).
 * ps2/main.c mostra e zera junto com a linha "RNRR perf". */
#ifndef RNRR_MEDIDA_H
#define RNRR_MEDIDA_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#ifdef RNRR_MEDE_PARTES
#ifndef _EE
#error "RNRR_MEDE_PARTES so existe no PS2 (Count do EE)"
#endif
enum { MED_FC4F = 0, MED_FC94, MED_F9F6, MED_FA38,   /* rotinas do 65816 (ordem usada em quadro.c) */
       MED_SOM, MED_SOM_NAS_ROTINAS,                 /* todo o SPC700+DSP; e so o que rodou dentro delas */
       MED_LINHA, MED_OBJ_LINHA, MED_OBJ_COPIA,      /* desenho: gancho da linha; OBJ da linha; copia CT32 */
       MED_PENDENTES, MED_FIM_QUADRO,                /* faixas/tiles para o GS; fim do quadro (OBJ ao GS) */
       MED_SPC, MED_DSP, MED_DRENO,                  /* som: SPC700 (sem o DSP aninhado, com os temporizadores), DSP,
                                                      entrega das amostras; com RNRR_DSP_EXATO o DSP anda dentro
                                                      do SPC700 e conta nele (o port nao usa) */
       MED_DSP_CURTA, MED_DSP_INTEIRA, MED_DSP_ECO,  /* v4h: dentro do DSP: vozes no SPU2/mudas, vozes inteiras, eco e mistura */
       MED_DSP_LOTE, MED_DSP_CTX,                   /* v4j: o lote inteiro (vezes = lotes) e o estado global por amostra */
       MED_GIF_ESPERA,                              /* v4l: o EE esperando o canal do GIF (envio do desenho ao GS) */
       MED_N };
extern uint32_t g_medida[MED_N];
extern uint32_t g_medida_vezes[MED_N];
extern int g_medida_rotina;   /* rotina do 65816 em andamento (MED_FC4F..MED_FA38) ou -1 */
static inline uint32_t med_agora(void) {
    uint32_t c;
    __asm__ __volatile__("mfc0 %0, $9" : "=r"(c));
    return c;
}
#define MED_INI(v) const uint32_t v = med_agora()
#define MED_FIM(i, v) do { g_medida[i] += med_agora() - (v); g_medida_vezes[i]++; } while (0)
#else
#define MED_INI(v) do { } while (0)
#define MED_FIM(i, v) do { } while (0)
#endif

#ifdef __cplusplus
}
#endif
#endif
