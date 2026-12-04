#!/bin/bash
# Monta o pacote de lancamento: ../PACOTE/RNRR_PS2_<versao>.zip e o criador
# ../PACOTE/Criar_RockNRollRacing_PS2.html (tambem dentro do zip; o site pega o da release).
# Uso: bash pacote/montar_pacote.sh v0.1
# Compila o RNRR.ELF com a versao (sem PS2_OPT: nada de teste no pacote), gera as imagens do OPL e junta LEIA-ME, licencas,
# APPS/RNRR (ELF, title.cfg, TRAPACAS.TXT) e ART. A ROM nunca entra: o script recusa
# qualquer .sfc/.smc/.zip/.iso ou arquivo do tamanho da ROM dentro do pacote.
set -euo pipefail
AQUI="$(cd "$(dirname "$0")/.." && pwd)"
V="${1:?uso: montar_pacote.sh vX.Y}"
[[ "$V" =~ ^v[0-9]+(\.[0-9]+)*$ ]] || { echo "versao invalida: use v e numeros com ponto (ex. v0.1)"; exit 1; }
NUM="${V#v}"   # o ELF recebe so o numero: a tela de erro ja escreve "v" antes
NOME="RNRR_PS2_$V"
SAIDA="$AQUI/../PACOTE"
TMP="$(mktemp -d /tmp/rnrr_pacote.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
P="$TMP/$NOME"
mkdir -p "$P/APPS/RNRR" "$P/ART" "$P/Licencas" "$SAIDA"
roda() {   # roda quieto; se falhar, mostra a saida
  "$@" > "$TMP/log.txt" 2>&1 || { cat "$TMP/log.txt" >&2; echo "ERRO em: $*" >&2; exit 1; }
}

[ -z "$(git -C "$AQUI" status --porcelain)" ] || echo "AVISO: ha mudancas nao commitadas; o pacote leva o que esta no disco."
PS2_OPT= VERSAO="$NUM" roda bash "$AQUI/testes/compilar_port_ps2.sh"
cp "$AQUI/../ELF OU ISO TESTE/APPS/RNRR/RNRR.ELF" "$P/APPS/RNRR/"
cp "$AQUI/pacote/title.cfg" "$AQUI/pacote/TRAPACAS.TXT" "$P/APPS/RNRR/"
roda python3 "$AQUI/ps2/ferramentas/gerar_art.py" "$P/ART"
sed "s/@VERSAO@/$V/" "$AQUI/pacote/LEIA-ME.txt" > "$P/LEIA-ME.txt"
cp "$AQUI/LICENSE" "$AQUI/THIRD-PARTY-NOTICES.txt" "$P/"
cp "$AQUI/nucleo/v10_2_audio/SNES9X-LICENSE.txt" "$P/"
cp "$AQUI"/ps2/licencas/*.txt "$P/Licencas/"

# Nada do jogo no pacote.
proibido="$(find "$P" -type f \( -iname '*.sfc' -o -iname '*.smc' -o -iname '*.zip' -o -iname '*.iso' -o -size 1048576c -o -size 1049088c \))"
if [ -n "$proibido" ]; then echo "ERRO: arquivo proibido no pacote:"; echo "$proibido"; exit 1; fi
# A linha da tela de erro (ps2/main.c, stop_with) termina na versao: confere o campo inteiro.
strings -n 2 "$P/APPS/RNRR/RNRR.ELF" | grep -Fxq "RETROGAMES  |  ROCK N' ROLL RACING  |  PS2 v$NUM" ||
  { echo "ERRO: o ELF nao tem a versao $NUM"; exit 1; }

# Fim de linha do Windows nos textos para ler no PC (Bloco de Notas antigo). O leitor de
# trapacas aceita \r. O title.cfg fica como esta (e lido pelo OPL).
for t in "$P"/*.txt "$P"/LICENSE "$P"/Licencas/*.txt "$P/APPS/RNRR/TRAPACAS.TXT"; do
  sed -i 's/\r$//; s/$/\r/' "$t"
done

# Criador (pagina que confere a copia do jogador e monta a pasta APPS e/ou a ISO): sem o jogo dentro.
python3 "$AQUI/pacote/jogo_criador.py" "$TMP/jogo.js"
roda python3 "$AQUI/kit/ferramentas/criador/montar_criador.py" --config "$AQUI/ps2/criador/criador.json" \
  --jogo-js "$TMP/jogo.js" --elf "$P/APPS/RNRR/RNRR.ELF" --leia-me "$P/LEIA-ME.txt" --versao "$V" \
  --saida "$P/Criar_RockNRollRacing_PS2.html"

# O zip novo so substitui o anterior depois de pronto.
(cd "$TMP" && zip -qr -X "$TMP/pacote.zip" "$NOME")
mv -f "$TMP/pacote.zip" "$SAIDA/$NOME.zip"
cp "$P/Criar_RockNRollRacing_PS2.html" "$SAIDA/"
echo "Criador: $SAIDA/Criar_RockNRollRacing_PS2.html (asset da release: o site usa)"
echo "Pacote: $SAIDA/$NOME.zip"
(cd "$TMP" && find "$NOME" -type f | sort)
sha256sum "$SAIDA/$NOME.zip"
