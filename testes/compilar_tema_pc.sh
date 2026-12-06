#!/bin/bash
# Compila o testes/tema_pc.c (kit 0.21: as telas com o tema do jogo, no PC) com o nucleo no modo
# quadro (como no port), a ponte ps2/jogo.c, o ps2/tema_rnrr.c e as telas do kit (ajustes.c e
# abertura.c). Saida: build/tema_pc/tema. Uso: veja o comeco do testes/tema_pc.c.
set -euo pipefail
AQUI="$(cd "$(dirname "$0")/.." && pwd)"
OPT="${OPT:--O2} -DRNRR_QUADRO"
source "$AQUI/testes/fontes_nucleo.sh"
JOBS="${JOBS:-$(nproc)}"
SAI="$AQUI/build/tema_pc"
mkdir -p "$SAI/o"
FL=($OPT -DSC_SMP_AOT=1 "${INC[@]}" -I"$AQUI/kit/include" -I"$AQUI/kit/src" -I"$AQUI/ps2")
objeto() { local rel="${1#"$AQUI/"}"; rel="${rel%.*}"; echo "$SAI/o/${rel//\//__}.o"; }
compila() {
  local f="$1" o; o="$(objeto "$f")"
  local avisos=(-w)
  [[ "$f" == "$AQUI/testes/"* || "$f" == "$AQUI/ps2/"* ]] && avisos=(-Wall -Wextra)
  rm -f "$o"
  if [[ "$f" == *.cpp ]]; then g++ -std=gnu++17 "${avisos[@]}" "${FL[@]}" -c "$f" -o "$o"
  else gcc -std=gnu11 "${avisos[@]}" "${FL[@]}" -c "$f" -o "$o"; fi
}
OBJS=(); PIDS=(); FALHOU=0
for f in "${FONTES_NUCLEO[@]}" "$AQUI/ps2/jogo.c" "$AQUI/ps2/tema_rnrr.c" "$AQUI/testes/tema_pc.c" \
         "$AQUI/kit/src/ajustes.c" "$AQUI/kit/src/abertura.c" "$AQUI/kit/src/logo3d.c"; do
  OBJS+=("$(objeto "$f")"); compila "$f" & PIDS+=($!)
  if (( ${#PIDS[@]} >= JOBS )); then for p in "${PIDS[@]}"; do wait "$p" || FALHOU=1; done; PIDS=(); fi
done
for p in "${PIDS[@]}"; do wait "$p" || FALHOU=1; done
(( FALHOU == 0 )) || { echo "ERRO: algum fonte nao compilou (nada foi ligado)"; exit 1; }
g++ "${OBJS[@]}" -o "$SAI/tema" -lm
echo "PC: $SAI/tema"
