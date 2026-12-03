#!/usr/bin/env python3
"""Resume o CSV do rgmon (kit/ferramentas/rgmon.py --csv): acha a janela de corrida (PPU>GS
alto e estavel) e imprime media/pior por secao, quadros > 17,5 ms e falhas de cache.
Uso: python3 testes/analisar_monitor.py testes/monitor_rnrr.csv [inicio fim]
(inicio e fim sao indices nos registros depois de tirar o de seq 0, que traz o boot inteiro)."""
import csv, os, re, sys, statistics as st

# desembaracar G (03/12/2026): os nomes e numeros das secoes vem do nucleo/secoes_monitor.h
_h = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "nucleo", "secoes_monitor.h")
_sec = {int(n): (c, s) for n, c, s in re.findall(r'X\((\d+),\s*(\w+),\s*"([^"]*)"\)', open(_h).read())}
if not _sec:
    sys.exit(f"nenhuma secao X(n, SEC_..., \"nome\") em {_h}")
secoes = [(k, _sec[k][1]) for k in sorted(_sec)]   # (numero da coluna, nome): a numeracao pode ter buraco
col = {c: f"secao{k}_ms" for k, (c, _) in _sec.items()}   # constante -> coluna do CSV

if len(sys.argv) not in (2, 4):
    sys.exit(__doc__)
with open(sys.argv[1], newline="") as f:
    lin = [r for r in csv.DictReader(f) if r["seq"] != "0"]   # seq 0 = do boot ao 1o passo

if len(sys.argv) == 4:
    ini, fim = int(sys.argv[2]), int(sys.argv[3])
else:
    # janela de corrida: ultimo trecho continuo com media movel (N quadros) de PPU>GS >= 2,5 ms
    N = 60
    ppu = [float(r[col["SEC_PPU_GS"]]) for r in lin]
    mm = [st.mean(ppu[max(0, i - N + 1):i + 1]) for i in range(len(ppu))]
    altos = [i for i, v in enumerate(mm) if v >= 2.5]
    if not altos:
        sys.exit("nenhum trecho com PPU>GS >= 2,5 ms: passe [inicio fim]")
    fim = altos[-1]
    ini = fim
    while ini > 0 and mm[ini - 1] >= 2.5:
        ini -= 1
    ini = min(ini + N, fim)  # descarta a borda da media movel (carregamento)
jan = lin[ini:fim + 1]
if not jan:
    sys.exit(f"janela {ini}..{fim} vazia (o CSV tem {len(lin)} registros)")
print(f"registros={len(lin)} janela={ini}..{fim} ({len(jan)} quadros, {len(jan)/60:.1f} s)")
qj = [float(r["quadro_ms"]) for r in jan]
lentos_n = sum(v > 17.5 for v in qj)
print(f"quadro: media={st.mean(qj):.2f} ms  pior={max(qj):.2f} ms  "
      f">17,5ms={lentos_n} ({100*lentos_n/len(qj):.2f}%)  >33ms={sum(v > 33.4 for v in qj)}")
qs = sorted(qj)
print(f"p50={qs[len(qs)//2]:.2f} p99={qs[int(len(qs)*.99)]:.2f} p99.9={qs[int(len(qs)*.999)]:.2f}")
for k, n in secoes:
    v = [float(r[f"secao{k}_ms"]) for r in jan]
    vs = sorted(v)
    print(f"  {n:10s} media={st.mean(v):6.2f}  p99={vs[int(len(vs)*.99)]:6.2f}  pior={max(v):6.2f}")
ocup = [float(r["quadro_ms"]) - float(r[col["SEC_ESPERA"]]) for r in jan]
print(f"ocupado (quadro - espera): media={st.mean(ocup):.2f} pior={max(ocup):.2f}")
for c in ("pcr0", "pcr1"):
    v = [int(r[c]) for r in jan]
    print(f"  {c}: media={st.mean(v):.0f}/quadro  pior={max(v)}")
# quadros lentos: o que cresceu
lentos = [r for r in jan if float(r["quadro_ms"]) > 17.5]
if lentos:
    print("quadros lentos (media por secao):")
    for k, n in secoes:
        print(f"  {n:10s} {st.mean(float(r[f'secao{k}_ms']) for r in lentos):6.2f}")
    piores = sorted(lentos, key=lambda r: -float(r["quadro_ms"]))[:5]
    for r in piores:
        print("  seq", r["seq"], r["quadro_ms"], " ".join(f"{n}={float(r[f'secao{k}_ms']):.1f}" for k, n in secoes))
