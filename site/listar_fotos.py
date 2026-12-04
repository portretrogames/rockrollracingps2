#!/usr/bin/env python3
"""Monta o fotos.json do site a partir das imagens da pasta site/fotos.

Uso: python3 site/listar_fotos.py [pasta_do_site]     (padrão: a pasta deste arquivo)

Cada imagem da pasta fotos/ (PNG, JPG, WEBP ou GIF) vira uma foto da galeria, na ordem
do nome. A legenda é o próprio nome do arquivo, sem o número da frente e sem a extensão:
"03 Escolha do piloto.png" -> "Escolha do piloto". Sublinhados viram espaços.
A primeira foto também aparece no topo da página.

O workflow do site (.github/workflows/pages.yml) roda este script a cada publicação;
localmente serve para ver a página antes de enviar (python3 -m http.server na pasta site).
Só usa a biblioteca padrão do Python.
"""
import json
import re
import struct
import sys
from pathlib import Path

EXTENSOES = {".png", ".jpg", ".jpeg", ".webp", ".gif"}


def ordem(nome):
    """Ordem natural: "2 x" antes de "10 x"."""
    return [int(p) if p.isdigit() else p.lower() for p in re.split(r"(\d+)", nome)]


def legenda(arquivo):
    nome = Path(arquivo).stem.replace("_", " ")
    nome = re.sub(r"^\s*\d+\s*[-.)]?\s*", "", nome)   # tira o "01 ", "02-", "3." da frente
    return nome.strip() or Path(arquivo).stem


def tamanho(caminho):
    """(largura, altura) de PNG, GIF e JPEG; None se não reconhecer."""
    try:
        with open(caminho, "rb") as f:
            d = f.read(64 * 1024)
    except OSError:
        return None
    if d[:8] == b"\x89PNG\r\n\x1a\n" and len(d) >= 24:
        return struct.unpack(">II", d[16:24])
    if d[:6] in (b"GIF87a", b"GIF89a") and len(d) >= 10:
        return struct.unpack("<HH", d[6:10])
    if d[:2] == b"\xff\xd8":
        i = 2
        while i + 1 < len(d):
            if d[i] != 0xFF:
                return None              # fora de um marcador: arquivo estranho, sem tamanho
            while i < len(d) and d[i] == 0xFF:
                i += 1                   # bytes de preenchimento 0xFF
            if i >= len(d):
                return None
            marca = d[i]
            i += 1
            if marca in (0xD9, 0xDA):    # fim da imagem ou começo dos dados: não achou o SOF
                return None
            if marca == 0x01 or 0xD0 <= marca <= 0xD8:
                continue                 # marcadores sem campo de tamanho
            if i + 2 > len(d):
                return None
            tam = struct.unpack(">H", d[i:i + 2])[0]
            if tam < 2:
                return None
            if marca in (0xC0, 0xC1, 0xC2) and i + 7 <= len(d):
                altura, largura = struct.unpack(">HH", d[i + 3:i + 7])
                return largura, altura
            i += tam
    return None


def main():
    site = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent
    pasta = site / "fotos"
    fotos = []
    if pasta.is_dir():
        for p in sorted(pasta.iterdir(), key=lambda p: ordem(p.name)):
            if p.is_file() and p.suffix.lower() in EXTENSOES and not p.name.startswith("."):
                f = {"arquivo": p.name, "legenda": legenda(p.name)}
                t = tamanho(p)
                if t:
                    f["largura"], f["altura"] = t
                fotos.append(f)
    (site / "fotos.json").write_text(json.dumps(fotos, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    for f in fotos:
        print(f"  {f['arquivo']}  ->  {f['legenda']}")
    print(f"{len(fotos)} foto(s) em {site / 'fotos.json'}")


if __name__ == "__main__":
    main()
