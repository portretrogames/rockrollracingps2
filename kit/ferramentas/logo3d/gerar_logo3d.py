#!/usr/bin/env python3
"""Gera src/logo3d_dados.h (logomarca da Retrogames em 3D) a partir da imagem da logo.

    python3 ferramentas/logo3d/gerar_logo3d.py ["ferramentas/logo3d/logo loja retrogames.jpg"] [src/logo3d_dados.h]

O que sai no .h (lido por src/logo3d.c):
  - logo3d_tex[TH][TW]: 1 byte por texel = (cor << 4) | alfa, alfa 0..15 (0 = vazio);
  - logo3d_pal[16]: as 16 cores (0x00RRGGBB) da logo, achadas por quantização;
  - logo3d_bordas[]: os texels da borda da silhueta (onde nasce a lateral da extrusão),
    com a normal para fora (nx, ny em -127..127) e a cor da borda.

A logo é separada do fundo roxo pela cor: branco (os três canais altos) e o vermelho da marca
(R alto, G e B baixos). A linha "MANUTENÇÃO . COMPRA . VENDA" fica de fora (fina demais para a
lateral 3D na resolução do PS2): a abertura escreve ela em texto, se quiser.
Requer Pillow e numpy.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

AQUI = Path(__file__).resolve().parent
ENTRADA = Path(sys.argv[1]) if len(sys.argv) > 1 else AQUI / "logo loja retrogames.jpg"
SAIDA = Path(sys.argv[2]) if len(sys.argv) > 2 else AQUI.parent.parent / "src" / "logo3d_dados.h"

TW = 256          # largura da textura (texels); a altura sai da proporção da logo
CORTE_Y = 200     # abaixo disto, na imagem original, é a linha de serviços (fica de fora)
LIMIAR = 8        # alfa (0..15) a partir do qual o texel é "cheio" para a lateral 3D


def separar(img):
    a = np.asarray(img.convert("RGB")).astype(np.float32)
    r, g, b = a[..., 0], a[..., 1], a[..., 2]
    menor = np.minimum(np.minimum(r, g), b)
    branco = np.clip((menor - 120) / 80, 0, 1)
    vermelho = (np.clip(((r - g) - 40) / 50, 0, 1) * np.clip((r - 90) / 50, 0, 1) *
                np.clip(((r - b) - 20) / 40, 0, 1))
    alfa = np.clip(branco + vermelho, 0, 1)
    alfa[CORTE_Y:] = 0
    # engrossa 1 pixel (da imagem original): o contorno do controle tem ~3 px e, reduzido para a
    # textura, quebrava em pontos soltos
    alfa = np.asarray(Image.fromarray((alfa * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(3)),
                      np.float32) / 255
    # cor "limpa" de cada pixel da logo: branco puro ou o vermelho da marca, misturados pela pertença
    soma = branco + vermelho + 1e-6
    cor_branca = np.array([255, 255, 255], np.float32)
    cor_verm = np.array([196, 40, 44], np.float32)    # vermelho da marca (medido na imagem: ~178,45,45)
    cor = (branco[..., None] * cor_branca + vermelho[..., None] * cor_verm) / soma[..., None]
    return alfa, cor


def main():
    img = Image.open(ENTRADA)
    alfa, cor = separar(img)
    ys, xs = np.where(alfa > 0.5)
    x0, x1, y0, y1 = xs.min() - 2, xs.max() + 3, ys.min() - 2, ys.max() + 3
    alfa, cor = alfa[y0:y1, x0:x1], cor[y0:y1, x0:x1]
    th = int(round(TW * (y1 - y0) / (x1 - x0)))

    # reduz por área: alfa e cor pré-multiplicada
    def reduz(canal):
        return np.asarray(Image.fromarray(canal.astype(np.float32), "F").resize((TW, th), Image.BOX))
    a = reduz(alfa)
    pm = np.stack([reduz(cor[..., k] * alfa) for k in range(3)], -1)
    c = pm / np.maximum(a, 1e-6)[..., None]
    a4 = np.clip(np.rint(a * 15), 0, 15).astype(np.uint8)

    # 16 cores: quantização das cores dos texels visíveis
    vis = a4 > 0
    amostra = np.clip(c[vis], 0, 255).astype(np.uint8).reshape(-1, 1, 3)
    q = Image.fromarray(amostra, "RGB").quantize(16, method=Image.Quantize.MEDIANCUT)
    pal = np.array(q.getpalette()[:48], np.int32).reshape(16, 3)
    idx = np.zeros(a4.shape, np.uint8)
    cores = c[vis].reshape(-1, 1, 3)
    dist = ((cores - pal[None, :, :]) ** 2).sum(-1)
    idx[vis] = dist.argmin(1).astype(np.uint8)
    tex = (idx << 4) | a4

    # bordas: texel cheio com vizinho (4 lados) vazio; normal = -gradiente do alfa suavizado
    cheio = a4 >= LIMIAR
    pad = np.pad(cheio, 1)
    viz_vazio = ~pad[:-2, 1:-1] | ~pad[2:, 1:-1] | ~pad[1:-1, :-2] | ~pad[1:-1, 2:]
    borda = cheio & viz_vazio
    suave = np.asarray(Image.fromarray(a.astype(np.float32), "F").resize((TW, th), Image.BILINEAR))
    suave = np.pad(suave, 2, mode="edge")
    k = np.array([1, 4, 6, 4, 1], np.float32)
    k /= k.sum()
    for eixo in (0, 1):
        suave = np.apply_along_axis(lambda v: np.convolve(v, k, "same"), eixo, suave)
    gy, gx = np.gradient(suave[2:-2, 2:-2])
    bordas = []
    for v, u in zip(*np.where(borda)):
        nx, ny = -gx[v, u], -gy[v, u]
        n = (nx * nx + ny * ny) ** 0.5
        if n < 1e-4:   # sem direção clara: aponta para o lado vazio
            nx = (not (u + 1 < TW and cheio[v, u + 1])) - (not (u > 0 and cheio[v, u - 1]))
            ny = (not (v + 1 < th and cheio[v + 1, u])) - (not (v > 0 and cheio[v - 1, u]))
            n = max((nx * nx + ny * ny) ** 0.5, 1e-4)
        bordas.append((u, v, int(round(127 * nx / n)), int(round(127 * ny / n)), int(idx[v, u])))

    with open(SAIDA, "w", encoding="utf-8") as f:
        f.write("/* logo3d_dados.h — GERADO por ferramentas/logo3d/gerar_logo3d.py a partir de\n")
        f.write(f" * \"{ENTRADA.name}\". Não editar à mão: troque a imagem e gere de novo. */\n")
        f.write("#ifndef KIT_LOGO3D_DADOS_H\n#define KIT_LOGO3D_DADOS_H\n#include <stdint.h>\n\n")
        f.write(f"#define LOGO3D_TW {TW}\n#define LOGO3D_TH {th}\n#define LOGO3D_NBORDAS {len(bordas)}\n\n")
        f.write("static const uint32_t logo3d_pal[16] = {\n")
        f.write(",".join(f"0x{(r << 16) | (g << 8) | b:06X}" for r, g, b in pal) + "};\n\n")
        f.write("/* (cor << 4) | alfa, alfa 0..15 */\n")
        f.write("static const uint8_t logo3d_tex[LOGO3D_TH][LOGO3D_TW] = {\n")
        for linha in tex:
            f.write("{" + ",".join(str(int(x)) for x in linha) + "},\n")
        f.write("};\n\n")
        f.write("typedef struct { uint16_t u, v; int8_t nx, ny; uint8_t cor, _r; } logo3d_borda_t;\n")
        f.write("static const logo3d_borda_t logo3d_bordas[LOGO3D_NBORDAS] = {\n")
        for i in range(0, len(bordas), 6):
            f.write(" ".join(f"{{{u},{v},{nx},{ny},{ci},0}}," for u, v, nx, ny, ci in bordas[i:i + 6]) + "\n")
        f.write("};\n\n#endif\n")
    print(f"{SAIDA}: {TW}x{th} texels, {int(vis.sum())} visíveis, {len(bordas)} de borda")


if __name__ == "__main__":
    main()
