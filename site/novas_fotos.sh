#!/bin/bash
# Coloca fotos novas no site, já no tamanho certo, e (com --enviar) publica.
#
# Uso:
#   bash site/novas_fotos.sh imagem "Legenda" [imagem "Legenda" ...] [--enviar]
#   bash site/novas_fotos.sh --enviar          (só publica o que já está em site/fotos)
#   bash site/novas_fotos.sh --ver             (abre a página no navegador, sem publicar)
#
# Exemplos:
#   bash site/novas_fotos.sh ~/Imagens/foto_tv.jpg "Corrida na TV de tubo" --enviar
#   bash site/novas_fotos.sh print1.png "Tela AJUSTES" print2.png "Loja de carros"
#
# O que faz com cada imagem:
#   - converte para PNG (fotos de celular continuam JPG, que fica bem menor);
#   - imagem pequena do SNES (até 320 de largura, ex.: PPM do bench) vira 1024x768 (4:3,
#     como na TV) sem borrar os pixels;
#   - imagem maior que 1280 de largura diminui para 1280;
#   - grava em site/fotos/ com o próximo número na frente ("06 Corrida na TV de tubo.png").
# A ordem da galeria é a do número; a primeira foto também vai no topo da página.
# Para tirar uma foto, apague o arquivo de site/fotos; para mudar a ordem ou a legenda,
# renomeie o arquivo. Depois: bash site/novas_fotos.sh --enviar
#
# Sem este script também dá: no GitHub, abra a pasta site/fotos, "Add file" >
# "Upload files", arraste as imagens (o nome do arquivo vira a legenda) e confirme.
# O site se atualiza sozinho em 1 ou 2 minutos.
#
# Precisa do ImageMagick (magick ou convert). --enviar faz commit só de site/fotos e push.
set -euo pipefail
AQUI="$(cd "$(dirname "$0")/.." && pwd)"
FOTOS="$AQUI/site/fotos"
mkdir -p "$FOTOS"

IM=""; ID=""   # ImageMagick 7 (magick) ou 6 (convert + identify)
if command -v magick >/dev/null; then IM=magick; ID="magick identify"
elif command -v convert >/dev/null && command -v identify >/dev/null; then IM=convert; ID=identify; fi

ENVIAR=0; VER=0; ARGS=()
for a in "$@"; do
  case "$a" in
    --enviar) ENVIAR=1 ;;
    --ver) VER=1 ;;
    -h|--help) sed -n '2,27p' "$0"; exit 0 ;;
    *) ARGS+=("$a") ;;
  esac
done
if (( ${#ARGS[@]} % 2 )); then
  echo "Cada imagem precisa de uma legenda: imagem \"Legenda\" (veja --help)." >&2; exit 2
fi

proximo() {
  local n=0 f b
  for f in "$FOTOS"/*; do
    [ -e "$f" ] || continue
    b="$(basename "$f")"
    if [[ "$b" =~ ^([0-9]+) ]] && (( 10#${BASH_REMATCH[1]} > n )); then n=$((10#${BASH_REMATCH[1]})); fi
  done
  printf '%02d' $((n + 1))
}

ADICIONADAS=()
for ((i = 0; i < ${#ARGS[@]}; i += 2)); do
  ORIG="${ARGS[i]}"; LEG="${ARGS[i+1]}"
  [ -f "$ORIG" ] || { echo "Não achei a imagem: $ORIG" >&2; exit 1; }
  [ -n "$IM" ] || { echo "Falta o ImageMagick: sudo apt install imagemagick" >&2; exit 1; }
  LEG="${LEG//\//-}"   # barra não pode ir no nome do arquivo
  EXT="png"; case "${ORIG,,}" in *.jpg|*.jpeg) EXT="jpg" ;; esac
  LARG="$($ID -format '%w' "$ORIG[0]")"
  DEST="$FOTOS/$(proximo) $LEG.$EXT"
  if (( LARG <= 320 )); then
    # quadro do SNES (256x224): 4x sem borrar e depois 4:3, como aparece na TV
    $IM "$ORIG[0]" -filter point -resize 400% -filter Triangle -resize '1024x768!' -strip "$DEST"
  elif (( LARG > 1280 )); then
    $IM "$ORIG[0]" -auto-orient -resize 1280x -strip -quality 88 "$DEST"
  else
    $IM "$ORIG[0]" -auto-orient -strip -quality 88 "$DEST"
  fi
  echo "Nova foto: site/fotos/$(basename "$DEST")"
  ADICIONADAS+=("$DEST")
done

python3 "$AQUI/site/listar_fotos.py" "$AQUI/site"

if (( VER )); then
  echo "Abrindo http://localhost:8765 (Ctrl+C para fechar)"
  ( sleep 1; xdg-open "http://localhost:8765" >/dev/null 2>&1 || true ) &
  cd "$AQUI/site" && exec python3 -m http.server 8765 --bind 127.0.0.1
fi

if (( ENVIAR )); then
  cd "$AQUI"
  git add -A -- site/fotos
  if ! git diff --cached --quiet -- site/fotos; then
    git commit -q -m "Site: fotos atualizadas" -- site/fotos
  fi
  git fetch -q origin 2>/dev/null || true
  PEND="$(git log --oneline "@{upstream}..HEAD" 2>/dev/null || git log --oneline -1)"
  if [ -z "$PEND" ]; then
    echo "Nada novo para enviar."
  else
    echo "Vai para o GitHub:"; echo "$PEND"
    git push -q origin HEAD
    echo "Enviado. O site se atualiza em 1 ou 2 minutos."
  fi
elif (( ${#ADICIONADAS[@]} )); then
  echo "Para publicar: bash site/novas_fotos.sh --enviar   (ou veja antes com --ver)"
fi
