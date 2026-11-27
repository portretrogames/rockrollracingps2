# fontes_nucleo.sh - lista de fontes e includes do nucleo (usado por compilar_bench_*.sh).
# Entrada: AQUI (pasta Codigo) e BASE (1 = runtime original da referencia, para comparar).
# Saida: R (referencia), RT (runtime usado), INC (includes) e FONTES_NUCLEO (fontes).
R="$AQUI/referencia/rnrr-recomp"
[ -d "$R/generated/current/v10_2" ] || { echo "Falta a base em $R (git clone da recompilacao de Junior-Jones)"; exit 1; }
if [ "${BASE:-0}" = 1 ]; then RT="$R/runtime"; else RT="$AQUI/nucleo"; fi
INC=(-I"$RT" -I"$RT/v10_2_audio" -I"$RT/v10_2_audio/smp" -I"$RT/v10_2_audio/dsp"
     -I"$R/generated/current/v10_2/smp" -I"$R/generated/current/v10_2/scpu"
     -I"$R/generated/current/v10_2/timing")
shopt -s nullglob
SMP=("$R"/generated/current/v10_2/smp/*.cpp)
SCPU=("$R"/generated/current/v10_2/scpu/*.c)
(( ${#SMP[@]} > 0 && ${#SCPU[@]} > 0 )) || { echo "Faltam os fontes gerados da base"; exit 1; }
FONTES_NUCLEO=("$RT/v05c_static_cpu.c" "$RT/v10_2_ppu.c" "$RT/v10_2_renderer.c"
        "$RT/v10_2_apu.cpp" "$RT/v10_2_audio/smp/smp.cpp"
        "$RT/v10_2_audio/dsp/project_static_dsp.c" "$RT/v10_2_audio/sc_static_apu.cpp"
        "$RT/v10_2_machine.c" "$R/generated/current/v10_2/timing/js_v10_2_timing.c"
        "${SMP[@]}" "${SCPU[@]}")
[ "${BASE:-0}" = 1 ] || FONTES_NUCLEO+=("$RT/perfil.c")
if [ "${BASE:-0}" = 1 ] && [[ "${OPT:-}" == *RNRR_PERFIL* ]]; then
  echo "BASE=1 nao tem o perfil (RNRR_PERFIL so existe no nucleo/)"; exit 1; fi
