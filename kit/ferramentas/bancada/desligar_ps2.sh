#!/bin/bash
# desligar_ps2.sh — desliga o PS2 da bancada e CONFERE pela captura (kit 0.9.1, 03/12/2026).
# O "ps2ctl off" só diz que a placa ps2bot segurou o botão; duas vezes no dia 03/12 o PS2 do RnRR ficou ligado
# e foi desligado à mão. Aqui: off, espera, pergunta à captura se ainda há imagem do PS2 (ps2tela --sinal: a
# UGREEN mostra "No Signal" com o console desligado); se houver, tenta mais uma vez.
# Saída: 0 desligado (ou não deu para conferir: ps2tela antigo, avisa); 3 continua ligado.
# Use com a trava da bancada já pega por quem chamou (não pega de novo).
set -uo pipefail
ps2ctl off >/dev/null 2>&1 || echo "desligar_ps2: ps2ctl off falhou (placa?)" >&2
if ! grep -q -- '--sinal' "$(command -v ps2tela)" 2>/dev/null; then
  echo "desligar_ps2: o ps2tela instalado não tem --sinal (rode o instalar.sh do AUTOMACAO_PS2); sem conferir" >&2
  exit 0
fi
for tentativa in 1 2; do
  sleep 8
  if ! timeout 40 ps2tela --sinal >/dev/null 2>&1; then exit 0; fi   # "nao": sem imagem = desligado
  echo "desligar_ps2: ainda há imagem do PS2 (tentativa $tentativa); off de novo" >&2
  ps2ctl clear >/dev/null 2>&1; ps2ctl off >/dev/null 2>&1
done
sleep 8
timeout 40 ps2tela --sinal >/dev/null 2>&1 || exit 0
echo "desligar_ps2: o PS2 continua ligado depois de 3 tentativas — desligue à mão" >&2
exit 3
