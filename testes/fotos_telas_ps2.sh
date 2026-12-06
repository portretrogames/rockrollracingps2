#!/bin/bash
# Grava em video as telas antes do jogo no PS2 da bancada (carregando, AJUSTES, trapacas, a abertura) e
# tira uma foto de cada uma (kit 0.21: conferir o tema do jogo). Usa o RNRR_LOG.ELF da pasta de teste,
# compilado com PS2_OPT="-DKIT_TESTE_VIDEO=0" (ou 1) para a abertura sair em 480p, que a captura mostra.
# Os botoes seguem o log: quando aparece a linha dos ajustes, BAIXO para a contagem, desce linha por linha,
# abre e fecha as trapacas e JOGAR. A ROM vai numa copia temporaria (apagada no fim, nunca no git).
# Uso: bash testes/fotos_telas_ps2.sh [rotulo]
# Saida: "../ELF OU ISO TESTE/resultados_video/telas_<data>_<rotulo>/" (telas.mkv, f*.jpg, log.txt).
# Desliga o PS2 no fim (DEIXAR_LIGADO=1 nao desliga). Um teste por vez na bancada (a mesma trava).
set -euo pipefail
AQUI="$(cd "$(dirname "$0")/.." && pwd)"
for _c in ps2run ps2tela; do
  command -v "$_c" >/dev/null || { export PATH="$HOME/PROJETOS/_BACKUPS/AUTOMACAO_PS2/pc:$PATH"; break; }
done
[ -n "${PS2HOSTNAME:-}" ] || export PS2HOSTNAME="$(sed -n 's/^PS2_IP=//p' "${RG_BANCADA_CONF:-$HOME/.config/retrogames/bancada.conf}" 2>/dev/null | tail -n1)"
ROT="${1:-telas}"
ELF="${ELF:-$AQUI/../ELF OU ISO TESTE/APPS/RNRR/RNRR_LOG.ELF}"
ROM="$AQUI/../ROM/Rock N' Roll Racing (USA).sfc"
exec 9>/tmp/ps2_bancada.lock
flock -w "${ESPERA:-1800}" 9 || { echo "bancada ocupada (trava /tmp/ps2_bancada.lock)"; exit 1; }
SAI="$AQUI/../ELF OU ISO TESTE/resultados_video/telas_$(date +%Y-%m-%d_%H%M)_$ROT"
TMP="$(mktemp -d /tmp/rnrr_telas.XXXXXX)"
mkdir -p "$SAI"
GRAVA=""
fim() {
  [ -n "$GRAVA" ] && { kill -INT "$GRAVA" 2>/dev/null; wait "$GRAVA" 2>/dev/null; } || true
  pkill -x ps2client 2>/dev/null || true
  rm -rf "$TMP"
  [ "${DEIXAR_LIGADO:-0}" = 1 ] || bash "$AQUI/kit/ferramentas/bancada/desligar_ps2.sh" || echo "aviso: o PS2 pode ter ficado ligado"
}
trap fim EXIT
# espera uma linha no log (ate $2 segundos)
espera_log() {
  local i
  for ((i = 0; i < $2 * 5; i++)); do grep -q "$1" "$SAI/log.txt" 2>/dev/null && return 0; sleep 0.2; done
  echo "aviso: '$1' nao apareceu no log em $2 s"; return 1
}
aperta() { ps2ctl press "$1" 100 >/dev/null; sleep "${2:-1.5}"; }
B="$(ps2tela --brilho 2>/dev/null || echo 0)"
if [ "${B%%.*}" -lt 10 ] 2>/dev/null; then ps2ctl power >/dev/null; sleep 3; fi
bash "$AQUI/kit/ferramentas/bancada/abrir_ps2link_mc0.sh"
cp "$ELF" "$TMP/RNRR.ELF"
cp "$ROM" "$TMP/RNRR.SFC"
[ -f "$(dirname "$ELF")/TRAPACAS.TXT" ] && cp "$(dirname "$ELF")/TRAPACAS.TXT" "$TMP/" || true
ps2tela --parar >/dev/null 2>&1 || true
# a placa pode demorar a ser solta pelo ps2tela: ate 5 tentativas
for _t in 1 2 3 4 5; do
  ffmpeg -loglevel quiet -y -f v4l2 -input_format mjpeg -video_size 1280x720 -i "${PS2_VIDEO:-/dev/video0}" \
    -c copy -t 150 "$SAI/telas.mkv" < /dev/null & GRAVA=$!
  sleep 2
  kill -0 "$GRAVA" 2>/dev/null && break
  GRAVA=""; sleep 2
done
[ -n "$GRAVA" ] || { echo "a captura nao abriu (${PS2_VIDEO:-/dev/video0})"; exit 1; }
INICIO=$(date +%s%N)
( cd "$TMP" && exec ps2run RNRR.ELF > "$SAI/log.txt" 2>&1 ) &
# segundos desde o comeco do video (que comecou 2 s antes), com um decimo
marca() { local d=$(( ($(date +%s%N) - INICIO) / 100000000 + 20 )); echo "$1 $((d / 10)).$((d % 10))" >> "$SAI/marcas.txt"; }
espera_log "Os ajustes vao para" 90 || true
# com os ajustes salvos a tela comeca na linha JOGAR, contando; BAIXO para e volta ao comeco (VIDEO)
sleep 1.2; marca ajustes_contagem
aperta DOWN; marca ajustes_video
aperta DOWN; marca ajustes_tela
aperta DOWN; marca ajustes_idioma
aperta DOWN; marca ajustes_trapacas
aperta CROSS 2; marca trapacas
aperta CIRCLE 1.5
aperta DOWN; marca ajustes_jogar
aperta CROSS 0.5
espera_log "abertura: comeca" 20 || true
marca abertura
# a vinheta (~8 s), o titulo e a tela de apoio (espera um botao); depois o jogo, no menu dele
sleep 4; marca vinheta
sleep 5; marca titulo
sleep 7; marca apoio
aperta CROSS 5; marca jogo_menu
sleep 8; marca fim
kill -INT "$GRAVA" 2>/dev/null || true; wait "$GRAVA" 2>/dev/null || true; GRAVA=""
# duas fotos por segundo do video inteiro (para escolher), mais as das marcas; o video sai (~1 MB/s)
mkdir -p "$SAI/seg"
ffmpeg -loglevel quiet -y -i "$SAI/telas.mkv" -vf fps=2 "$SAI/seg/s%03d.jpg" < /dev/null || true
while read -r nome t; do
  ffmpeg -loglevel quiet -y -ss "$t" -i "$SAI/telas.mkv" -frames:v 1 "$SAI/f_$nome.jpg" < /dev/null || true
done < "$SAI/marcas.txt"
[ "${GUARDA_VIDEO:-0}" = 1 ] || rm -f "$SAI/telas.mkv"
grep -E 'RNRR: (PS2|tema|teste de video|abertura)' "$SAI/log.txt" || true
echo "fotos e log em: $SAI"
