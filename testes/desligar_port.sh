#!/bin/bash
# desligar_port.sh — desliga o PS2 da bancada no fim do rodar_port_ps2.sh e do medir_ps2.sh (desembaracar C4,
# revisao 03/12/2026). Uso: bash testes/desligar_port.sh, com a trava da bancada ja pega por quem chama.
# Saida: 0 desligado; 3 continua respondendo (desligue a mao).
#
# O kit/ferramentas/bancada/desligar_ps2.sh decide pela captura, e a captura desta bancada erra com este
# jogo (03/12/2026: "No Signal" no 240p com o PS2 ligado; o quadro velho congelado com ele ja desligado).
# Um "ps2ctl off" com o PS2 desligado LIGA o console, entao a captura sozinha pode deixar o PS2 ligado ou
# religa-lo. Aqui a rede manda: nos dois scripts o jogo roda pelo host: sem reiniciar o IOP, e o PS2LINK
# (ou o uLaunchELF, se ele nao chegou a abrir) responde ao ping enquanto o PS2 esta ligado.
#   1. sem resposta ao ping: espera a janela do boot (40 s: o script pode ter saido logo depois de ligar o
#      PS2) e pergunta de novo; sem resposta de novo, ja desligado, nao mexe;
#   2. com resposta: desligar_ps2.sh do kit;
#   3. espera 40 s (um off a mais pode ter religado o PS2, e o uLaunchELF leva ~32 s para responder) e
#      confere pelo ping; respondendo, mais um off (so com essa prova) e confere de novo.
set -uo pipefail
AQUI="$(cd "$(dirname "$0")/.." && pwd)"
CONF="${RG_BANCADA_CONF:-$HOME/.config/retrogames/bancada.conf}"
IP="${PS2HOSTNAME:-$(sed -n 's/^[[:space:]]*PS2_IP=["'"'"']\{0,1\}\([^"'"'"'[:space:]#]*\).*/\1/p' "$CONF" 2>/dev/null | tail -n1)}"
if [ -z "$IP" ]; then
  echo "desligar_port: sem IP (PS2HOSTNAME ou PS2_IP do bancada.conf): so o desligar_ps2.sh do kit, sem conferir pela rede" >&2
  exec bash "$AQUI/kit/ferramentas/bancada/desligar_ps2.sh"
fi
# 0 = responde; 1 = sem resposta; outro = erro do ping (IP ruim, sem permissao...): nao da para saber
responde() { ping -c2 -W2 "$IP" >/dev/null 2>&1; }
duvida() { echo "desligar_port: o ping a $IP deu erro ($1): nao da para conferir; veja o PS2 a mao" >&2; exit 3; }
responde; r=$?
if [ "$r" = 1 ]; then
  sleep 40; responde; r=$?
  [ "$r" = 1 ] && exit 0
fi
[ "$r" = 0 ] || duvida "$r"
bash "$AQUI/kit/ferramentas/bancada/desligar_ps2.sh" || true
for tentativa in 1 2; do
  sleep 40
  responde; r=$?
  [ "$r" = 1 ] && exit 0
  [ "$r" = 0 ] || duvida "$r"
  echo "desligar_port: o PS2 ainda responde em $IP (tentativa $tentativa): mais um off" >&2
  ps2ctl off >/dev/null || echo "desligar_port: ps2ctl off falhou" >&2
done
sleep 40
responde; r=$?
[ "$r" = 1 ] && exit 0
[ "$r" = 0 ] || duvida "$r"
echo "desligar_port: o PS2 continua respondendo em $IP: desligue a mao" >&2
exit 3
