#!/usr/bin/env python3
"""Monta o jogo.js do criador com os arquivos do port que vão junto da ROM (o TRAPACAS.TXT).

Uso: python3 pacote/jogo_criador.py <saida.js>

O criador comum do kit (kit/ferramentas/criador) ainda não recebe arquivos extras pela linha de comando
nem pela página; o jogo.js do port pode devolvê-los junto da ROM (vão para a pasta APPS/RNRR e para a
raiz da ISO, onde o RNRR.ELF procura o TRAPACAS.TXT). Este script escreve RNRR_EXTRAS = {nome: base64}
na frente do ps2/criador/jogo.js. O TRAPACAS.TXT vai com fim de linha do Windows, como no pacote.
Usado pelo pacote/criar_teste.sh e pelo pacote/montar_pacote.sh.
"""
import base64
import json
import sys
from pathlib import Path

AQUI = Path(__file__).resolve().parent.parent
EXTRAS = ["TRAPACAS.TXT"]


def crlf(dados: bytes) -> bytes:
    return b"\r\n".join(l.rstrip(b"\r") for l in dados.split(b"\n"))


def main():
    if len(sys.argv) != 2:
        raise SystemExit("uso: jogo_criador.py <saida.js>")
    extras = {n: base64.b64encode(crlf((AQUI / "pacote" / n).read_bytes())).decode() for n in EXTRAS}
    jogo = (AQUI / "ps2" / "criador" / "jogo.js").read_text(encoding="utf-8")
    Path(sys.argv[1]).write_text(
        "/* Gerado pelo pacote/jogo_criador.py: os arquivos do port que vão junto da ROM. */\n"
        f"const RNRR_EXTRAS = {json.dumps(extras)};\n" + jogo, encoding="utf-8")


if __name__ == "__main__":
    main()
