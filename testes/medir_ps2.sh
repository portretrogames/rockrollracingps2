#!/bin/bash
# Mede o bench no PS2 da bancada: compila, liga o PS2 se preciso, abre o PS2LINK do
# Memory Card, roda N quadros, guarda a saida e desliga o PS2 no fim.
# Uso: bash testes/medir_ps2.sh [quadros=30] [rotulo] [medir_desde=0]
#   medir_desde: so mede a partir desse quadro (a corrida de demonstracao comeca ~2100).
#   Saida em "../ELF OU ISO TESTE/resultados_video/bench_<data>_<rotulo>.txt".
#   BASE=1 mede o runtime original (referencia). DEIXAR_LIGADO=1 nao desliga no fim.
#   LIMITE_S: tempo maximo de espera (padrao 3 s por quadro + 2 min).
# Sai com 0 so se o bench terminou com "fim do bench: OK". Um teste por vez na bancada.
set -euo pipefail
AQUI="$(cd "$(dirname "$0")/.." && pwd)"
Q="${1:-30}"; ROT="${2:-nucleo}"; DESDE="${3:-0}"
SUF=""; [ "${BASE:-0}" = 1 ] && SUF="_base"
PASTA="$AQUI/build/bench_ps2$SUF"
ROM="$AQUI/../ROM/Rock N' Roll Racing (USA).sfc"
RESULT="$AQUI/../ELF OU ISO TESTE/resultados_video"
SAIDA="$RESULT/bench_$(date +%Y-%m-%d_%H%M)_$ROT.txt"
# ferramentas da bancada pelo PATH; faltando alguma (shell nao interativo), a pasta padrao da bancada,
# a mesma que o rgforge acrescenta (desembaracar E, 03/12/2026; revisao: o ps2tela tambem)
for _c in ps2run ps2tela; do   # os dois que moram nessa pasta (o ps2ctl fica no /usr/local/bin)
  command -v "$_c" >/dev/null || { export PATH="$HOME/PROJETOS/_BACKUPS/AUTOMACAO_PS2/pc:$PATH"; break; }
done
# O mesmo IP para o abrir_ps2link do kit e para o ps2run (que so le PS2HOSTNAME): o PS2_IP do
# bancada.conf, se quem chamou nao deu PS2HOSTNAME (sem os dois, o padrao de cada ferramenta)
[ -n "${PS2HOSTNAME:-}" ] || export PS2HOSTNAME="$(sed -n 's/^PS2_IP=//p' "${RG_BANCADA_CONF:-$HOME/.config/retrogames/bancada.conf}" 2>/dev/null | tail -n1)"
LIMITE_S="${LIMITE_S:-$(( Q * 3 + 120 ))}"
mkdir -p "$RESULT"
bash "$AQUI/testes/compilar_bench_ps2.sh" >/dev/null
# Trava da bancada (01/12/2026; a mesma do testes/rodar_port_ps2.sh do port do Mario):
# um teste por vez. Espera ate ESPERA segundos (padrao 1800) se outro teste estiver nela.
exec 9>/tmp/ps2_bancada.lock
flock -w "${ESPERA:-1800}" 9 || { echo "bancada ocupada (trava /tmp/ps2_bancada.lock) por mais de ${ESPERA:-1800} s"; exit 1; }
PID=""
desliga() {
  # So o cliente deste script (o ps2run faz exec do ps2client dentro do subshell).
  if [ -n "$PID" ]; then pkill -P "$PID" 2>/dev/null || true; kill "$PID" 2>/dev/null || true; fi
  rm -f "$PASTA/rom.sfc"
  # o do kit (0.9.3): so manda o off se a captura vir imagem e confere depois (um "ps2ctl off" com o
  # PS2 ja desligado LIGA o console). Ele decide pela captura, e a captura desta bancada erra com este
  # jogo (03/12/2026: "No Signal" no 240p com o PS2 ligado, e o quadro velho congelado com ele ja
  # desligado). Por isso a ultima palavra e a rede: pelo host: o PS2LINK continua respondendo ao ping
  # enquanto o PS2 esta ligado; so com essa prova vai mais um off, e o ping confere.
  if [ "${DEIXAR_LIGADO:-0}" != 1 ]; then
    bash "$AQUI/kit/ferramentas/bancada/desligar_ps2.sh" || true
    IP="${PS2HOSTNAME:-}"   # do bancada.conf (la em cima)
    if [ -n "$IP" ] && ping -c2 -W2 "$IP" >/dev/null 2>&1; then
      ps2ctl off >/dev/null 2>&1 || true; sleep 8
      ! ping -c2 -W2 "$IP" >/dev/null 2>&1 || echo "aviso: o PS2 continua respondendo em $IP: desligue a mao"
    fi
  fi
}
trap desliga EXIT
# Liga se estiver desligado (brilho da captura ~5-7 = sem sinal).
B="$(ps2tela --brilho 2>/dev/null || echo 0)"
if [ "${B%%.*}" -lt 10 ] 2>/dev/null; then ps2ctl power >/dev/null; sleep 3; fi
bash "$AQUI/kit/ferramentas/bancada/abrir_ps2link_mc0.sh"   # o do kit: IP e posicao no bancada.conf
cp "$ROM" "$PASTA/rom.sfc"
( cd "$PASTA" && exec ps2run bench.elf host:rom.sfc "$Q" - - "$DESDE" > "$SAIDA" 2>&1 ) &
PID=$!
INICIO=$SECONDS
until grep -q '^fim do bench:' "$SAIDA" 2>/dev/null; do
  if ! kill -0 "$PID" 2>/dev/null; then echo "o ps2client saiu antes do fim (veja $SAIDA)"; exit 1; fi
  if (( SECONDS - INICIO > LIMITE_S )); then echo "passou de ${LIMITE_S} s sem terminar (veja $SAIDA)"; exit 1; fi
  sleep 5
done
grep -E '^(quadros|instrucoes|som:|imagem:|PAROU|perfil por)' "$SAIDA" || true
echo "salvo em: $SAIDA"
grep -q '^fim do bench: OK' "$SAIDA" || { echo "o bench terminou com ERRO"; exit 1; }
