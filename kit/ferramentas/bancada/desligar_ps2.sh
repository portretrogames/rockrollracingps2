#!/bin/bash
# desligar_ps2.sh — desliga o PS2 da bancada e confere (kit 0.9.1; 0.9.3; 0.9.4 com ping).
# O "off" da ps2bot só segura o botão: com o PS2 JÁ desligado isso o LIGA. Então só manda o off quando há prova
# de que está ligado, e nunca manda offs em sequência às cegas.
# Duas provas, porque cada uma erra num caso (03/12/2026, RnRR):
#   - ping: o PS2 responde pela rede do PS2LINK (testes por host:); some quando ele desliga. Não serve para jogo
#     rodando sem rede (pendrive/OPL).
#   - captura (ps2tela --sinal): "No Signal" da UGREEN = sem imagem. Erra com jogo em 240p que a placa não pega
#     (mostra No Signal com o PS2 ligado) e, no ps2tela antigo, ficava num quadro velho depois de desligar.
# Ligado = ping responde OU a captura tem imagem. Depois do off: se o ping respondia, vale o ping (espera ele
# sumir); senão, vale a captura. Saída: 0 desligado (ou já estava); 3 não deu para garantir (confira à mão).
# Use com a trava da bancada já pega por quem chamou.
set -uo pipefail
CONF="${RG_BANCADA_CONF:-$HOME/.config/retrogames/bancada.conf}"
_amb_ip="${PS2_IP-}"; [ -f "$CONF" ] && . "$CONF"; [ -n "$_amb_ip" ] && PS2_IP="$_amb_ip"
IP="${PS2HOSTNAME:-${PS2_IP:-192.168.18.250}}"
responde() { ping -c1 -W1 "$IP" >/dev/null 2>&1; }
tem_sinal=0
grep -q -- '--sinal' "$(command -v ps2tela 2>/dev/null || echo /nao/existe)" 2>/dev/null && tem_sinal=1
sinal() { [ "$tem_sinal" = 1 ] && timeout 40 ps2tela --sinal 2>/dev/null | tail -n 1; }

ping_antes=0; responde && ping_antes=1
cap_antes="$(sinal)"
if [ "$ping_antes" = 0 ] && [ "$cap_antes" != sim ]; then
  # sem prova de que está ligado: não mexe (um off aqui poderia LIGAR o console)
  [ "$tem_sinal" = 1 ] && exit 0
  echo "desligar_ps2: sem ping e sem ps2tela --sinal: não dá para saber se está ligado; não mandei off" >&2
  exit 3
fi

ps2ctl clear >/dev/null 2>&1
ps2ctl off >/dev/null 2>&1 || echo "desligar_ps2: ps2ctl off falhou (placa?)" >&2

if [ "$ping_antes" = 1 ]; then
  for tentativa in 1 2; do
    for _ in $(seq 1 20); do responde || break; sleep 1; done
    if ! responde; then sleep 2; responde || exit 0; fi           # sumiu e não voltou: desligado
    [ "$tentativa" = 2 ] && break
    echo "desligar_ps2: ainda responde ao ping 20 s depois do off; mais um off" >&2
    ps2ctl off >/dev/null 2>&1
  done
  echo "desligar_ps2: o PS2 continua respondendo ao ping — confira e desligue à mão" >&2
  exit 3
fi

# sem ping antes: vale a captura (que tinha imagem)
sleep 8
[ "$(sinal)" = nao ] && exit 0
echo "desligar_ps2: a captura ainda mostra imagem depois do off — confira à mão (não mando outro off às cegas)" >&2
exit 3
