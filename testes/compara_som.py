#!/usr/bin/env python3
"""Compara o som de referencia (32 kHz, DSP exato) com o novo (48 kHz, vozes no SPU2).

Uso: python3 testes/compara_som.py referencia_32k.wav novo_48k.wav
Le os dois WAV estereo de 16 bits, reamostra o de 48 kHz para 32 kHz (interpolacao linear),
alinha pelo inicio (sem deslocamento) e imprime, por janela de 1 segundo, o RMS de cada um
em dB e a diferenca, e no fim a correlacao global de cada canal. So biblioteca padrao.
"""
import array
import math
import sys
import wave

TAXA = 32000


def le_wav(caminho):
    with wave.open(caminho, "rb") as w:
        if w.getsampwidth() != 2 or w.getnchannels() != 2:
            sys.exit("%s: precisa ser estereo de 16 bits" % caminho)
        taxa = w.getframerate()
        dados = array.array("h")
        dados.frombytes(w.readframes(w.getnframes()))
        if sys.byteorder == "big":
            dados.byteswap()
    return taxa, [dados[0::2], dados[1::2]]


def reamostra(canal, taxa_de, taxa_para):
    """Interpolacao linear."""
    if taxa_de == taxa_para:
        return list(canal)
    n = len(canal)
    saida_n = n * taxa_para // taxa_de
    passo = taxa_de / taxa_para
    saida = []
    for i in range(saida_n):
        p = i * passo
        j = int(p)
        f = p - j
        a = canal[j]
        b = canal[j + 1] if j + 1 < n else a
        saida.append(a + (b - a) * f)
    return saida


def rms_db(x):
    if not x:
        return -120.0
    e = sum(v * v for v in x) / len(x)
    if e <= 0:
        return -120.0
    return max(-120.0, 10.0 * math.log10(e / (32768.0 * 32768.0)))


def correlacao(a, b):
    n = min(len(a), len(b))
    if n == 0:
        return 0.0
    ma = sum(a[:n]) / n
    mb = sum(b[:n]) / n
    sab = saa = sbb = 0.0
    for i in range(n):
        da = a[i] - ma
        db = b[i] - mb
        sab += da * db
        saa += da * da
        sbb += db * db
    if saa <= 0 or sbb <= 0:
        return 0.0
    return sab / math.sqrt(saa * sbb)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    taxa_r, ref = le_wav(sys.argv[1])
    taxa_n, novo = le_wav(sys.argv[2])
    ref = [reamostra(c, taxa_r, TAXA) for c in ref]
    novo = [reamostra(c, taxa_n, TAXA) for c in novo]
    n = min(len(ref[0]), len(novo[0]))
    print("taxas: referencia %d Hz, novo %d Hz; comparando %.2f s a %d Hz"
          % (taxa_r, taxa_n, n / TAXA, TAXA))
    print("%6s | %9s %9s %8s | %9s %9s %8s" % ("seg", "refL dB", "novoL dB", "dif", "refR dB", "novoR dB", "dif"))
    for ini in range(0, n, TAXA):
        fim = min(ini + TAXA, n)
        lin = []
        for c in range(2):
            a = rms_db(ref[c][ini:fim])
            b = rms_db(novo[c][ini:fim])
            lin += [a, b, b - a]
        print("%6d | %9.1f %9.1f %+8.1f | %9.1f %9.1f %+8.1f" % ((ini // TAXA,) + tuple(lin)))
    print("correlacao global: L = %.4f, R = %.4f"
          % (correlacao(ref[0][:n], novo[0][:n]), correlacao(ref[1][:n], novo[1][:n])))


if __name__ == "__main__":
    main()
