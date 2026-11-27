#!/bin/bash
# Compila o bench_pc.c + o nucleo estatico (referencia/rnrr-recomp) para o EE do PS2.
# Saida: build/bench_ps2/bench.elf. Rodar na bancada (veja o LEIA-PRIMEIRO):
#   cp "../ROM/Rock N' Roll Racing (USA).sfc" build/bench_ps2/rom.sfc   (so no PC, nunca no git)
#   ps2run build/bench_ps2/bench.elf host:rom.sfc 60 > saida.txt &
# Variaveis: OPT (padrao -O2), JOBS (padrao nproc).
set -euo pipefail
shopt -s nullglob
AQUI="$(cd "$(dirname "$0")/.." && pwd)"
R="$AQUI/referencia/rnrr-recomp"
SAI="$AQUI/build/bench_ps2"
[ -d "$R/runtime" ] || { echo "Falta a base em $R (git clone da recompilacao de Junior-Jones)"; exit 1; }
export PS2DEV="${PS2DEV:-$HOME/ps2dev/ps2dev}" PS2SDK="${PS2SDK:-$HOME/ps2dev/ps2dev/ps2sdk}"
export PATH="$PS2DEV/bin:$PS2DEV/ee/bin:$PATH"
OPT="${OPT:--O2}"
JOBS="${JOBS:-$(nproc)}"
mkdir -p "$SAI/o"
INC=(-I"$R/runtime" -I"$R/runtime/v10_2_audio" -I"$R/runtime/v10_2_audio/smp"
     -I"$R/runtime/v10_2_audio/dsp" -I"$R/generated/current/v10_2/smp"
     -I"$R/generated/current/v10_2/scpu" -I"$R/generated/current/v10_2/timing")
FL=(-D_EE -G0 $OPT -DSC_SMP_AOT=1 -I"$PS2SDK/ee/include" -I"$PS2SDK/common/include")
SMP=("$R"/generated/current/v10_2/smp/*.cpp)
SCPU=("$R"/generated/current/v10_2/scpu/*.c)
(( ${#SMP[@]} > 0 && ${#SCPU[@]} > 0 )) || { echo "Faltam os fontes gerados da base"; exit 1; }
FONTES=("$R/runtime/v05c_static_cpu.c" "$R/runtime/v10_2_ppu.c" "$R/runtime/v10_2_renderer.c"
        "$R/runtime/v10_2_apu.cpp" "$R/runtime/v10_2_audio/smp/smp.cpp"
        "$R/runtime/v10_2_audio/dsp/project_static_dsp.c" "$R/runtime/v10_2_audio/sc_static_apu.cpp"
        "$R/runtime/v10_2_machine.c" "$R/generated/current/v10_2/timing/js_v10_2_timing.c"
        "${SMP[@]}" "${SCPU[@]}" "$AQUI/testes/bench_pc.c")

# Objeto com o caminho relativo no nome (nunca dois fontes no mesmo .o).
objeto() { local rel="${1#"$AQUI/"}"; rel="${rel%.*}"; echo "$SAI/o/${rel//\//__}.o"; }
compila() {
  local f="$1" o; o="$(objeto "$f")"
  local avisos=(-w)                                    # base de terceiros: sem avisos
  [[ "$f" == "$AQUI/testes/"* ]] && avisos=(-Wall -Wextra)   # codigo nosso: com avisos
  rm -f "$o"
  if [[ "$f" == *.cpp ]]; then
    mips64r5900el-ps2-elf-g++ -std=gnu++17 -fno-exceptions -fno-rtti "${avisos[@]}" "${FL[@]}" "${INC[@]}" -c "$f" -o "$o"
  else
    mips64r5900el-ps2-elf-gcc -std=gnu11 "${avisos[@]}" "${FL[@]}" "${INC[@]}" -c "$f" -o "$o"
  fi
}

OBJS=(); PIDS=(); FALHOU=0
for f in "${FONTES[@]}"; do
  OBJS+=("$(objeto "$f")")
  compila "$f" & PIDS+=($!)
  if (( ${#PIDS[@]} >= JOBS )); then
    for p in "${PIDS[@]}"; do wait "$p" || FALHOU=1; done; PIDS=()
  fi
done
for p in "${PIDS[@]}"; do wait "$p" || FALHOU=1; done
(( FALHOU == 0 )) || { echo "ERRO: algum fonte nao compilou (nada foi ligado)"; exit 1; }

mips64r5900el-ps2-elf-g++ $OPT -T"$PS2SDK/ee/startup/linkfile" -G0 -Wl,-zmax-page-size=128 \
  -L"$PS2SDK/ee/lib" "${OBJS[@]}" -lm -o "$SAI/bench.elf"
mips64r5900el-ps2-elf-size "$SAI/bench.elf"
echo "ELF: $SAI/bench.elf"
