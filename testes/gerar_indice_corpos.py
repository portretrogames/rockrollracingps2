#!/usr/bin/env python3
"""Gera build/gerado/indice_corpos.c a partir dos blocos gerados da base
(referencia/rnrr-recomp/generated/current/v10_2/scpu/js_v10_2_compact_group_*.c), sem
editar nada la.

Cada bloco tem records[] = {chave, deslocamento, modelo, 0} e parameters[]; a funcao do
bloco faz busca binaria em records e chama js_v10_2_compact_execute(modelo, parameters +
deslocamento). Este script junta todos num indice so (chave -> modelo, parametros), para o
nucleo (jsv10_2_plano) achar o corpo uma vez e guardar no cache. O resultado e o mesmo da
funcao do bloco: mesmo modelo, mesmos parametros.

O arquivo gerado fica em build/ (fora do git), como o codigo gerado da base.
Uso: python3 testes/gerar_indice_corpos.py <pasta scpu> <saida.c>
"""
import glob
import os
import re
import sys

REC = re.compile(r"\{0x([0-9A-Fa-f]+)u,0x([0-9A-Fa-f]+)u,0x([0-9A-Fa-f]+)u,0u\}")
VAL = re.compile(r"0x([0-9A-Fa-f]+)u")


def le_bloco(caminho):
    texto = open(caminho, encoding="utf-8").read()
    ini_r = texto.index("records[")
    ini_p = texto.index("parameters[")
    fim_p = texto.index("};", ini_p)
    recs = [(int(k, 16), int(o, 16), int(t, 16)) for k, o, t in REC.findall(texto[ini_r:ini_p])]
    corpo_p = texto[texto.index("{", ini_p) + 1:fim_p]
    pars = [int(v, 16) for v in VAL.findall(corpo_p)]
    n_rec = int(re.search(r"records\[(\d+)\]", texto).group(1))
    n_par = int(re.search(r"parameters\[(\d+)\]", texto).group(1))
    if len(recs) != n_rec or len(pars) != n_par:
        raise SystemExit(f"{caminho}: li {len(recs)}/{n_rec} records e {len(pars)}/{n_par} parametros")
    return recs, pars


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    pasta, saida = sys.argv[1], sys.argv[2]
    blocos = sorted(glob.glob(os.path.join(pasta, "js_v10_2_compact_group_*.c")))
    if not blocos:
        raise SystemExit(f"nenhum bloco em {pasta}")
    todos_par = []
    entradas = []
    for b in blocos:
        recs, pars = le_bloco(b)
        base = len(todos_par)
        todos_par.extend(pars)
        for chave, desl, modelo in recs:
            entradas.append((chave, modelo, base + desl))
    if not entradas:
        raise SystemExit("nenhum corpo lido")
    if any(m > 0xFFFF for _, m, _ in entradas):
        raise SystemExit("modelo maior que 16 bits")
    entradas.sort()
    chaves = [e[0] for e in entradas]
    if len(set(chaves)) != len(chaves):
        raise SystemExit("chave repetida entre blocos")
    os.makedirs(os.path.dirname(os.path.abspath(saida)), exist_ok=True)
    temp = saida + ".tmp"
    with open(temp, "w", encoding="utf-8") as f:
        f.write("/* gerado por testes/gerar_indice_corpos.py a partir dos blocos da base - nao editar */\n")
        f.write('#include "indice_corpos.h"\n')
        f.write(f"/* {len(blocos)} blocos, {len(entradas)} corpos, {len(todos_par)} parametros */\n")
        f.write(f"static const uint32_t g_parametros[{max(1, len(todos_par))}] = {{\n")
        for i in range(0, len(todos_par), 8):
            f.write("    " + ",".join(f"0x{v:08X}u" for v in todos_par[i:i + 8]) + ",\n")
        f.write("};\n")
        f.write(f"static const JSV10_2Corpo g_corpos[{len(entradas)}] = {{\n")
        for chave, modelo, desl in entradas:
            f.write(f"    {{0x{chave:08X}u,0x{modelo:03X}u,{desl}u}},\n")
        f.write("};\n")
        f.write("""const JSV10_2Corpo *jsv10_2_corpo(uint32_t chave, const uint32_t **parametros) {
    size_t lo = 0u, hi = sizeof(g_corpos) / sizeof(g_corpos[0]);
    while (lo < hi) {
        size_t meio = lo + (hi - lo) / 2u;
        if (g_corpos[meio].chave < chave) lo = meio + 1u; else hi = meio;
    }
    if (lo >= sizeof(g_corpos) / sizeof(g_corpos[0]) || g_corpos[lo].chave != chave) return 0;
    *parametros = g_parametros + g_corpos[lo].parametro;
    return &g_corpos[lo];
}
""")
    os.replace(temp, saida)  # so troca o arquivo quando ele esta inteiro
    print(f"indice: {len(blocos)} blocos, {len(entradas)} corpos, {len(todos_par)} parametros -> {saida}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
