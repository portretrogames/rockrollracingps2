#!/usr/bin/env bash
# Verificação rápida do port do Rock n' Roll Racing (rodar dentro de Codigo/):
#   ./check.sh           build do bench (PC e PS2) + regra do CRC (400 e 7.200 quadros) + git
#   ./check.sh rapido    igual, mas só o CRC de 400 quadros (~segundos)
#   SEM_PS2=1 ./check.sh pula a compilação do bench para o PS2 (sem toolchain)
# O que ele NÃO cobre: tempo no console, comportamento do hardware, e o CRC no PS2
# (esse é conferido na bancada com testes/medir_ps2.sh; o PCSX2 e o PC não representam o EE).
# Padrão de CRC: CLAUDE.md regra 9 e nucleo/ORIGEM.md. Mudou o CRC sem decisão do
# Guilherme = erro; com decisão, atualize aqui, na regra 9 e no ORIGEM.md.
set -euo pipefail

MODO="${1:-completo}"
case "$MODO" in completo|rapido) ;; *) echo "uso: $0 [rapido]"; exit 1 ;; esac
[ -f testes/compilar_bench_pc.sh ] || { echo "ERRO: rode dentro de Codigo/"; exit 1; }

ROM="../ROM/Rock N' Roll Racing (USA).sfc"
# CRCs esperados (imagem, som). A imagem e igual ao BASE=1 (runtime original da base). O som mudou
# na v3j (DSP por amostra, decisao registrada no nucleo/ORIGEM.md; base: 400 9003AD58, 7200 6595B005)
# e nao mudou depois (conferido na v3s contra a v3j).
CRC_400_IMG=5D420C16;  CRC_400_SOM=3F79536D
CRC_7200_IMG=D53C3CC4; CRC_7200_SOM=24E29C18

LOG_BUILD=$(mktemp /tmp/rnrr_check_build.XXXXXX)
LOG_BENCH=$(mktemp /tmp/rnrr_check_bench.XXXXXX)
trap 'rm -f "$LOG_BUILD" "$LOG_BENCH"' EXIT

# Build com as flags de diagnóstico zeradas: OPT/PG/BASE vindos do terminal mudam o
# binário (-DRNRR_PERFIL, -DRNRR_CONFERIR, gprof, runtime original...) e falsificariam
# a conferência. Flag nova de diagnóstico entra aqui e na regra 14 do CLAUDE.md.
LIMPO=(env -u OPT -u PG -u BASE)

compila() {  # $1 = rótulo, $2 = script
    if ! "${LIMPO[@]}" bash "$2" > "$LOG_BUILD" 2>&1; then
        awk '/ error|ERRO|FAILED/ { print; if (++n == 20) exit }' "$LOG_BUILD"
        tail -20 "$LOG_BUILD"
        echo "❌ build $1 falhou"
        exit 1
    fi
    # só código nosso (testes/) compila com avisos; awk em vez de grep | head (pipefail)
    AVISOS=$(awk '/warning:/ { n++ } END { print n + 0 }' "$LOG_BUILD")
    echo "✅ build $1 ok, avisos do gcc: $AVISOS"
    if [ "$AVISOS" -gt 0 ]; then
        awk '/warning:/ { print; if (++n == 15) exit }' "$LOG_BUILD"
        echo "❌ avisos novos no código nosso ($1)"
        exit 1
    fi
}

echo "=== 1. Build ==="
compila "PC (build/bench_pc/bench)" testes/compilar_bench_pc.sh
if [ "${SEM_PS2:-0}" = 1 ]; then
    echo "⚠️ build do PS2 pulado (SEM_PS2=1)"
else
    compila "PS2 (build/bench_ps2/bench.elf)" testes/compilar_bench_ps2.sh
fi

echo "=== 2. CRC (regra 9) ==="
[ -f "$ROM" ] || { echo "❌ ROM não encontrada: $ROM"; exit 1; }
confere() {  # $1 = quadros, $2 = imagem esperada, $3 = som esperado
    # sem pasta de PPM nem roteiro ("-"): igual ao padrão da regra 9
    if ! build/bench_pc/bench "$ROM" "$1" - - > "$LOG_BENCH" 2>&1; then
        tail -20 "$LOG_BENCH"; echo "❌ o bench de $1 quadros falhou"; exit 1
    fi
    grep -q '^fim do bench: OK' "$LOG_BENCH" || { tail -20 "$LOG_BENCH"; echo "❌ bench de $1 quadros sem 'fim do bench: OK'"; exit 1; }
    IMG=$(awk '/^imagem: crc/ { print $3 }' "$LOG_BENCH")
    SOM=$(awk '/^som: / { print $NF }' "$LOG_BENCH")
    if [ "$IMG" != "$2" ] || [ "$SOM" != "$3" ]; then
        echo "🚨 CRC diferente em $1 quadros: imagem $IMG (esperado $2), som $SOM (esperado $3)"
        exit 1
    fi
    echo "✅ $1 quadros: imagem $IMG, som $SOM"
}
confere 400 "$CRC_400_IMG" "$CRC_400_SOM"
if [ "$MODO" = completo ]; then
    confere 7200 "$CRC_7200_IMG" "$CRC_7200_SOM"
else
    echo "⚠️ 7.200 quadros pulado (modo rapido); rode ./check.sh inteiro antes de commitar mudança no nucleo/"
fi

echo "=== 2b. Kit (cópia do ps2-port-kit, sem ps1/) ==="
# kit/ é cópia da base PORT RETROGAMES/PS2/ps2-port-kit (kit/ORIGEM.txt); a camada SNES
# (kit/snes: abertura, AJUSTES, ROM/Memory Card, trapaças, reamostragem) se corrige lá e
# se sincroniza com --sem-ps1, nunca aqui. Sem a base (clone do GitHub), só mostra a origem.
BASE_KIT="../../../ps2-port-kit"
if [ -x "$BASE_KIT/ferramentas/sincronizar.sh" ]; then
    "$BASE_KIT/ferramentas/sincronizar.sh" --conferir --sem-ps1 kit || { echo "❌ kit/ diferente da base"; exit 1; }
else
    echo "ℹ️  base ps2-port-kit não encontrada; kit/: $(head -1 kit/ORIGEM.txt 2>/dev/null)"
fi

echo "=== 2c. VRAM do GS por modo de vídeo (kit/ferramentas/vram_orcamento.py) ==="
# Cada modo cabe nos 4 MB e o medido na bancada bate com o modelo (ps2/vram_declaracao.py; o 480p 1280 CT16
# tem só 80 KB livres: textura nova passa por aqui).
python3 kit/ferramentas/vram_orcamento.py ps2/vram_declaracao.py || { echo "❌ VRAM: algum modo não cabe ou o medido mudou"; exit 1; }
echo "✅ VRAM: todos os modos cabem e batem com o medido"

echo "=== 3. Git ==="
# -uall: arquivo dentro de pasta nova aparece com o caminho; cut tira o prefixo de
# status; quotepath=false: acentos sem aspas
STATUS=$(git -c core.quotepath=false status --porcelain -uall) ||
    { echo "❌ git status falhou"; exit 1; }
PROIBIDOS=$(printf '%s\n' "$STATUS" | cut -c4- |
    grep -Ei '\.(sfc|smc|zip|srm|elf|ppm|log|iso|o|a)$|(^|/)(ROM|build|referencia|revisoes)/' || true)
if [ -n "$PROIBIDOS" ]; then
    echo "🚨 arquivo do jogo, binário ou da base no git status:"
    echo "$PROIBIDOS"
    exit 1
fi
echo "✅ nada do jogo no git status"
if [ -n "$STATUS" ]; then
    echo "ℹ️ mudanças ainda não commitadas:"
    printf '%s\n' "$STATUS"
fi
