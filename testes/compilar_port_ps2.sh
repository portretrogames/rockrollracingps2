#!/bin/bash
# Compila o port (ps2/ + o nucleo) para o PS2: o RNRR.ELF de verdade, com video,
# som, controle e telas (o bench e o compilar_bench_ps2.sh).
# Saida: build/port_ps2/game.elf e game_log.elf (com simbolos) e, em "../ELF OU ISO TESTE/APPS/RNRR/",
# RNRR.ELF (sem log) e RNRR_LOG.ELF (com log; ps2/log.h)
# Os dois sem simbolos. A ROM nunca e copiada: o jogador poe RNRR.SFC na pasta APPS/RNRR.
# Variaveis: OPT (padrao -O3 no nucleo; a camada ps2/ usa -O2, como o Mario),
#   VERSAO (padrao "dev"), JOBS (padrao nproc), PS2_OPT (-D... so da camada ps2/, para testes).
set -euo pipefail
AQUI="$(cd "$(dirname "$0")/.." && pwd)"
[ "${BASE:-0}" = 1 ] && { echo "BASE=1 so serve para o bench"; exit 1; }
source "$AQUI/testes/fontes_nucleo.sh"
ambiente_ps2   # testes/fontes_nucleo.sh
GSKIT="${GSKIT:-$PS2DEV/gsKit}"
OPT="${OPT:--O3}"; JOBS="${JOBS:-$(nproc)}"; VERSAO="${VERSAO:-dev}"
SAI="$AQUI/build/port_ps2"
DESTINO="$AQUI/../ELF OU ISO TESTE/APPS/RNRR"
# MONITOR=1 (03/12/2026, so para medir): o monitor de desempenho do kit 0.7.0 (kit/include/kit/monitor.h,
# -DKIT_MONITOR, kit/src/monitor.c + ps2dev9/netman/smap/ps2ip-nm/rgmon.irx embutidos) num ELF de
# TESTE a parte: so sai o RNRR_MON.ELF (com log); RNRR.ELF e RNRR_LOG.ELF nao sao tocados. Objetos
# em build/port_ps2_mon. No PC: python3 kit/ferramentas/rgmon.py.
MONITOR="${MONITOR:-0}"
[ "$MONITOR" = 1 ] && SAI="$AQUI/build/port_ps2_mon"
mkdir -p "$SAI/o" "$SAI/irx" "$DESTINO"

PS2INC=(-I"$PS2SDK/ee/include" -I"$PS2SDK/common/include" -I"$PS2SDK/ports/include" -I"$GSKIT/include")
# O port usa o modo quadro (nucleo/quadro.c); EXATO=1 volta ao nucleo ciclo a ciclo.
[ "${EXATO:-0}" = 1 ] || OPT="$OPT -DRNRR_QUADRO"
# Som: desde a v4k (decisao do Guilherme, 01/12/2026) o padrao e o DSP do SNES inteiro no EE (som
# igual ao do SNES). SOM_SPU2=1 usa as vozes de hardware do SPU2 (v4a: nucleo/v10_2_audio/spu2,
# ps2/som_spu2.c, ps2/audsrv/src/snes.c), mais leve e com o som diferente.
# O nome antigo SOM_EXATO=0/1 so vale quando SOM_SPU2 nao foi dado (SOM_SPU2 tem prioridade).
if [ -z "${SOM_SPU2:-}" ] && [ -n "${SOM_EXATO:-}" ]; then
  if [ "$SOM_EXATO" = 1 ]; then SOM_SPU2=0; else SOM_SPU2=1; fi
fi
SOM_SPU2="${SOM_SPU2:-0}"
[ "$SOM_SPU2" = 1 ] && OPT="$OPT -DRNRR_SOM_SPU2"
FL_MON=(); [ "$MONITOR" = 1 ] && FL_MON=(-DKIT_MONITOR)
# desembaracar C (kit 0.9.3): o port usa o kit/include (iop, controle, cartao, relogio) em todas as versoes
FL_NUCLEO=(-D_EE -G0 $OPT -DSC_SMP_AOT=1 "${PS2INC[@]}" "${INC[@]}" -I"$AQUI/kit/include" ${FL_MON[@]+"${FL_MON[@]}"})
FL_PS2=(-D_EE -G0 -O2 $([ "${EXATO:-0}" = 1 ] || echo -DRNRR_QUADRO) $([ "$SOM_SPU2" = 1 ] && echo -DRNRR_SOM_SPU2 || true) -fno-strict-aliasing -fwrapv -Wall -Wextra -Wno-unknown-pragmas
        -DRNRR_VERSAO="\"$VERSAO\"" "${PS2INC[@]}" "${INC[@]}" -I"$AQUI/ps2" -I"$AQUI/kit/snes" -I"$AQUI/kit/snes/compat" -I"$AQUI/ps2/arquivos"
        -I"$AQUI/ps2/audsrv/include" -I"$AQUI/kit/include" ${FL_MON[@]+"${FL_MON[@]}"})

# audsrv: sai do codigo em ps2/audsrv (PS2SDK com o volume do PCM corrigido, LEIA-ME.txt de la).
# Caminhos relativos: o make nao aceita os espacos do caminho do projeto.
make -s -C "$AQUI/ps2/audsrv" IOP_BIN="../../${SAI#"$AQUI/"}/irx/audsrv.irx" \
  IOP_OBJS_DIR="../../${SAI#"$AQUI/"}/irx/audsrv_obj/" >/dev/null
# FileSiz do LOAD multiplo de 4 (conferencia do kit); reprovado e apagado, para o proximo make refazer
python3 "$AQUI/kit/ferramentas/confere_irx.py" "$SAI/irx/audsrv.irx" || { rm -f "$SAI/irx/audsrv.irx"; exit 1; }
# Os outros modulos do IOP vem do PS2SDK; todos entram no ELF (bin2c), como no Mario.
# A lista (e a ordem de ligacao) e a do ps2/irx_lista.h, a mesma que o main.c declara (desembaracar D).
mapfile -t IRX_LISTA < <(sed -n 's/^[[:space:]]*X(\([A-Za-z0-9_]\{1,\}\)).*/\1/p' "$AQUI/ps2/irx_lista.h")
(( ${#IRX_LISTA[@]} > 0 )) || { echo "ERRO: lista de IRX vazia (ps2/irx_lista.h)"; exit 1; }
IRX_OBJS=()
for n in "${IRX_LISTA[@]}"; do
  src="$PS2SDK/iop/irx/$n.irx"; [ "$n" = audsrv ] && src="$SAI/irx/audsrv.irx"
  [ -f "$src" ] || { echo "ERRO: falta $src"; exit 1; }
  bin2c "$src" "$SAI/irx/$n.c" "${n}_irx" >/dev/null
  mips64r5900el-ps2-elf-gcc -G0 -c "$SAI/irx/$n.c" -o "$SAI/irx/$n.o"
  IRX_OBJS+=("$SAI/irx/$n.o")
done
# Modulos do kit que o port usa sempre (desembaracar C): iop.c (reinicio do IOP e carga dos IRX),
# controle.c e cartao.c. Compilados como o kit.mk compila (-O2), nas tres versoes, depois do monitor.
# Duas copias de cada (kit 0.9.4): KIT_OBJS_LOG com as mensagens (RNRR_LOG.ELF e RNRR_MON.ELF) e KIT_OBJS
# com -DKIT_SEM_PRINTF (o RNRR.ELF de lancamento, sem log; kit/saida.h).
KIT_FONTES=(src/iop.c src/controle.c src/cartao.c src/logo3d.c src/abertura.c src/ajustes.c src/trapacas.c)  # kit 0.11.0: telas comuns (0.21: o tema vai no ajustes.c)
KIT_OBJS=(); KIT_OBJS_LOG=()
mkdir -p "$SAI/irx/sem_printf"
kit_objeto() {   # kit_objeto <src/x.c>: compila kit/<src/x.c> em irx/kit_x.o e irx/sem_printf/kit_x.o
  local b="kit_$(basename "$1" .c).o" fl=(-D_EE -G0 -O2 -Wall ${FL_MON[@]+"${FL_MON[@]}"} -I"$AQUI/kit/include" "${PS2INC[@]}")
  mips64r5900el-ps2-elf-gcc "${fl[@]}" -c "$AQUI/kit/$1" -o "$SAI/irx/$b"
  mips64r5900el-ps2-elf-gcc "${fl[@]}" -DKIT_SEM_PRINTF -c "$AQUI/kit/$1" -o "$SAI/irx/sem_printf/$b"
  KIT_OBJS_LOG+=("$SAI/irx/$b"); KIT_OBJS+=("$SAI/irx/sem_printf/$b")
}
if [ "$MONITOR" = 1 ]; then
  # Fontes e IRX do monitor: a lista e a do kit (kit.mk, alvo kit-lista-monitor, kit 0.9.1), uma linha por
  # item: "fonte src/x.c", "irx_sdk <nome>" (iop/irx do PS2SDK), "irx_kit rgmon" (compilado do kit/iop/rgmon).
  # Caminhos relativos: o make nao aceita os espacos do caminho do projeto.
  mapfile -t MON_LISTA < <(cd "$AQUI" && make -s -f kit/kit.mk KIT_DIR=kit kit-lista-monitor)
  (( ${#MON_LISTA[@]} > 0 )) || { echo "ERRO: lista do monitor vazia (make -f kit/kit.mk kit-lista-monitor)"; exit 1; }
  MON_FONTES=()
  for item in "${MON_LISTA[@]}"; do
    tipo="${item%% *}"; n="${item#* }"
    case "$tipo" in
      fonte) [[ " ${KIT_FONTES[*]} " == *" $n "* ]] || MON_FONTES+=("$n"); continue ;;   # iop.c ja vai sempre
      irx_sdk) src="$PS2SDK/iop/irx/$n.irx" ;;
      irx_kit)
        [ "$n" = rgmon ] || { echo "ERRO: IRX do kit desconhecido na lista do monitor: $n"; exit 1; }
        rel_sai="${SAI#"$AQUI/"}"
        ( cd "$AQUI" && mkdir -p "$rel_sai/irx/rgmon_obj" &&
          make -s -f kit/iop/rgmon/Makefile IOP_BIN="$rel_sai/irx/rgmon.irx" IOP_OBJS_DIR="$rel_sai/irx/rgmon_obj/" \
            IOP_SRC_DIR=kit/iop/rgmon/src/ IOP_INCS="-Ikit/iop/rgmon/src -I$PS2SDK/iop/include -I$PS2SDK/common/include" >/dev/null )
        src="$SAI/irx/rgmon.irx"
        # FileSiz do LOAD multiplo de 4 (senao o IOP do console trava): a conferencia do kit
        python3 "$AQUI/kit/ferramentas/confere_irx.py" "$src" || { rm -f "$src"; exit 1; } ;;
      *) echo "ERRO: item desconhecido na lista do monitor: $item"; exit 1 ;;
    esac
    c="${n//-/_}"   # ps2ip-nm -> ps2ip_nm_irx no C
    [ -f "$src" ] || { echo "ERRO: falta $src"; exit 1; }
    bin2c "$src" "$SAI/irx/$c.c" "${c}_irx" >/dev/null
    mips64r5900el-ps2-elf-gcc -G0 -c "$SAI/irx/$c.c" -o "$SAI/irx/$c.o"
    IRX_OBJS+=("$SAI/irx/$c.o")
  done
  for f in "${MON_FONTES[@]}"; do kit_objeto "$f"; done
fi
for f in "${KIT_FONTES[@]}"; do kit_objeto "$f"; done


# Duas versoes, sempre (pedido do Guilherme, 02/12/2026; ps2/log.h):
#   RNRR.ELF      sem log e sem as ferramentas de teste (a do pacote);
#   RNRR_LOG.ELF  com -DRNRR_COM_LOG: mensagens no PS2LINK, medidor L2+R2+Triangulo, GS/EE L2+R2+L1.
# O nucleo e igual nas duas (compilado uma vez); so a camada ps2/ e compilada duas vezes.
# PS2_OPT vai inteiro so no RNRR_LOG.ELF. No RNRR.ELF so entram as opcoes de funcionamento
# (-DKIT_TESTE_VIDEO=..., kit 0.17, e -DRNRR_GS_DESLIGADO), para a bancada poder testar os dois; as de
# medida (PERF_LOG, MEDE_PARTES, CONTADORES_PORT, PILHA_SPR...) ficam fora dele.
# O antigo -DRNRR_TESTE_VIDEO=2 (480i fixo) virou -DKIT_TESTE_VIDEO=3 (testes/teste_video_bancada.sh).
PS2_OPT_SEM_LOG=()
for x in ${PS2_OPT:-}; do
  case "$x" in
    -DRNRR_TESTE_VIDEO=*) echo "ERRO: -DRNRR_TESTE_VIDEO saiu; use -DKIT_TESTE_VIDEO=<0..3> (kit/teste_video.h)"; exit 1 ;;
    -DKIT_TESTE_VIDEO=*|-DRNRR_GS_DESLIGADO) PS2_OPT_SEM_LOG+=("$x") ;;
    *) echo "aviso: $x so no RNRR_LOG.ELF (o RNRR.ELF fica sem)" ;;
  esac
done
objeto() { local rel="${1#"$AQUI/"}"; rel="${rel%.*}"; echo "$SAI/$2/${rel//\//__}.o"; }
compila() {
  local f="$1" dir="$2" o; o="$(objeto "$f" "$dir")"
  rm -f "$o"
  if [[ "$f" == "$AQUI/ps2/"* || "$f" == "$AQUI/kit/snes/"* ]]; then
    local extra=(${PS2_OPT:-} -DRNRR_COM_LOG); [ "$dir" = o ] && extra=(${PS2_OPT_SEM_LOG[@]+"${PS2_OPT_SEM_LOG[@]}"} -URNRR_COM_LOG)
    mips64r5900el-ps2-elf-gcc -std=gnu11 "${FL_PS2[@]}" "${extra[@]}" -c "$f" -o "$o"     # codigo nosso: com avisos
  elif [[ "$f" == *.cpp ]]; then
    mips64r5900el-ps2-elf-g++ -std=gnu++17 -fno-exceptions -fno-rtti -w "${FL_NUCLEO[@]}" -c "$f" -o "$o"
  else
    mips64r5900el-ps2-elf-gcc -std=gnu11 -w "${FL_NUCLEO[@]}" -c "$f" -o "$o"
  fi
}

# Camada do PS2: todos os .c de ps2/ (menos o modulo do IOP, ps2/audsrv, e as ferramentas) e da
# camada SNES do kit (kit/snes, ps2-port-kit 0.6.0; jogo_snes.h diz o que e do jogo). Ordem de
# ligacao pelo caminho dentro da camada (abertura/intro.c, ..., trapacas.c), a mesma de quando
# tudo estava em ps2/: o ELF saiu identico na mudanca. kit/snes/testes (kit 0.16.0) e a suite de testes do PC:
# fica de fora.
# ps2/rede (online, em teste no ramo "online"): fora do port até a versão online entrar de verdade.
mapfile -t CAMADA < <( { find "$AQUI/ps2" -name '*.c' -not -path "$AQUI/ps2/audsrv/*" -not -path "$AQUI/ps2/ferramentas/*" \
                           -not -path "$AQUI/ps2/rede/*" \
                           | sed "s|^$AQUI/ps2/\(.*\)|\1\t&|"
                         find "$AQUI/kit/snes" -name '*.c' -not -path "$AQUI/kit/snes/testes/*" \
                           | sed "s|^$AQUI/kit/snes/\(.*\)|\1\t&|"; } \
                       | LC_ALL=C sort | cut -f2)
mkdir -p "$SAI/o_log"
OBJS=(); OBJS_LOG=(); PIDS=(); FALHOU=0
TAREFAS=()
for f in "${FONTES_NUCLEO[@]}"; do TAREFAS+=("$f|o"); o="$(objeto "$f" o)"; OBJS+=("$o"); OBJS_LOG+=("$o"); done
for f in "${CAMADA[@]}"; do
  TAREFAS+=("$f|o" "$f|o_log"); OBJS+=("$(objeto "$f" o)"); OBJS_LOG+=("$(objeto "$f" o_log)")
done
for t in "${TAREFAS[@]}"; do
  compila "${t%|*}" "${t##*|}" & PIDS+=($!)
  if (( ${#PIDS[@]} >= JOBS )); then
    for p in "${PIDS[@]}"; do wait "$p" || FALHOU=1; done; PIDS=()
  fi
done
for p in "${PIDS[@]}"; do wait "$p" || FALHOU=1; done
(( FALHOU == 0 )) || { echo "ERRO: algum fonte nao compilou (nada foi ligado)"; exit 1; }

# Liga de dentro de build/port_ps2 com nomes relativos: o LTO das bibliotecas do PS2SDK
# (lto-wrapper) quebra com os espacos do caminho do projeto no -o e nos objetos.
# v3z: o linkfile do port (ps2/linkfile_rnrr.ld): dados em fronteiras de 4 KB (cache de dados do EE).
cp "$AQUI/ps2/linkfile_rnrr.ld" "$SAI/linkfile_rnrr.ld"   # o link roda de dentro de $SAI (espacos no caminho)
liga() {   # liga <saida.elf> <objetos...>
  local saida="$1"; shift
  ( cd "$SAI"
    mips64r5900el-ps2-elf-g++ -Tlinkfile_rnrr.ld -G0 -Wl,--gc-sections,-zmax-page-size=128 \
      -L"$PS2SDK/ee/lib" -L"$PS2SDK/ports/lib" -L"$GSKIT/lib" "${@#"$SAI/"}" \
      -lgskit -ldmakit -ldma -lpatches -lpad -lmc -laudsrv -ldebug -lunzip -lz -lm -o "$saida" )
}
liga game.elf "${OBJS[@]}" "${IRX_OBJS[@]}" "${KIT_OBJS[@]}"            # kit sem printf (lancamento)
liga game_log.elf "${OBJS_LOG[@]}" "${IRX_OBJS[@]}" "${KIT_OBJS_LOG[@]}"
mips64r5900el-ps2-elf-size "$SAI/game.elf" "$SAI/game_log.elf"
if [ "$MONITOR" = 1 ]; then
  mips64r5900el-ps2-elf-strip --strip-all -o "$DESTINO/RNRR_MON.ELF" "$SAI/game_log.elf"
  echo "ELF: $DESTINO/RNRR_MON.ELF ($VERSAO, com log e monitor; so para medir)"
  exit 0
fi
mips64r5900el-ps2-elf-strip --strip-all -o "$DESTINO/RNRR.ELF" "$SAI/game.elf"
mips64r5900el-ps2-elf-strip --strip-all -o "$DESTINO/RNRR_LOG.ELF" "$SAI/game_log.elf"
echo "ELF: $DESTINO/RNRR.ELF ($VERSAO, sem log)"
echo "ELF: $DESTINO/RNRR_LOG.ELF ($VERSAO, com log)"
