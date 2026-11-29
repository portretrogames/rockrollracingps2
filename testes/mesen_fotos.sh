#!/bin/bash
# Fotos de referencia do jogo no Mesen (emulador de SNES) em quadros escolhidos, para comparar com
# o port no PS2 (CLAUDE.md, regra 16). Roda sem janela (Xvfb, modo testRunner do Mesen) com uma
# copia da configuracao em /tmp (a do usuario fica como esta; a copia libera a escrita de arquivos
# pelo script Lua). A ROM e lida de ../ROM e nao e copiada.
# Uso: bash testes/mesen_fotos.sh <pasta de saida> <quadro> [quadro...]
#   ex.: bash testes/mesen_fotos.sh "../ELF OU ISO TESTE/resultados_video/mesen" 2400 2700 3000
# Saida: mesen_<quadro>.png (256x224) e mesen_<quadro>_x3.png (ampliada) na pasta.
set -euo pipefail
AQUI="$(cd "$(dirname "$0")/.." && pwd)"
ROM="$AQUI/../ROM/Rock N' Roll Racing (USA).sfc"
MESEN="${MESEN:-$HOME/.local/bin/mesen}"
[ $# -ge 2 ] || { echo "uso: $0 <pasta> <quadro> [quadro...]"; exit 1; }
SAI="$(mkdir -p "$1" && cd "$1" && pwd)"; shift
TMP="$(mktemp -d /tmp/rnrr_mesen.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
cp -r "$HOME/.config/MesenCE" "$TMP/" && rm -f "$TMP/MesenCE/mesen.lock"
sed -i 's/"AllowIoOsAccess": *false/"AllowIoOsAccess": true/' "$TMP/MesenCE/settings.json"
ALVOS=""; ULTIMO=0
for q in "$@"; do ALVOS="$ALVOS[$q]=true,"; [ "$q" -gt "$ULTIMO" ] && ULTIMO=$q; done
cat > "$TMP/fotos.lua" <<LUA
local quadro = 0
local alvos = { $ALVOS }
emu.addEventCallback(function()
  quadro = quadro + 1
  if alvos[quadro] then
    local f = io.open("$SAI/mesen_" .. quadro .. ".png", "wb")
    f:write(emu.takeScreenshot()); f:close()
  end
  if quadro >= $ULTIMO then emu.stop(0) end
end, emu.eventType.endFrame)
LUA
XDG_CONFIG_HOME="$TMP" timeout 300 xvfb-run -a "$MESEN" --testRunner --doNotSaveSettings --timeout=240 \
  "$ROM" "$TMP/fotos.lua" > "$TMP/saida.txt" 2>&1 || { tail -5 "$TMP/saida.txt"; echo "o Mesen falhou"; exit 1; }
python3 - "$SAI" "$@" <<'PY'
import sys
from PIL import Image
pasta = sys.argv[1]
for q in sys.argv[2:]:
    im = Image.open("%s/mesen_%s.png" % (pasta, q)).convert("RGB")
    im.resize((im.size[0] * 3, im.size[1] * 3), Image.NEAREST).save("%s/mesen_%s_x3.png" % (pasta, q))
    print("mesen_%s.png" % q, im.size)
PY
