#!/bin/bash
# Compila o bench_pc.c + o nucleo para o PC (Linux x86-64).
# Saida: build/bench_pc[_base][_pg]/bench. Variaveis:
#   BASE=1  usa o runtime original (referencia) em vez do Codigo/nucleo (para comparar o CRC)
#   PG=1    compila com -pg (gprof)      OPT (padrao -O3)     JOBS (padrao nproc)
# Uso: bash testes/compilar_bench_pc.sh && build/bench_pc/bench "../ROM/Rock N' Roll Racing (USA).sfc" 1800
set -euo pipefail
AQUI="$(cd "$(dirname "$0")/.." && pwd)"
source "$AQUI/testes/fontes_nucleo.sh"
OPT="${OPT:--O3}"; JOBS="${JOBS:-$(nproc)}"
SUF=""; [ "${BASE:-0}" = 1 ] && SUF="_base"
EXTRA=(); if [ "${PG:-0}" = 1 ]; then SUF="${SUF}_pg"; EXTRA=(-pg); fi
SAI="$AQUI/build/bench_pc$SUF"
mkdir -p "$SAI/o"
FL=($OPT "${EXTRA[@]}" -DSC_SMP_AOT=1 "${INC[@]}" -I"$AQUI/kit/include")
objeto() { local rel="${1#"$AQUI/"}"; rel="${rel%.*}"; echo "$SAI/o/${rel//\//__}.o"; }
compila() {
  local f="$1" o; o="$(objeto "$f")"
  local avisos=(-w); [[ "$f" == "$AQUI/testes/"* ]] && avisos=(-Wall -Wextra)
  rm -f "$o"
  if [[ "$f" == *.cpp ]]; then g++ -std=gnu++17 "${avisos[@]}" "${FL[@]}" -c "$f" -o "$o"
  else gcc -std=gnu11 "${avisos[@]}" "${FL[@]}" -c "$f" -o "$o"; fi
}
OBJS=(); PIDS=(); FALHOU=0
EXTRA_SRC=(); [[ "$OPT" == *RNRR_SOM_SPU2* ]] && EXTRA_SRC=("$AQUI/testes/spu2_sim.c")   # v4a
EXTRA_SRC+=("$AQUI/kit/src/trapacas.c")   # v4m: RNRR_TRAPACAS no bench (o mesmo leitor do PS2)
for f in "${FONTES_NUCLEO[@]}" "$AQUI/testes/bench_pc.c" "${EXTRA_SRC[@]}"; do
  OBJS+=("$(objeto "$f")"); compila "$f" & PIDS+=($!)
  if (( ${#PIDS[@]} >= JOBS )); then for p in "${PIDS[@]}"; do wait "$p" || FALHOU=1; done; PIDS=(); fi
done
for p in "${PIDS[@]}"; do wait "$p" || FALHOU=1; done
(( FALHOU == 0 )) || { echo "ERRO: algum fonte nao compilou (nada foi ligado)"; exit 1; }
g++ $OPT "${EXTRA[@]}" "${OBJS[@]}" -o "$SAI/bench"
echo "PC: $SAI/bench"
