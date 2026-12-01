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
    # o laco primeiro: se ele falhar, nenhum dos dois arquivos troca (v4i)
    laco = os.path.join(os.path.dirname(os.path.abspath(saida)), "smp_laco.inc")
    temp_laco = escreve_laco({op: next(iter(cs)) for op, cs in por_op.items()}, laco)
    temp = saida + ".tmp"
    with open(temp, "w", encoding="utf-8") as f:
        f.write("/* gerado por testes/gerar_smp_por_opcode.py dos corpos da base - nao editar */\n")
        f.write(f"/* {len(corpos)} enderecos, {len(por_op)} opcodes */\n")
        for op in sorted(por_op):
            f.write(f"case 0x{op:02x}u: {{\n  {next(iter(por_op[op]))}\n}}\n")
        f.write("default: sc_aot_fail(3u,current_static_pc,0xffu,guard_byte); break;\n")
    os.replace(temp, saida)      # so troca os arquivos quando os dois estao inteiros; o laco por
    os.replace(temp_laco, laco)  # ultimo (o build refaz se ele for mais velho que o outro)
    print(f"SPC700: {len(corpos)} enderecos -> {len(por_op)} opcodes em {saida} e {laco}")
    return 0


def passos(corpo):
    """Os passos de um opcode de varios passos (switch(++opcode_cycle)), sem o break de cada
    passo e sem o opcode_cycle = 0 do ultimo. None se o corpo nao tiver esse formato."""
    linhas = corpo.split("\n")
    if linhas[0].strip() != "switch(++opcode_cycle) {" or [l.strip() for l in linhas[-2:]] != ["}", "break;"]:
        return None
    res, atual = [], None
    for l in linhas[1:-2]:
        m = re.fullmatch(r"  case (\d+):", l)
        if m:
            if int(m.group(1)) != len(res) + 1:
                return None
            atual = []
            res.append(atual)
        elif atual is None or not l.startswith("    "):
            return None
        else:
            atual.append(l[2:])
    for i, p in enumerate(res):
        ultimo = i == len(res) - 1
        fim = ["  opcode_cycle = 0;", "  break;"] if ultimo else ["  break;"]
        if p[-len(fim):] != fim or any("break" in l or "opcode_cycle" in l for l in p[:-len(fim)]):
            return None
        del p[-len(fim):]
    return res if len(res) >= 2 else None


def escreve_laco(corpos, saida):
    """v4i: smp_laco.inc para o laco do SPC700 (nucleo/v10_2_audio/smp/laco.cpp): os mesmos
    corpos, com os passos dos opcodes de varios passos em seguida. Entre um passo e o outro,
    RL_PASSO(n) faz a parada do enter (fim da sincronizacao ou laco ocioso em 0457) com o
    opcode_cycle do passo feito, e o op_step faz o resto como antes. Grava num temporario e
    devolve o nome dele (main troca os dois arquivos juntos)."""
    temp = saida + ".tmp"
    with open(temp, "w", encoding="utf-8") as f:
        f.write("/* gerado por testes/gerar_smp_por_opcode.py dos corpos da base - nao editar */\n")
        for op in sorted(corpos):
            corpo = corpos[op]
            if "opcode_cycle" in corpo:
                ps = passos(corpo)
                if ps is None:
                    raise SystemExit(f"opcode {op:#04x}: passos num formato inesperado")
                linhas = []
                for i, p in enumerate(ps):
                    if i:
                        linhas.append(f"RL_PASSO({i});")
                    linhas += p
                linhas.append("break;")
                corpo = "\n  ".join(linhas)
            f.write(f"case 0x{op:02x}u: {{\n  {corpo}\n}}\n")
        f.write("default: sc_aot_fail(3u,current_static_pc,0xffu,guard_byte); break;\n")
    return temp


if __name__ == "__main__":
    sys.exit(main())
