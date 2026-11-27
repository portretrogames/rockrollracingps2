/* perfil.c - PS2: contadores do perfil (veja perfil.h). Existem sempre (sao zero sem
 * -DRNRR_PERFIL) para o bench poder ler sem depender da opcao. */
#include "perfil.h"
uint64_t g_perfil[PERFIL_PARTES];
uint64_t g_perfil_vezes[PERFIL_PARTES];
#ifdef RNRR_PERFIL_MODELO
uint32_t g_perfil_modelo[65536];
#endif
#if defined(RNRR_PERFIL) && !defined(_EE)
#include <time.h>
uint32_t perfil_agora_pc(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)((uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec);
}
#endif
#ifdef RNRR_CONTA_LENTOS
unsigned long g_lentos[8];
#endif
