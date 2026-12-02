#!/bin/bash
# Monta o pacote de lancamento: ../PACOTE/RNRR_PS2_<versao>.zip
# Uso: bash pacote/montar_pacote.sh v0.1
# Compila o RNRR.ELF com a versao, gera as imagens do OPL e junta LEIA-ME, licencas,
# APPS/RNRR (ELF, title.cfg, TRAPACAS.TXT) e ART. A ROM nunca entra: o script recusa
# qualquer .sfc/.smc/.zip/.iso ou arquivo do tamanho da ROM dentro do pacote.
set -euo pipefail
AQUI="$(cd "$(dirname "$0")/.." && pwd)"
V="${1:?uso: montar_pacote.sh vX.Y}"
case "$V" in v[0-9]*) ;; *) echo "versao deve comecar com v e um numero (ex. v0.1)"; exit 1;; esac
NOME="RNRR_PS2_$V"
SAIDA="$AQUI/../PACOTE"
TMP="$(mktemp -d /tmp/rnrr_pacote.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
P="$TMP/$NOME"
mkdir -p "$P/APPS/RNRR" "$P/ART" "$P/Licencas" "$SAIDA"

[ -z "$(git -C "$AQUI" status --porcelain)" ] || echo "AVISO: ha mudancas nao commitadas; o pacote leva o que esta no disco."
VERSAO="$V" bash "$AQUI/testes/compilar_port_ps2.sh" >/dev/null
cp "$AQUI/../ELF OU ISO TESTE/APPS/RNRR/RNRR.ELF" "$P/APPS/RNRR/"
cp "$AQUI/pacote/title.cfg" "$AQUI/pacote/TRAPACAS.TXT" "$P/APPS/RNRR/"
python3 "$AQUI/ps2/ferramentas/gerar_art.py" "$P/ART" >/dev/null
sed "s/@VERSAO@/$V/" "$AQUI/pacote/LEIA-ME.txt" > "$P/LEIA-ME.txt"
cp "$AQUI/LICENSE" "$AQUI/THIRD-PARTY-NOTICES.txt" "$P/"
cp "$AQUI/nucleo/v10_2_audio/SNES9X-LICENSE.txt" "$P/"
cp "$AQUI"/ps2/licencas/*.txt "$P/Licencas/"

# Nada do jogo no pacote.
proibido="$(find "$P" -type f \( -iname '*.sfc' -o -iname '*.smc' -o -iname '*.zip' -o -iname '*.iso' -o -size 1048576c -o -size 1049088c \))"
if [ -n "$proibido" ]; then echo "ERRO: arquivo proibido no pacote:"; echo "$proibido"; exit 1; fi
grep -q "$V" "$P/APPS/RNRR/RNRR.ELF" || { echo "ERRO: o ELF nao tem a versao $V"; exit 1; }

# Fim de linha do Windows nos textos (Bloco de Notas antigo).
for t in "$P"/*.txt "$P"/LICENSE "$P"/Licencas/*.txt; do sed -i 's/\r$//; s/$/\r/' "$t"; done

rm -f "$SAIDA/$NOME.zip"
(cd "$TMP" && zip -qr -X "$SAIDA/$NOME.zip" "$NOME")
echo "Pacote: $SAIDA/$NOME.zip"
(cd "$TMP" && find "$NOME" -type f | sort)
sha256sum "$SAIDA/$NOME.zip"
