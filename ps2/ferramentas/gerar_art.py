#!/usr/bin/env python3
"""Imagens do OPL (pasta ART) com arte propria do port: nao usa a capa, o logotipo
nem telas do jogo. Gera COV 140x200, ICO 64x64, LGO 300x125, SCR 250x188 e
BG 640x480 com os prefixos RNRR.ELF_ (APPS), RNRR_000.01_ (ISO) e
ROCK_N_ROLL_RACING_ (pelo titulo).
Uso: python3 gerar_art.py [pasta de saida = ../../../ART]"""
import math, os, sys
from PIL import Image, ImageDraw, ImageFilter, ImageFont

AQUI = os.path.dirname(os.path.abspath(__file__))
SAIDA = sys.argv[1] if len(sys.argv) > 1 else os.path.join(AQUI, '..', '..', '..', 'ART')
FONTE = '/usr/share/fonts/truetype/lato/Lato-BlackItalic.ttf'
PREFIXOS = ('RNRR.ELF_', 'RNRR_000.01_', 'ROCK_N_ROLL_RACING_')
ROXO, PRETO = (70, 20, 110), (8, 4, 16)
LARANJA, AMARELO, VERMELHO = (255, 140, 20), (255, 225, 60), (230, 30, 40)

def fonte(t): return ImageFont.truetype(FONTE, t)

def degrade(w, h, cima, baixo):
    im = Image.new('RGB', (w, h))
    d = ImageDraw.Draw(im)
    for y in range(h):
        k = y / max(1, h - 1)
        d.line([(0, y), (w, y)], fill=tuple(int(cima[i] + (baixo[i] - cima[i]) * k) for i in range(3)))
    return im

def holofotes(im, n=3):
    """Fachos de luz de palco saindo do alto."""
    w, h = im.size
    luz = Image.new('L', (w, h), 0)
    d = ImageDraw.Draw(luz)
    for i in range(n):
        x = w * (i + 0.5) / n
        a = (i - (n - 1) / 2) * 0.35
        b = w * 0.12
        d.polygon([(x - 2, -2), (x + 2, -2), (x + math.sin(a) * h + b, h), (x + math.sin(a) * h - b, h)], fill=55)
    luz = luz.filter(ImageFilter.GaussianBlur(max(2, w // 60)))
    im.paste(Image.new('RGB', (w, h), (190, 120, 255)), (0, 0), luz)

def pista(im, y0, cor_linha=AMARELO):
    """Pista em perspectiva do horizonte y0 ate a base, com zebras e faixa central."""
    w, h = im.size
    d = ImageDraw.Draw(im)
    cx = w / 2
    d.polygon([(cx - w * 0.04, y0), (cx + w * 0.04, y0), (w * 1.1, h), (-w * 0.1, h)], fill=(40, 38, 52))
    passos = 14
    for i in range(passos):
        k0, k1 = (i / passos) ** 2, ((i + 1) / passos) ** 2
        ya, yb = y0 + (h - y0) * k0, y0 + (h - y0) * k1
        la, lb = w * 0.04 + (w * 0.6 - w * 0.04) * k0, w * 0.04 + (w * 0.6 - w * 0.04) * k1
        z = (255, 255, 255) if i % 2 else VERMELHO
        ea, eb = la * 0.12, lb * 0.12
        d.polygon([(cx - la, ya), (cx - la + ea, ya), (cx - lb + eb, yb), (cx - lb, yb)], fill=z)
        d.polygon([(cx + la, ya), (cx + la - ea, ya), (cx + lb - eb, yb), (cx + lb, yb)], fill=z)
        if i % 2 == 0:
            fa, fb = la * 0.03, lb * 0.03
            d.polygon([(cx - fa, ya), (cx + fa, ya), (cx + fb, yb), (cx - fb, yb)], fill=cor_linha)

def quadriculado(im, y, alt, casa):
    d = ImageDraw.Draw(im)
    w = im.size[0]
    for j in range(2):
        for i in range(0, w // casa + 1):
            c = (245, 245, 245) if (i + j) % 2 else (15, 15, 15)
            d.rectangle([i * casa, y + j * alt // 2, i * casa + casa - 1, y + (j + 1) * alt // 2 - 1], fill=c)
    d.rectangle([0, y - max(1, alt // 8), w, y - 1], fill=VERMELHO)
    d.rectangle([0, y + alt, w, y + alt + max(1, alt // 8) - 1], fill=VERMELHO)

def chamas(im, y_base, altura, fase=0.0):
    w, h = im.size
    for camada, (cor, esc) in enumerate(((VERMELHO, 1.0), (LARANJA, 0.7), (AMARELO, 0.4))):
        m = Image.new('L', (w, h), 0)
        d = ImageDraw.Draw(m)
        pts = [(0, h)]
        for x in range(0, w + 1, 2):
            v = abs(math.sin(x * 0.045 + fase + camada)) * 0.6 + abs(math.sin(x * 0.11 + fase * 2)) * 0.4
            pts.append((x, y_base - altura * esc * v))
        pts.append((w, h))
        d.polygon(pts, fill=255)
        im.paste(Image.new('RGB', (w, h), cor), (0, 0), m)

def texto(im, s, cx, cy, tam, cor, contorno=None, sombra=True, larg_max=None):
    d = ImageDraw.Draw(im)
    f = fonte(tam)
    while larg_max and d.textlength(s, font=f) > larg_max and tam > 6:
        tam -= 1
        f = fonte(tam)
    bx = d.textbbox((0, 0), s, font=f)
    x, y = cx - (bx[2] + bx[0]) / 2, cy - (bx[3] + bx[1]) / 2
    borda = contorno or max(1, tam // 10)
    if sombra:
        d.text((x + borda, y + borda * 1.5), s, font=f, fill=PRETO, stroke_width=borda, stroke_fill=PRETO)
    # letras com degrade amarelo -> laranja -> vermelho (efeito cromado quente)
    m = Image.new('L', im.size, 0)
    ImageDraw.Draw(m).text((x, y), s, font=f, fill=255)
    d.text((x, y), s, font=f, fill=PRETO, stroke_width=borda, stroke_fill=PRETO)
    if cor == 'fogo':
        top, base = y + bx[1], y + bx[3]
        g = Image.new('RGB', im.size)
        gd = ImageDraw.Draw(g)
        for yy in range(im.size[1]):
            k = min(1, max(0, (yy - top) / max(1, base - top)))
            c = tuple(int(AMARELO[i] + (VERMELHO[i] - AMARELO[i]) * k) for i in range(3))
            gd.line([(0, yy), (im.size[0], yy)], fill=c)
        im.paste(g, (0, 0), m)
    else:
        im.paste(Image.new('RGB', im.size, cor), (0, 0), m)
    return bx[3] - bx[1]

def logo(w, h, fundo=True):
    """Titulo em 3 linhas: ROCK N' ROLL / RACING / PS2."""
    im = degrade(w, h, ROXO, PRETO) if fundo else Image.new('RGB', (w, h), PRETO)
    texto(im, "ROCK N' ROLL", w / 2, h * 0.27, int(h * 0.30), 'fogo', larg_max=w * 0.92)
    texto(im, 'RACING', w / 2, h * 0.62, int(h * 0.36), (255, 255, 255), larg_max=w * 0.8)
    texto(im, 'PS2', w * 0.88, h * 0.88, int(h * 0.16), (120, 220, 255), larg_max=w * 0.2)
    return im

def capa():
    w, h = 140, 200
    im = degrade(w, h, ROXO, PRETO)
    holofotes(im)
    pista(im, 112)
    chamas(im, 200, 22)
    quadriculado(im, 8, 10, 7)
    texto(im, "ROCK N' ROLL", w / 2, 38, 19, 'fogo', larg_max=126)
    texto(im, 'RACING', w / 2, 62, 27, (255, 255, 255), larg_max=124)
    texto(im, 'PS2', w / 2, 88, 14, (120, 220, 255))
    texto(im, 'RETROGAMES', w / 2, 190, 9, (255, 255, 255), contorno=1)
    return im

def icone():
    w = h = 64
    im = degrade(w, h, ROXO, PRETO)
    chamas(im, 64, 9, 1.0)
    quadriculado(im, 4, 8, 6)
    texto(im, 'RNRR', w / 2, 29, 22, 'fogo', larg_max=58)
    texto(im, 'PS2', w / 2, 45, 11, (120, 220, 255), contorno=1)
    return im

def cena(w, h):
    """Tela ilustrativa (SCR): pista de noite, holofotes, quadriculado na largada."""
    im = degrade(w, h, (40, 10, 70), (10, 5, 20))
    holofotes(im, 4)
    d = ImageDraw.Draw(im)
    for i in range(40):                      # estrelas fixas (sem aleatorio: imagem igual sempre)
        x, y = (i * 97) % w, (i * 53) % int(h * 0.4)
        d.point((x, y), fill=(230, 220, 255))
    pista(im, int(h * 0.42))
    yq = int(h * 0.78)                       # linha de largada no chao
    passo = max(4, w // 40)
    for j in range(2):
        for i in range(-2, w // passo + 2):
            c = (245, 245, 245) if (i + j) % 2 else (15, 15, 15)
            d.rectangle([i * passo, yq + j * passo // 2, i * passo + passo - 1, yq + (j + 1) * passo // 2 - 1], fill=c)
    return im

def fundo():
    w, h = 640, 480
    im = cena(w, h)
    chamas(im, h, 50, 0.5)
    sombra = Image.new('RGB', (w, h), PRETO)
    m = degrade(w, h, (150, 150, 150), (0, 0, 0)).convert('L')   # escurece a parte de cima
    im = Image.composite(sombra, im, m.point(lambda v: v // 2))
    return im

def main():
    os.makedirs(SAIDA, exist_ok=True)
    imgs = {'COV': capa(), 'ICO': icone(), 'LGO': logo(300, 125), 'SCR': cena(250, 188), 'BG': fundo()}
    for p in PREFIXOS:
        for k, im in imgs.items():
            im.save(os.path.join(SAIDA, p + k + '.png'), optimize=True)
    print(os.path.abspath(SAIDA), len(PREFIXOS) * len(imgs), 'imagens')

if __name__ == '__main__':
    main()
