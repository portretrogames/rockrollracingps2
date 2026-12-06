#!/bin/bash
# Um modo de video do teste na bancada (kit 0.17.0): compila o ELF de teste com -DKIT_TESTE_VIDEO (e o log
# de desempenho) e roda pelo testes/rodar_port_ps2.sh. Os quatro modos, um depois do outro:
#   kit/ferramentas/bancada/matriz_video.sh -- bash testes/teste_video_bancada.sh
# (o matriz_video.sh passa KIT_TESTE_VIDEO, KIT_TESTE_VIDEO_NOME e KIT_SEM_FOTO). Variaveis: SEG (segundos
# de jogo, padrao 60), BOT (botoes durante o jogo, como no rodar_port_ps2.sh), VERSAO (padrao "teste").
# Sai com 1 se o jogo parou, se o log nao tem a linha do modo ou se a media de passos por segundo ficou
# abaixo de 59 (decisao do Guilherme: nesse caso parar e avisar; nao trocar sozinho para o compativel).
# Depois do teste o RNRR.ELF e o RNRR_LOG.ELF da pasta de teste sao os de teste: compile de novo sem
# PS2_OPT para voltar aos de verdade.
set -euo pipefail
AQUI="$(cd "$(dirname "$0")/.." && pwd)"
[[ "${KIT_TESTE_VIDEO:-}" =~ ^[0-3]$ ]] || { echo "KIT_TESTE_VIDEO (0 a 3) vem do matriz_video.sh"; exit 2; }
MODOS=(480p43 480p169 240p43 480i43)   # os nomes do kit/teste_video.h (o que o ELF escreve no log)
NOME="${MODOS[$KIT_TESTE_VIDEO]}"
PS2_OPT="-DKIT_TESTE_VIDEO=$KIT_TESTE_VIDEO -DRNRR_PERF_LOG" VERSAO="${VERSAO:-teste}" \
  bash "$AQUI/testes/compilar_port_ps2.sh" > "/tmp/rnrr_compila_$NOME.txt" 2>&1 \
  || { tail -20 "/tmp/rnrr_compila_$NOME.txt"; exit 1; }
SAIDA="$(bash "$AQUI/testes/rodar_port_ps2.sh" "${SEG:-60}" "$NOME" "${BOT:-}" 2>&1 | tee /dev/stderr | tail -1)"
PASTA="${SAIDA#fotos e log em: }"
LOG="$PASTA/log.txt"
[ -f "$LOG" ] || { echo "sem log ($LOG)"; exit 1; }
grep -q "teste de video: $NOME" "$LOG" || { echo "o log nao tem 'teste de video: $NOME'"; exit 1; }
if grep -qE 'parou|Exception|EPC' "$LOG"; then echo "o jogo parou (veja $LOG)"; exit 1; fi
# media dos "REAL x.y PASSOS/S" (uma linha por 60 passos; a primeira mede desde a partida e fica de fora)
# (|| true: sem nenhuma linha o grep sai com 1 e o pipefail pararia o script antes da mensagem)
MEDIA="$( { grep -o 'REAL [0-9.]* PASSOS/S' "$LOG" || true; } | awk 'NR > 1 { s += $2; n++ } END { if (n) printf "%.1f", s / n; else print 0 }')"
echo "$NOME: $MEDIA passos/s em media; $( { grep -m1 'tema: cena' "$LOG" || echo 'sem a linha do tema'; } | sed 's/^.*RNRR: //')"
awk -v m="$MEDIA" 'BEGIN { exit !(m >= 59) }' || { echo "ABAIXO DE 59 passos/s: parar e avisar o Guilherme"; exit 1; }
