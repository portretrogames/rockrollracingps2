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

enum { PERFIL_DESENHO = 0, PERFIL_SOM, PERFIL_SOM_DSP, PERFIL_PLANO, PERFIL_CORPO, PERFIL_RELOGIO, PERFIL_PASSO, PERFIL_PREFETCH,
       /* modo quadro (v3o): tempo dos lacos em C e quanto do som rodou dentro de cada parte */
       PERFIL_ROTINAS_C, PERFIL_SOM_CORPO, PERFIL_SOM_EVENTOS, PERFIL_SOM_ROTINAS,
       /* DSP por amostra (v3q): a amostra inteira (vozes, eco e o resto) e, dentro dela, o eco com a mistura */
       PERFIL_DSP_AMOSTRA, PERFIL_DSP_ECO,
       PERFIL_LACO_CPU,   /* v4k: o laco do 65816 (quadro_cpu.inc) */
       PERFIL_PARTES };
extern uint64_t g_perfil[PERFIL_PARTES];   /* ciclos (EE) ou ns (PC) */
extern uint64_t g_perfil_vezes[PERFIL_PARTES];
#ifdef RNRR_PERFIL_MODELO
extern uint32_t g_perfil_modelo[65536];   /* execucoes por modelo de corpo do 65816 (modo quadro) */
#endif

#if defined(RNRR_PERFIL_INSTR) && defined(RNRR_PERFIL_DCACHE)
#error "RNRR_PERFIL_INSTR e RNRR_PERFIL_DCACHE medem coisas diferentes: escolha um"
#endif
/* RNRR_PERFIL_DCACHE (v3z): no bench, OPT="-O3 -DRNRR_QUADRO -DRNRR_PERFIL -DRNRR_PERFIL_DCACHE
 * -DRNRR_CONTADORES -DEVENTO0=6 -DEVENTO1=6" (o bench liga o PCR1). No port as mesmas em OPT (o
 * nucleo) e PS2_OPT="-DRNRR_PERF_LOG -DRNRR_CONTADORES_PORT" (a camada do PS2 liga o PCR1). */
#ifdef RNRR_PERFIL
static inline uint32_t perfil_agora(void) {
#if defined(_EE) && defined(RNRR_PERFIL_INSTR)
#if !defined(RNRR_CONTADORES) || !defined(EVENTO0) || EVENTO0 != 12
#error "RNRR_PERFIL_INSTR precisa de -DRNRR_CONTADORES -DEVENTO0=12 (PCR0 em instrucoes)"
#endif
    uint32_t c;   /* PCR0: o bench liga o contador em "instrucoes completadas" */
    __asm__ __volatile__("mfpc %0, 0" : "=r"(c));
    return c;
#elif defined(_EE) && defined(RNRR_PERFIL_DCACHE)
#if !defined(RNRR_CONTADORES) || !defined(EVENTO1) || EVENTO1 != 6
#error "RNRR_PERFIL_DCACHE precisa de -DRNRR_CONTADORES -DEVENTO1=6 (PCR1 em faltas de cache de dados)"
#endif
    uint32_t c;   /* v3z: PCR1 em "faltas de cache de dados" (o perfil por parte em faltas) */
    __asm__ __volatile__("mfpc %0, 1" : "=r"(c));
    return c;
#elif defined(_EE)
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
