#!/bin/bash
# Teste de sincronia na bancada: PS2 (build/sinc_ps2/sinc.elf) x PC (build/sinc_pc/sinc) pela internet
# (jogo.retrogamesbr.com.br). Mostra o resultado dos dois lados (o do PS2 chega pela sala SINCRES).
# Uso: bash testes/rede/rodar_sinc.sh [atraso] [quadros]      (padrão 3 e 3600)
# A ROM vai para o host: numa cópia temporária, apagada no fim; nunca fica no git.
set -uo pipefail
AQUI="$(cd "$(dirname "$0")/../.." && pwd)"
ATRASO="${1:-3}"; QUADROS="${2:-3600}"
T="$(mktemp -d /tmp/rnrr_sinc.XXXXXX)"
trap 'rm -rf "$T"' EXIT
cp "$AQUI/../ROM/Rock N' Roll Racing (USA).sfc" "$T/rom.sfc"
echo "$ATRASO $QUADROS" > "$T/sinc.txt"
cat > "$T/ouvir.py" <<'EOF'
import asyncio, time, websockets
# O servidor fecha sala parada há 2 minutos: entra de novo até o PS2 mandar o resultado (até 10 min).
async def main():
    fim = time.monotonic() + 600
    while time.monotonic() < fim:
        try:
            async with websockets.connect("ws://jogo.retrogamesbr.com.br/sala/SINCRES") as ws:
                while True:
                    m = await asyncio.wait_for(ws.recv(), timeout=fim - time.monotonic())
                    if not isinstance(m, str) and m[:1] == b"R":
                        print(m[1:].decode(errors="replace"), flush=True); return
        except Exception:
            await asyncio.sleep(1)
    print("sem resultado do PS2", flush=True)
asyncio.run(main())
EOF
PY=/tmp/wsenv/bin/python
"$PY" -u "$T/ouvir.py" > "$T/ps2.txt" 2>&1 &
OUV=$!
"$AQUI/build/sinc_pc/sinc" "$T/rom.sfc" jogo.retrogamesbr.com.br 80 SINC "$QUADROS" 2222 "$ATRASO" > "$T/pc.txt" 2>&1 &
PC=$!
SEG=$(( QUADROS / 60 + 150 ))
timeout $(( SEG + 200 )) rgforge console "$AQUI/build/sinc_ps2/sinc.elf" --com "$T/rom.sfc" --com "$T/sinc.txt" \
  --seg "$SEG" --saida "$T/tela.png" > "$T/rgforge.txt" 2>&1
wait "$PC"; sleep 3; kill "$OUV" 2>/dev/null; wait "$OUV" 2>/dev/null
echo "== atraso $ATRASO, $QUADROS quadros"
echo "PC : $(tail -1 "$T/pc.txt")"
echo "PS2: $(tail -1 "$T/ps2.txt")"
grep -E "TELA:" "$T/rgforge.txt" | tail -1
