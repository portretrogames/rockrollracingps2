/* perfil.h - PS2: contadores de tempo por parte do nucleo (so com -DRNRR_PERFIL).
 * No EE usa o registrador Count do COP0 (1 por ciclo do processador, 294,912 MHz);
 * no PC, clock_gettime em nanossegundos. As partes podem se aninhar (o som roda
 * dentro de um acesso do 65816): cada parte mede o proprio tempo inteiro, e o bench
 * desconta o aninhado ao mostrar. */
#ifndef RNRR_PERFIL_H
#define RNRR_PERFIL_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { PERFIL_DESENHO = 0, PERFIL_SOM, PERFIL_SOM_DSP, PERFIL_PLANO, PERFIL_CORPO, PERFIL_RELOGIO, PERFIL_PARTES };
extern uint64_t g_perfil[PERFIL_PARTES];   /* ciclos (EE) ou ns (PC) */
extern uint64_t g_perfil_vezes[PERFIL_PARTES];

#ifdef RNRR_PERFIL
static inline uint32_t perfil_agora(void) {
#ifdef _EE
    uint32_t c;
    __asm__ __volatile__("mfc0 %0, $9" : "=r"(c));
    return c;
#else
    extern uint32_t perfil_agora_pc(void);
    return perfil_agora_pc();
#endif
}
#define PERFIL_INICIO(var) uint32_t var = perfil_agora()
#define PERFIL_FIM(parte, var) do { g_perfil[parte] += (uint32_t)(perfil_agora() - (var)); g_perfil_vezes[parte]++; } while (0)
#else
#define PERFIL_INICIO(var) do { } while (0)
#define PERFIL_FIM(parte, var) do { } while (0)
#endif

#ifdef __cplusplus
}
#endif
#endif
