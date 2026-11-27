#!/usr/bin/env python3
"""Compara dois arquivos de som do bench (RNRR_PCM=arquivo; s16 estereo, 32 kHz).
Uso: compara_pcm.py referencia.pcm teste.pcm [segundos_por_trecho=5]
Mostra, por trecho: relacao sinal/ruido (dB), maior diferenca e o atraso (em amostras,
-64..64) que melhor alinha os dois. Sem numpy."""
import sys, struct, math, array

def le(n):
    a = array.array('h'); a.frombytes(open(n, 'rb').read()); return a

ref, tst = le(sys.argv[1]), le(sys.argv[2])
seg = float(sys.argv[3]) if len(sys.argv) > 3 else 5.0
n = min(len(ref), len(tst)) // 2
passo = int(seg * 32000)
print(f"amostras: ref {len(ref)//2}, teste {len(tst)//2}")
pior = 1e9
for ini in range(0, n - 128, passo):
    fim = min(n - 64, ini + passo)
    melhor = None
    for atraso in range(-64, 65, 1):
        e = s = 0
        for i in range(ini + 64, fim, 7):   # amostragem (a cada 7) para ser rapido
            j = i + atraso
            for c in (0, 1):
                a = ref[2*i + c]; b = tst[2*j + c]
                s += a * a; e += (a - b) * (a - b)
        if melhor is None or e < melhor[0]: melhor = (e, s, atraso)
    e, s, atraso = melhor
    snr = 99.0 if e == 0 else (10 * math.log10(s / e) if s else -99.0)
    maxd = max(abs(ref[2*i + c] - tst[2*(i + atraso) + c]) for i in range(ini + 64, fim) for c in (0, 1))
    pior = min(pior, snr)
    print(f"{ini/32000:6.1f}-{fim/32000:6.1f} s: SNR {snr:6.1f} dB, maior diferenca {maxd:5d}, atraso {atraso:+d}")
print(f"pior trecho: {pior:.1f} dB")
