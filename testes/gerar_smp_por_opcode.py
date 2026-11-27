#!/usr/bin/env python3
"""Gera build/gerado/smp_por_opcode.inc: o SPC700 do jogo como interpretador por opcode,
montado dos proprios corpos gerados da base (um por endereco, 1.629, em
generated/current/v10_2/smp/smp_exact_*.cpp).

A base gerou um corpo por endereco do programa de som; no EE (16 KB de cache de
instrucoes) cada instrucao do SPC700 cai num pedaco diferente de ~290 KB de codigo. Cada
opcode tem o MESMO corpo em todos os enderecos (o script confere e para se nao tiver),
entao um switch pelo opcode (101 casos) faz exatamente o mesmo. O opcode esperado de cada
endereco continua conferido pelo sc_aot_prepare antes do corpo.

Uso: python3 testes/gerar_smp_por_opcode.py <pasta smp gerada> <sc_smp_aot_lookup.inc> <saida.inc>
"""
import collections
import glob
import os
import re
import sys


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    pasta, lookup, saida = sys.argv[1:]
    texto = "".join(open(f, encoding="utf-8").read() for f in sorted(glob.glob(os.path.join(pasta, "smp_exact_*.cpp"))))
    esperado = {int(a, 16): int(b, 16) for a, b in
                re.findall(r"case (0x[0-9a-f]{4})u: expected=(0x[0-9a-f]{2})u", open(lookup).read())}
    corpos = {int(m.group(1), 16): m.group(2).strip()
              for m in re.finditer(r"case (0x[0-9a-f]{4})u: \{\n(.*?)\n\}\n", texto, re.S)}
    if not corpos or len(corpos) != len(esperado) or set(corpos) != set(esperado):
        raise SystemExit(f"corpos ({len(corpos)}) e esperados ({len(esperado)}) nao batem")
    por_op = collections.defaultdict(set)
    for pc, corpo in corpos.items():
        por_op[esperado[pc]].add(corpo)
    for op, cs in por_op.items():
        if len(cs) != 1:
            raise SystemExit(f"opcode {op:#04x} tem {len(cs)} corpos diferentes: nao da para juntar")
    os.makedirs(os.path.dirname(os.path.abspath(saida)), exist_ok=True)
    temp = saida + ".tmp"
    with open(temp, "w", encoding="utf-8") as f:
        f.write("/* gerado por testes/gerar_smp_por_opcode.py dos corpos da base - nao editar */\n")
        f.write(f"/* {len(corpos)} enderecos, {len(por_op)} opcodes */\n")
        for op in sorted(por_op):
            f.write(f"case 0x{op:02x}u: {{\n  {next(iter(por_op[op]))}\n}}\n")
        f.write("default: sc_aot_fail(3u,current_static_pc,0xffu,guard_byte); break;\n")
    os.replace(temp, saida)  # so troca o arquivo quando ele esta inteiro
    print(f"SPC700: {len(corpos)} enderecos -> {len(por_op)} opcodes em {saida}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
