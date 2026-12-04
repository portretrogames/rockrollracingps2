#!/bin/bash
# Monta um teste para o console pelo criador comum do kit (0.13.0, kit/ferramentas/criador): a pasta
# APPS/RNRR (OPL, aba Aplicativos, ou wLaunchELF) e a ISO para o OPL (CD/RNRR_000.01...iso), com a ROM do
# projeto, mais a página Criar_RockNRollRacing_PS2.html (o jogador escolhe a cópia dele; não tem a ROM).
# Saída: "../ELF OU ISO TESTE/teste_<data>_<versao>/". Tem a ROM: nunca no git, no pacote ou no GitHub.
# Uso: bash pacote/criar_teste.sh [versao]   (padrão: teste-AAAAMMDD; compila o RNRR.ELF com ela)
set -euo pipefail
AQUI="$(cd "$(dirname "$0")/.." && pwd)"
V="${1:-teste-$(date +%Y%m%d)}"
[[ "$V" =~ ^[A-Za-z0-9._-]+$ ]] || { echo "versao invalida: letras, numeros, . _ -"; exit 1; }
ROM="$AQUI/../ROM/Rock N' Roll Racing (USA).sfc"
ELF="$AQUI/../ELF OU ISO TESTE/APPS/RNRR/RNRR.ELF"
D="$AQUI/../ELF OU ISO TESTE/teste_$(date +%Y-%m-%d_%H%M)_$V"
CRIADOR="$AQUI/kit/ferramentas/criador"
[ -f "$ROM" ] || { echo "ERRO: falta a ROM em $ROM"; exit 1; }
[ ! -e "$D" ] || { echo "ERRO: $D ja existe"; exit 1; }
TMP="$(mktemp -d /tmp/rnrr_teste.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
MONITOR=0 PS2_OPT= VERSAO="$V" bash "$AQUI/testes/compilar_port_ps2.sh" > "$TMP/compila.txt" 2>&1 || { cat "$TMP/compila.txt"; exit 1; }
sed "s/@VERSAO@/$V/" "$AQUI/pacote/LEIA-ME.txt" > "$TMP/LEIA-ME.txt"
# O jogo.js com o TRAPACAS.TXT embutido (vai na pasta APPS e na ISO): pacote/jogo_criador.py
python3 "$AQUI/pacote/jogo_criador.py" "$TMP/jogo.js"
node "$CRIADOR/criar.js" --config "$AQUI/ps2/criador/criador.json" --elf "$ELF" --leia-me "$TMP/LEIA-ME.txt" \
  --modo dois --destino "$D" --jogo-js "$TMP/jogo.js" "$ROM"
python3 "$CRIADOR/montar_criador.py" --config "$AQUI/ps2/criador/criador.json" --jogo-js "$TMP/jogo.js" \
  --elf "$ELF" --leia-me "$TMP/LEIA-ME.txt" --versao "$V" --saida "$D/Criar_RockNRollRacing_PS2.html"
md5sum "$ELF" | sed 's|  .*|  RNRR.ELF|' > "$D/md5.txt"
echo "teste em: $D"
