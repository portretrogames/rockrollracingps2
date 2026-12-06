#!/bin/bash
# Roda o RNRR_LOG.ELF (o port com log, ps2/log.h) no PS2 da bancada pelo PS2LINK (host:), sem pendrive, e tira
# fotos da tela pela captura. A ROM vai numa copia temporaria (pasta em /tmp, apagada
# no fim, nunca no git). Sem reset do IOP quando aberto por host: (ps2/main.c), o
# PS2LINK continua servindo a ROM e os ajustes.
# O ELF de teste e compilado com PS2_OPT="-DKIT_TESTE_VIDEO=<n>" (kit 0.17: 0 480p 4:3, 1 480p 16:9,
# 2 240p 4:3, 3 480i 4:3; sem confirmar nem gravar). Os quatro de uma vez: testes/teste_video_bancada.sh
# pelo kit/ferramentas/bancada/matriz_video.sh. KIT_SEM_FOTO=1 (o 240p: a captura da bancada nao o
# mostra): sem fotos, so o log.
# Uso: bash testes/rodar_port_ps2.sh [segundos de jogo=60] [rotulo] ["botoes durante o jogo"]
#   botoes: sequencia do ps2ctl seq feita depois de entrar no jogo (ex. "WAIT:20000 START").
# Saida: "../ELF OU ISO TESTE/resultados_video/port_<data>_<rotulo>/" (fotos t*.jpg e log.txt).
# Desliga o PS2 no fim (DEIXAR_LIGADO=1 nao desliga). Um teste por vez na bancada.
set -euo pipefail
AQUI="$(cd "$(dirname "$0")/.." && pwd)"
# ferramentas da bancada pelo PATH; faltando alguma (shell nao interativo), a pasta padrao da bancada,
# a mesma que o rgforge acrescenta (desembaracar E, 03/12/2026; revisao: o ps2tela tambem)
for _c in ps2run ps2tela; do   # os dois que moram nessa pasta (o ps2ctl fica no /usr/local/bin)
  command -v "$_c" >/dev/null || { export PATH="$HOME/PROJETOS/_BACKUPS/AUTOMACAO_PS2/pc:$PATH"; break; }
done
# O mesmo IP para o abrir_ps2link do kit e para o ps2run (que so le PS2HOSTNAME): o PS2_IP do
# bancada.conf, se quem chamou nao deu PS2HOSTNAME (sem os dois, o padrao de cada ferramenta)
[ -n "${PS2HOSTNAME:-}" ] || export PS2HOSTNAME="$(sed -n 's/^PS2_IP=//p' "${RG_BANCADA_CONF:-$HOME/.config/retrogames/bancada.conf}" 2>/dev/null | tail -n1)"
SEG="${1:-60}"; ROT="${2:-port}"; BOT="${3:-}"
# A versao com log: o log.txt depende das mensagens. ELF=... roda outro (ex. o RNRR.ELF sem log).
ELF="${ELF:-$AQUI/../ELF OU ISO TESTE/APPS/RNRR/RNRR_LOG.ELF}"
ROM="$AQUI/../ROM/Rock N' Roll Racing (USA).sfc"
# Trava da bancada (01/12/2026; a mesma do testes/rodar_port_ps2.sh do port do Mario):
# um teste por vez. Espera ate ESPERA segundos (padrao 1800) se outro teste estiver nela.
exec 9>/tmp/ps2_bancada.lock
flock -w "${ESPERA:-1800}" 9 || { echo "bancada ocupada (trava /tmp/ps2_bancada.lock) por mais de ${ESPERA:-1800} s"; exit 1; }
SAI="$AQUI/../ELF OU ISO TESTE/resultados_video/port_$(date +%Y-%m-%d_%H%M)_$ROT"
TMP="$(mktemp -d /tmp/rnrr_port.XXXXXX)"
mkdir -p "$SAI"
BOTPID=""
fim() {
  [ -n "$BOTPID" ] && { kill "$BOTPID" 2>/dev/null; wait "$BOTPID" 2>/dev/null; } || true
  pkill -x ps2client 2>/dev/null || true   # -x: so o ps2client
  rm -rf "$TMP"                             # a copia da ROM sai daqui
  # o do kit (0.9.4): so manda o off com prova de que o PS2 esta ligado (ping do PS2LINK ou imagem na
  # captura; um "ps2ctl off" com ele desligado o LIGA) e confere depois pela mesma prova
  [ "${DEIXAR_LIGADO:-0}" = 1 ] || bash "$AQUI/kit/ferramentas/bancada/desligar_ps2.sh" || echo "aviso: o PS2 pode ter ficado ligado"
}
trap fim EXIT
# Foto direta da placa (a captura de fundo do ps2tela ficava presa num quadro velho
# depois das trocas de modo de video); pula ~1 s de quadros.
foto() {
  [ "${KIT_SEM_FOTO:-0}" = 1 ] && return 0   # 240p: a captura nao sincroniza (so o log vale)
  ps2tela --parar >/dev/null 2>&1 || true
  timeout 25 ffmpeg -loglevel quiet -y -f v4l2 -input_format mjpeg -video_size 1280x720 -i "${PS2_VIDEO:-/dev/video0}" \
    -vf "select=gte(n\\,30)" -frames:v 1 "$1" >/dev/null 2>&1 || true
}
B="$(ps2tela --brilho 2>/dev/null || echo 0)"
if [ "${B%%.*}" -lt 10 ] 2>/dev/null; then ps2ctl power >/dev/null; sleep 3; fi
bash "$AQUI/kit/ferramentas/bancada/abrir_ps2link_mc0.sh"   # o do kit: IP e posicao no bancada.conf
cp "$ELF" "$TMP/RNRR.ELF"
cp "$ROM" "$TMP/RNRR.SFC"
# v4m: a lista de trapacas vai junto (fica ao lado do save, como no pendrive)
[ -f "$(dirname "$ELF")/TRAPACAS.TXT" ] && cp "$(dirname "$ELF")/TRAPACAS.TXT" "$TMP/" || true
( cd "$TMP" && exec ps2run RNRR.ELF > "$SAI/log.txt" 2>&1 ) &
# kit 0.21 (revisao): a captura do tema leva ~12 s (a tela AJUSTES aparece em ~18 s pelo host:); espera a
# linha dos ajustes no log (ate 40 s) em vez de um tempo fixo. O RNRR.ELF sem log nao escreve linhas
# "RNRR: ": com 20 s sem nenhuma, segue (a tela AJUSTES sai em ~18 s).
for ((i = 0; i < 200; i++)); do
  grep -q "Os ajustes vao para" "$SAI/log.txt" 2>/dev/null && break
  (( i >= 100 )) && ! grep -q "RNRR: " "$SAI/log.txt" 2>/dev/null && break
  sleep 0.2
done
sleep 1.5
foto "$SAI/t00_ajustes.jpg"
# VIDEO=n: n vezes para a direita no ajuste de video (0 = o salvo). Com o KIT_TESTE_VIDEO nao e
# preciso (o modo vem do ELF de teste). Depois JOGAR, "a imagem apareceu?" e a abertura
for ((i = 0; i < ${VIDEO:-0}; i++)); do ps2ctl press RIGHT 80 >/dev/null; sleep 0.6; done
ps2ctl press CROSS 100 >/dev/null; sleep 3
ps2ctl press CROSS 100 >/dev/null; sleep 2
ps2ctl press CROSS 100 >/dev/null; sleep 2
if [ -n "$BOT" ]; then ( ps2ctl seq "$BOT" >/dev/null || true ) & BOTPID=$!; fi
CADA="${FOTO_CADA:-10}"   # segundos entre as fotos (a foto mesma leva ~1-2 s)
[[ "$CADA" =~ ^[1-9][0-9]?$ ]] || CADA=10   # 1-99
for ((s = 0; s < SEG; s += e)); do
  e=$((SEG - s < CADA ? SEG - s : CADA))   # a ultima espera so ate o fim pedido
  sleep "$e"
  foto "$SAI/t$(printf %03d $((s + e))).jpg"
done
[ -n "$BOTPID" ] && wait "$BOTPID" 2>/dev/null || true
grep -v '^\.*$' "$SAI/log.txt" | grep -E 'RNRR|GS|parou|erro|Exception|EPC' | tail -40 || true
echo "fotos e log em: $SAI"
