#!/bin/bash
# Compila o teste de sincronia do online (testes/rede/sinc.c) para o PC e para o PS2, com o núcleo no
# modo quadro como o port (ps2/jogo.c, -DRNRR_QUADRO, som do DSP no EE).
# Saída: build/sinc_pc/sinc   e   build/sinc_ps2/sinc.elf
# Uso: bash testes/rede/compilar_sinc.sh [pc|ps2]   (sem argumento: os dois)
set -euo pipefail
AQUI="$(cd "$(dirname "$0")/../.." && pwd)"
OPT="${OPT:--O3} -DRNRR_QUADRO"
source "$AQUI/testes/fontes_nucleo.sh"
QUAIS="${1:-pc ps2}"
JOBS="${JOBS:-$(nproc)}"

compila_lista() {   # $1 = pasta de saída, $2.. = comando do compilador (sem -c/-o); fontes em FONTES
  local sai="$1"; shift
  local cc=("$@") pids=() falhou=0 f o rel
  OBJS=()
  for f in "${FONTES[@]}"; do
    rel="${f#"$AQUI/"}"; rel="${rel%.*}"; o="$sai/o/${rel//\//__}.o"
    OBJS+=("$o")
    if [ "$f" -nt "$o" ] || [ ! -f "$o" ] || [ "$0" -nt "$o" ]; then
      ( local w=(-w); [[ "$f" == "$AQUI/testes/"* || "$f" == "$AQUI/ps2/rede/"* ]] && w=(-Wall -Wextra)
        if [[ "$f" == *.cpp ]]; then "${cc[0]/gcc/g++}" -std=gnu++17 "${w[@]}" "${cc[@]:1}" -c "$f" -o "$o"
        else "${cc[@]}" -std=gnu11 "${w[@]}" -c "$f" -o "$o"; fi ) & pids+=($!)
    fi
    if (( ${#pids[@]} >= JOBS )); then for p in "${pids[@]}"; do wait "$p" || falhou=1; done; pids=(); fi
  done
  for p in "${pids[@]}"; do wait "$p" || falhou=1; done
  (( falhou == 0 )) || { echo "ERRO: algum fonte nao compilou"; exit 1; }
}

if [[ " $QUAIS " == *" pc "* ]]; then
  S="$AQUI/build/sinc_pc"; mkdir -p "$S/o"
  FONTES=("${FONTES_NUCLEO[@]}" "$AQUI/ps2/jogo.c" "$AQUI/ps2/rede/ws.c" "$AQUI/testes/rede/sinc.c")
  compila_lista "$S" gcc $OPT -DSC_SMP_AOT=1 "${INC[@]}" -I"$AQUI/kit/include" -I"$AQUI/ps2"
  g++ $OPT "${OBJS[@]}" -lm -o "$S/sinc"
  echo "PC: $S/sinc"
fi

if [[ " $QUAIS " == *" ps2 "* ]]; then
  ambiente_ps2
  S="$AQUI/build/sinc_ps2"; mkdir -p "$S/o"
  for n in ps2dev9:DEV9 netman:NETMAN smap:SMAP; do
    bin2c "$PS2SDK/iop/irx/${n%%:*}.irx" "$S/${n##*:}_irx.c" "${n##*:}_irx" >/dev/null
  done
  FONTES=("${FONTES_NUCLEO[@]}" "$AQUI/ps2/jogo.c" "$AQUI/ps2/rede/ws.c" "$AQUI/ps2/rede/rede.c"
          "$AQUI/testes/rede/sinc.c" "$S/DEV9_irx.c" "$S/NETMAN_irx.c" "$S/SMAP_irx.c")
  compila_lista "$S" mips64r5900el-ps2-elf-gcc -D_EE -G0 $OPT -DSC_SMP_AOT=1 -I"$PS2SDK/ee/include" \
    -I"$PS2SDK/common/include" "${INC[@]}" -I"$AQUI/kit/include" -I"$AQUI/ps2"
  mips64r5900el-ps2-elf-g++ $OPT -T"$PS2SDK/ee/startup/linkfile" -G0 -Wl,-zmax-page-size=128 -L"$PS2SDK/ee/lib" \
    "${OBJS[@]}" -lnetman -lps2ip -ldebug -lpatches -lm -o "$S/sinc.elf"
  mips64r5900el-ps2-elf-size "$S/sinc.elf"
  echo "PS2: $S/sinc.elf"
fi
