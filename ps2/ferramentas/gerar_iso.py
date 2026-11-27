"""Gera a imagem de CD do PS2. Requer Python 3 e pycdlib.

    python3 ps2/ferramentas/gerar_iso.py [RNRR.ELF] [jogo.zip] [saida.iso]

Sem argumentos usa APPS/RNRR/RNRR.ELF, APPS/RNRR/Rock N' Roll Racing (USA).zip e
grava CD/RNRR_000.01.Rock n' Roll Racing.iso. Com a pasta do projeto
organizada (Codigo, ROM, "ELF OU ISO TESTE"), rodando de dentro de Codigo:

    python3 ps2/ferramentas/gerar_iso.py APPS/RNRR/RNRR.ELF "../ROM/Rock N' Roll Racing (USA).zip" \
        "../ELF OU ISO TESTE/RNRR_000.01.Rock n' Roll Racing.iso"
"""
from io import BytesIO
import sys
from pathlib import Path
from tempfile import NamedTemporaryFile

import pycdlib

def main():
    raiz = Path(__file__).resolve().parent.parent
    app = raiz / "APPS" / "RNRR"
    destino = raiz / "CD" / "RNRR_000.01.Rock n' Roll Racing.iso"
    elf = app / "RNRR.ELF"
    jogo = app / "Rock N' Roll Racing (USA).zip"
    args = sys.argv[1:]
    if len(args) > 3:
        raise SystemExit("Uso: gerar_iso.py [RNRR.ELF] [jogo.zip] [saida.iso]")
    if len(args) > 0: elf = Path(args[0])
    if len(args) > 1: jogo = Path(args[1])
    if len(args) > 2: destino = Path(args[2])
    if not elf.is_file() or not jogo.is_file():
        raise SystemExit(f"Não achei {elf} ou {jogo}.")
    boot = b"BOOT2 = cdrom0:\\RNRR_000.01;1\r\nVER = 1.00\r\nVMODE = NTSC\r\n"
    destino.parent.mkdir(parents=True, exist_ok=True)
    iso = pycdlib.PyCdlib()
    iso.new(interchange_level=1, vol_ident="ROCK_N_ROLL_RACING", sys_ident="PLAYSTATION")
    temporario = None
    try:
        iso.add_fp(BytesIO(boot), len(boot), iso_path="/SYSTEM.CNF;1")
        iso.add_file(str(elf), iso_path="/RNRR_000.01;1")
        iso.add_file(str(jogo), iso_path="/RNRR.ZIP;1")
        with NamedTemporaryFile(dir=destino.parent, delete=False) as saida:
            temporario = Path(saida.name)
            iso.write_fp(saida)
        temporario.replace(destino)
    finally:
        iso.close()
        if temporario is not None:
            temporario.unlink(missing_ok=True)
    print(destino)

if __name__ == "__main__":
    main()
