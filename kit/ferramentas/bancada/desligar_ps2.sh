#!/bin/bash
# desligar_ps2.sh — desliga o PS2 da bancada e CONFERE pela captura (kit 0.9.1, 03/12/2026).
# O "ps2ctl off" só diz que a placa ps2bot segurou o botão; duas vezes no dia 03/12 o PS2 do RnRR ficou ligado
# e foi desligado à mão. Aqui: off, espera, pergunta à captura se ainda há imagem do PS2 (ps2tela --sinal: a
# UGREEN mostra "No Signal" com o console desligado); se houver, tenta de novo.
# Só a resposta "nao" conta como desligado; erro ou demora do ps2tela = não deu para saber (tenta de novo).
# Saída: 0 desligado; 3 continua ligado ou não deu para conferir (com o motivo).
# Use com a trava da bancada já pega por quem chamou (não pega de novo).
set -uo pipefail
# 0.9.3: o "off" da ps2bot segura o botão — com o PS2 JÁ desligado, isso LIGA o console (visto no PS2 real).
# Por isso, com --sinal disponível, primeiro confere; só manda o off se houver imagem.
sinal() { timeout 40 ps2tela --sinal 2>/dev/null | tail -n 1; }
tem_sinal=0
grep -q -- '--sinal' "$(command -v ps2tela 2>/dev/null || echo /nao/existe)" 2>/dev/null && tem_sinal=1
if [ "$tem_sinal" = 1 ] && [ "$(sinal)" = nao ]; then exit 0; fi   # já desligado: não mexe
off_ok=1
ps2ctl off >/dev/null 2>&1 || { off_ok=0; echo "desligar_ps2: ps2ctl off falhou (placa?)" >&2; }
if [ "$tem_sinal" = 0 ]; then
  echo "desligar_ps2: o ps2tela instalado não tem --sinal (rode o instalar.sh do AUTOMACAO_PS2); sem conferir" >&2
  [ "$off_ok" = 1 ] && exit 0 || exit 3
fi
for tentativa in 1 2 3; do
  sleep 8
  r="$(sinal)"
  [ "$r" = nao ] && exit 0
  if [ "$r" = sim ]; then
    echo "desligar_ps2: ainda há imagem do PS2 (tentativa $tentativa)" >&2
  else
    echo "desligar_ps2: não deu para conferir pela captura (resposta: '${r}', tentativa $tentativa)" >&2
  fi
  [ "$tentativa" = 3 ] && break
  ps2ctl clear >/dev/null 2>&1; ps2ctl off >/dev/null 2>&1
done
echo "desligar_ps2: o PS2 pode ter ficado ligado — confira e desligue à mão" >&2
exit 3
