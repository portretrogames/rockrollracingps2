#!/usr/bin/env python3
"""Resume o CSV do rgmon (kit/ferramentas/rgmon.py --csv): acha a janela de corrida (PPU>GS
alto e estavel) e imprime media/pior por secao, quadros > 17,5 ms e falhas de cache.
Uso: python3 testes/analisar_monitor.py testes/monitor_rnrr.csv [inicio fim]"""
import csv, sys, statistics as st

arq = sys.argv[1]
nomes = ["resto", "65816", "PPU>GS", "som", "espera", "apresenta", "audsrv", "camada"]
lin = list(csv.DictReader(open(arq)))[1:]  # 1o registro = boot inteiro
q = [float(r["quadro_ms"]) for r in lin]
ppu = [float(r["secao2_ms"]) for r in lin]

# janela de corrida: ultimo trecho continuo com media movel de PPU>GS >= 2,5 ms
N = 60
mm = [st.mean(ppu[max(0, i - N):i + 1]) for i in range(len(ppu))]
fim = max(i for i, v in enumerate(mm) if v >= 2.5)
ini = fim
while ini > 0 and mm[ini - 1] >= 2.5:
    ini -= 1
ini += N  # descarta a borda da media movel (carregamento)
if len(sys.argv) > 2:
    ini, fim = int(sys.argv[2]), int(sys.argv[3])
jan = lin[ini:fim + 1]
print(f"registros={len(lin)} janela={ini}..{fim} ({len(jan)} quadros, {len(jan)/60:.1f} s)")
qj = [float(r["quadro_ms"]) for r in jan]
print(f"quadro: media={st.mean(qj):.2f} ms  pior={max(qj):.2f} ms  "
      f">17,5ms={sum(v > 17.5 for v in qj)} ({100*sum(v > 17.5 for v in qj)/len(qj):.2f}%)  "
      f">33ms={sum(v > 33.4 for v in qj)}")
qs = sorted(qj)
print(f"p50={qs[len(qs)//2]:.2f} p99={qs[int(len(qs)*.99)]:.2f} p99.9={qs[int(len(qs)*.999)]:.2f}")
for k, n in enumerate(nomes):
    v = [float(r[f"secao{k}_ms"]) for r in jan]
    vs = sorted(v)
    print(f"  {n:10s} media={st.mean(v):6.2f}  p99={vs[int(len(vs)*.99)]:6.2f}  pior={max(v):6.2f}")
ocup = [float(r["quadro_ms"]) - float(r["secao4_ms"]) for r in jan]
print(f"ocupado (quadro - espera): media={st.mean(ocup):.2f} pior={max(ocup):.2f}")
for c in ("pcr0", "pcr1"):
    v = [int(r[c]) for r in jan]
    print(f"  {c}: media={st.mean(v):.0f}/quadro  pior={max(v)}")
# quadros lentos: o que cresceu
lentos = [r for r in jan if float(r["quadro_ms"]) > 17.5]
if lentos:
    print("quadros lentos (media por secao):")
    for k, n in enumerate(nomes):
        print(f"  {n:10s} {st.mean(float(r[f'secao{k}_ms']) for r in lentos):6.2f}")
    piores = sorted(lentos, key=lambda r: -float(r["quadro_ms"]))[:5]
    for r in piores:
        print("  seq", r["seq"], r["quadro_ms"], " ".join(f"{nomes[k]}={float(r[f'secao{k}_ms']):.1f}" for k in range(8)))
