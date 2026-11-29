#!/bin/bash
# Fotos de referencia do jogo no Mesen (emulador de SNES) em quadros escolhidos, para comparar com
# o port no PS2 (CLAUDE.md, regra 16). Roda sem janela (Xvfb, modo testRunner do Mesen) com uma
# configuracao propria em /tmp: so o settings.json do usuario e copiado (a dele fica como esta), com
# a escrita de arquivos pelo script Lua liberada. A ROM e lida no lugar e nao e copiada.
# Uso: bash testes/mesen_fotos.sh <pasta de saida> <quadro> [quadro...]
#   ex.: bash testes/mesen_fotos.sh "../ELF OU ISO TESTE/resultados_video/mesen" 2400 2700 3000
#   ROM= e MESEN= trocam a ROM e o executavel.
# Saida: mesen_<quadro>.png (256x224) e mesen_<quadro>_x3.png (ampliada) na pasta.
set -euo pipefail
AQUI="$(cd "$(dirname "$0")/.." && pwd)"
ROM_PADRAO="$AQUI/../ROM/Rock N' Roll Racing (USA).sfc"   # o apostrofo do nome fora do ${...:-}
ROM="${ROM:-$ROM_PADRAO}"
MESEN="${MESEN:-$HOME/.local/bin/mesen}"
CONF="${XDG_CONFIG_HOME:-$HOME/.config}/MesenCE/settings.json"
[ $# -ge 2 ] || { echo "uso: $0 <pasta> <quadro> [quadro...]"; exit 1; }
[ -f "$ROM" ] || { echo "ROM nao encontrada: $ROM"; exit 1; }
MESEN_EXE="$(command -v "$MESEN" || true)"
[ -n "$MESEN_EXE" ] && [ ! -d "$MESEN_EXE" ] || { echo "Mesen nao encontrado: $MESEN"; exit 1; }
[ -f "$CONF" ] || { echo "abra o Mesen uma vez (falta $CONF)"; exit 1; }
# quadros: inteiros positivos, normalizados (02400 vira 2400); conferidos antes de qualquer coisa
QUADROS=()
for q in "${@:2}"; do
  [[ "$q" =~ ^0*[0-9]{1,7}$ ]] || { echo "quadro invalido: $q"; exit 1; }   # ate 9.999.999 (sem estouro)
  q=$((10#$q))
  if [ "$q" -lt 1 ]; then echo "quadro invalido: $q"; exit 1; fi
  QUADROS+=("$q")
done
SAI="$(mkdir -p "$1" && cd "$1" && pwd)"
TMP="$(mktemp -d /tmp/rnrr_mesen.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP/MesenCE"
python3 - "$CONF" "$TMP/MesenCE/settings.json" <<'PY'
import json, sys
c = json.load(open(sys.argv[1], encoding="utf-8-sig"))   # o Mesen grava com BOM
c.setdefault("Debug", {}).setdefault("ScriptWindow", {})["AllowIoOsAccess"] = True
json.dump(c, open(sys.argv[2], "w", encoding="utf-8"), indent=2)
PY
printf '%s\n' "${QUADROS[@]}" > "$TMP/quadros.txt"
# O Lua le a pasta e os quadros de fora (variavel de ambiente e arquivo): nada do usuario vira codigo.
# Qualquer erro no Lua para o Mesen (senao ele fica rodando ate o timeout).
cat > "$TMP/fotos.lua" <<'LUA'
local function falha(erro) emu.log("ERRO: " .. tostring(erro)); print("ERRO: " .. tostring(erro)); emu.stop(2) end
local pasta, id = os.getenv("RNRR_MESEN_SAIDA"), os.getenv("RNRR_MESEN_ID")
local alvos, ultimo = {}, 0
local ok_ini, erro_ini = pcall(function()
  if not pasta or not id then error("faltam RNRR_MESEN_SAIDA / RNRR_MESEN_ID") end
  for linha in io.lines(os.getenv("RNRR_MESEN_QUADROS")) do
    local q = tonumber(linha); alvos[q] = true; if q > ultimo then ultimo = q end
  end
end)
if not ok_ini then falha(erro_ini); return end
local quadro = 0
local function foto(q)
  local nome = pasta .. "/mesen_" .. q .. ".png"
  local tmp = nome .. "." .. id .. ".tmp"   -- unico por execucao
  local dados = emu.takeScreenshot()
  if type(dados) ~= "string" or #dados == 0 then error("captura vazia no quadro " .. q) end
  local f, erro = io.open(tmp, "wb")
  if not f then error("nao abriu " .. tmp .. ": " .. tostring(erro)) end
  local ok, erro2 = f:write(dados)
  local fechou, erro_f = f:close()
  if not ok or not fechou then os.remove(tmp); error("nao gravou " .. nome .. ": " .. tostring(erro2 or erro_f)) end
  local r, erro3 = os.rename(tmp, nome)
  if not r then os.remove(tmp); error("nao renomeou " .. nome .. ": " .. tostring(erro3)) end
end
emu.addEventCallback(function()
  quadro = quadro + 1
  if alvos[quadro] then
    local ok, erro = pcall(foto, quadro)
    if not ok then falha(erro); return end
  end
  if quadro >= ultimo then emu.stop(0) end
end, emu.eventType.endFrame)
LUA
rc=0
RNRR_MESEN_SAIDA="$SAI" RNRR_MESEN_ID="$$" RNRR_MESEN_QUADROS="$TMP/quadros.txt" XDG_CONFIG_HOME="$TMP" \
  timeout -k 5 200 xvfb-run -a "$MESEN_EXE" --testRunner --enableStdout --doNotSaveSettings --timeout=180 \
  "$ROM" "$TMP/fotos.lua" > "$TMP/saida.txt" 2>&1 || rc=$?
if [ "$rc" -ne 0 ]; then
  msg="$(grep -v 'Uninitialized memory read' "$TMP/saida.txt" | grep -E 'ERRO|rror' | tail -5 || true)"
  [ -n "$msg" ] || msg="$(grep -v 'Uninitialized memory read' "$TMP/saida.txt" | tail -10 || true)"
  printf '%s\n' "$msg"
  [ "$rc" -eq 124 ] || [ "$rc" -eq 137 ] && echo "(tempo esgotado)"
  echo "o Mesen falhou (codigo $rc)"; exit 1
fi
python3 - "$SAI" "${QUADROS[@]}" <<'PY'
import sys
from PIL import Image
pasta = sys.argv[1]
for q in sys.argv[2:]:
    im = Image.open("%s/mesen_%s.png" % (pasta, q)).convert("RGB")
    im.resize((im.size[0] * 3, im.size[1] * 3), Image.NEAREST).save("%s/mesen_%s_x3.png" % (pasta, q))
    print("mesen_%s.png" % q, im.size)
PY
