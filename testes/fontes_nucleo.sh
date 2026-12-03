# fontes_nucleo.sh - lista de fontes e includes do nucleo (usado por compilar_bench_*.sh e compilar_port_ps2.sh).
# Entrada: AQUI (pasta Codigo) e BASE (1 = runtime original da referencia, para comparar).
# Saida: R (referencia), RT (runtime usado), INC (includes) e FONTES_NUCLEO (fontes).
# ambiente_ps2: o ambiente do ps2dev para os scripts que compilam para o PS2 (desembaracar I,
# 03/12/2026; antes o mesmo export estava no compilar_bench_ps2.sh e no compilar_port_ps2.sh).
ambiente_ps2() {
  export PS2DEV="${PS2DEV:-$HOME/ps2dev/ps2dev}" PS2SDK="${PS2SDK:-$HOME/ps2dev/ps2dev/ps2sdk}"
  export PATH="$PS2DEV/bin:$PS2DEV/ee/bin:$PS2DEV/iop/bin:$PATH"
}
R="$AQUI/referencia/rnrr-recomp"
[ -d "$R/generated/current/v10_2" ] || { echo "Falta a base em $R (git clone da recompilacao de Junior-Jones)"; exit 1; }
if [ "${BASE:-0}" = 1 ]; then RT="$R/runtime"; else RT="$AQUI/nucleo"; fi
INC=(-I"$RT" -I"$RT/v10_2_audio" -I"$RT/v10_2_audio/smp" -I"$RT/v10_2_audio/dsp"
     -I"$R/generated/current/v10_2/smp" -I"$R/generated/current/v10_2/scpu"
     -I"$R/generated/current/v10_2/timing")
shopt -s nullglob
SMP=("$R"/generated/current/v10_2/smp/*.cpp)
SMP_ARQ=("${SMP[@]}")
# PS2: no nucleo o SPC700 usa o interpretador por opcode; os corpos por endereco so
# entram com BASE=1 ou -DRNRR_SMP_POR_PC.
if [ "${BASE:-0}" != 1 ] && [[ "${OPT:-}" != *RNRR_SMP_POR_PC* ]]; then SMP_ARQ=(); fi
SCPU=("$R"/generated/current/v10_2/scpu/*.c)
(( ${#SMP[@]} > 0 && ${#SCPU[@]} > 0 )) || { echo "Faltam os fontes gerados da base"; exit 1; }
FONTES_NUCLEO=("$RT/v05c_static_cpu.c" "$RT/v10_2_ppu.c" "$RT/v10_2_renderer.c"
        "$RT/v10_2_apu.cpp" "$RT/v10_2_audio/smp/smp.cpp"
        "$RT/v10_2_audio/dsp/project_static_dsp.c" "$RT/v10_2_audio/sc_static_apu.cpp"
        "$RT/v10_2_machine.c" "$R/generated/current/v10_2/timing/js_v10_2_timing.c"
        "${SMP_ARQ[@]}" "${SCPU[@]}")
if [ "${BASE:-0}" != 1 ]; then
  # indice unico dos corpos gerados (build/gerado, fora do git), refeito se a base mudar
  IDX="$AQUI/build/gerado/indice_corpos.c"
  if [ ! -f "$IDX" ] || [ -n "$(find "$R/generated/current/v10_2/scpu" -newer "$IDX" -name '*.c' | head -1)" ] \
     || [ "$AQUI/testes/gerar_indice_corpos.py" -nt "$IDX" ]; then
    python3 "$AQUI/testes/gerar_indice_corpos.py" "$R/generated/current/v10_2/scpu" "$IDX" >/dev/null \
      || { echo "ERRO ao gerar $IDX"; exit 1; }
  fi
  SMPOP="$AQUI/build/gerado/smp_por_opcode.inc"
  if [ ! -f "$SMPOP" ] || [ ! -f "$AQUI/build/gerado/smp_laco.inc" ] || [ "$SMPOP" -nt "$AQUI/build/gerado/smp_laco.inc" ] || [ -n "$(find "$R/generated/current/v10_2/smp" -newer "$SMPOP" -name '*.cpp' | head -1)" ] \
     || [ "$AQUI/testes/gerar_smp_por_opcode.py" -nt "$SMPOP" ] \
     || [ "$RT/v10_2_audio/smp/sc_smp_aot_lookup.inc" -nt "$SMPOP" ]; then
    python3 "$AQUI/testes/gerar_smp_por_opcode.py" "$R/generated/current/v10_2/smp" \
      "$RT/v10_2_audio/smp/sc_smp_aot_lookup.inc" "$SMPOP" >/dev/null \
      || { echo "ERRO ao gerar $SMPOP"; exit 1; }
  fi
  C65="$AQUI/build/gerado/cpu65816.inc"
  if [ ! -f "$C65" ] || [ "$AQUI/testes/gerar_cpu65816.py" -nt "$C65" ]; then
    mkdir -p "$AQUI/build/gerado"
    python3 "$AQUI/testes/gerar_cpu65816.py" "$C65" >/dev/null || { echo "ERRO ao gerar $C65"; exit 1; }
  fi
  ENC="$AQUI/build/gerado/encadeado.inc"
  if [[ "${OPT:-}" == *RNRR_ENCADEADO* ]] && { [ ! -f "$ENC" ] || [ -n "$(find "$R/generated/current/v10_2/scpu" "$R/generated/current/v10_2/timing" -newer "$ENC" -name '*.c' | head -1)" ] \
     || [ "$AQUI/testes/gerar_encadeado.py" -nt "$ENC" ] || [ "$AQUI/testes/gerar_indice_corpos.py" -nt "$ENC" ]; }; then
    python3 "$AQUI/testes/gerar_encadeado.py" "$R/generated/current/v10_2/scpu" \
      "$R/generated/current/v10_2/timing/js_v10_2_timing.c" "$ENC" >/dev/null \
      || { echo "ERRO ao gerar $ENC"; exit 1; }
  fi
  # v4m: textos e letras da traducao PT-BR (ptbr/textos_ptbr.py -> build/gerado/ptbr_dados.h)
  PTD="$AQUI/build/gerado/ptbr_dados.h"
  if [ ! -f "$PTD" ] || [ "$AQUI/ptbr/textos_ptbr.py" -nt "$PTD" ]; then
    mkdir -p "$AQUI/build/gerado"
    python3 "$AQUI/ptbr/textos_ptbr.py" --c "$PTD" || { echo "ERRO ao gerar $PTD"; exit 1; }
    touch "$PTD"
  fi
  INC+=(-I"$AQUI/build/gerado" -I"$AQUI/gs")
  FONTES_NUCLEO+=("$RT/perfil.c" "$IDX" "$RT/quadro.c" "$RT/ptbr.c" "$RT/quadro_dma.c" "$AQUI/gs/desenho_gs.c"
                 "$RT/v10_2_audio/dsp/dsp_rapido.c"
                 "$RT/v10_2_audio/spu2/spu2_som.c" "$RT/v10_2_audio/spu2/brr_adpcm.c")
  # v3p: modelos de corpo e auxiliares numa unidade so (nucleo/corpos_unidade.c), para o
  # compilador por as chamadas em linha; -DRNRR_SEM_UNIDADE no OPT volta aos dois separados
  if [[ "${OPT:-}" != *RNRR_SEM_UNIDADE* ]]; then
    TMPL="$R/generated/current/v10_2/scpu/js_v10_2_compact_templates.c"
    NOVAS=()
    for f in "${FONTES_NUCLEO[@]}"; do
      [ "$f" = "$RT/v05c_static_cpu.c" ] || [ "$f" = "$TMPL" ] || NOVAS+=("$f")
    done
    (( ${#FONTES_NUCLEO[@]} - ${#NOVAS[@]} == 2 )) || { echo "ERRO: fontes_nucleo.sh nao achou v05c_static_cpu.c e o arquivo de modelos para a unidade"; exit 1; }
    FONTES_NUCLEO=("${NOVAS[@]}" "$RT/corpos_unidade.c")
  fi
  # rasterizador de teste do desenho pelo GS (so no PC)
  if [[ "${OPT:-}" == *RNRR_GS_PC* ]]; then FONTES_NUCLEO+=("$AQUI/gs/gs_pc.c"); fi
fi
if [ "${BASE:-0}" = 1 ] && [[ "${OPT:-}" == *RNRR_PERFIL* ]]; then
  echo "BASE=1 nao tem o perfil (RNRR_PERFIL so existe no nucleo/)"; exit 1; fi
