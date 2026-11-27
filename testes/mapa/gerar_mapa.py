#!/usr/bin/env python3
"""Gera o mapa das funcoes do 65816 do Rock n' Roll Racing a partir da analise
estatica da base (V10.2 RESET + VECTOR). Saida so em build/mapa/ (derivada da ROM,
nunca vai para o git). Apenas biblioteca padrao do Python 3.

Uso: python3 testes/mapa/gerar_mapa.py [--saida build/mapa] [--perfil arquivo.csv]
"""
import argparse
import csv
import json
import os
import sys
import time
from collections import defaultdict, deque

RAIZ = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PASTA_JSON = os.path.join(RAIZ, "referencia", "rnrr-recomp", "generated", "current", "v10_2")
ARQUIVOS = ["V10.2-RESET-SCPU-REDISCOVERY.json", "V10.2-VECTOR-SCPU-REDISCOVERY.json"]

ESCRITA = {"STA", "STZ", "STX", "STY"}
LEITURA_ESCRITA = {"INC", "DEC", "ASL", "LSR", "ROL", "ROR", "TSB", "TRB"}
ROTULO_VETOR = {"native_nmi": "NMI", "emulation_nmi": "NMI",
                "native_irq": "IRQ", "emulation_irq_brk": "IRQ",
                "native_cop": "COP", "emulation_cop": "COP",
                "native_brk": "BRK",
                "native_abort": "ABORT", "emulation_abort": "ABORT"}
ORDEM_ROTULO = ["RESET", "NMI", "IRQ", "COP", "BRK", "ABORT"]
PORTAS_APU = ("2140", "2141", "2142", "2143")


def endereco(ctx):
    return ctx[:7]


def chave_ordem(addr):
    return (int(addr[:2], 16), int(addr[3:], 16))


def nome_padrao(addr):
    return "F_" + addr.replace(":", "")


def flags(ctx):
    return ctx[8:]


def carregar(pasta):
    inst, edges, calls, returns, roots, vetores = {}, set(), set(), set(), [], {}
    for arq in ARQUIVOS:
        caminho = os.path.join(pasta, arq)
        if not os.path.exists(caminho):
            sys.exit("Entrada nao encontrada: " + caminho)
        print("lendo", arq, flush=True)
        with open(caminho) as f:
            d = json.load(f)
        for i in d["instructions"]:
            inst.setdefault(i["context"], i)
        for e in d["edges"]:
            edges.add((e["from"], e["to"], e["kind"]))
        for c in d["calls"]:
            calls.add((c["context"], c["kind"], c["continuation"], c["target"]))
        for r in d["returns"]:
            returns.add((r["callsite"], r["context"], r["continuation"], r["instruction"]))
        for r in d["roots"]:
            roots.append((r["context"], r.get("origin", "")))
        vetores.update(d.get("vectors") or {})
        del d
    return inst, edges, calls, returns, roots, vetores


def faixas(enderecos):
    """Agrupa enderecos 'BB:AAAA' consecutivos em faixas '2100 2115 4300-4305'."""
    vals = sorted({int(a[3:], 16) for a in enderecos})
    saida, i = [], 0
    while i < len(vals):
        j = i
        while j + 1 < len(vals) and vals[j + 1] == vals[j] + 1:
            j += 1
        saida.append("%04X" % vals[i] if i == j else "%04X-%04X" % (vals[i], vals[j]))
        i = j + 1
    return " ".join(saida)


def tipo_acesso(mn):
    if mn in ESCRITA:
        return "escrita"
    if mn in LEITURA_ESCRITA:
        return "leitura+escrita"
    return "leitura"


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--saida", default=os.path.join(RAIZ, "build", "mapa"))
    ap.add_argument("--perfil", default=None)
    ap.add_argument("--entrada", default=PASTA_JSON, help="pasta dos JSON da base")
    args = ap.parse_args()
    t0 = time.time()
    saida = args.saida
    os.makedirs(os.path.join(saida, "funcoes"), exist_ok=True)

    inst, edges, calls, returns, roots, vetores = carregar(args.entrada)
    print("%d contextos de instrucao, %d arestas, %d chamadas" % (len(inst), len(edges), len(calls)))

    # Instrucoes unicas por endereco BB:AAAA (varios contextos de flags)
    por_end = defaultdict(list)
    for ctx in inst:
        por_end[endereco(ctx)].append(ctx)
    for lst in por_end.values():
        lst.sort()
    total_inst = len(por_end)

    # Funcoes: alvos de chamada e raizes/vetores
    entradas = defaultdict(set)      # endereco -> contextos de entrada
    tipos = defaultdict(set)
    rotulos = defaultdict(set)
    for _, kind, _, alvo in calls:
        a = endereco(alvo)
        entradas[a].add(alvo)
        tipos[a].add("JSL" if kind.startswith("JSL") else "JSR")
    for ctx, orig in roots:
        a = endereco(ctx)
        entradas[a].add(ctx)
        tipos[a].add("vetor")
        if "RESET" in orig.upper():
            rotulos[a].add("RESET")
    for nome_vet, addr in vetores.items():
        rot = ROTULO_VETOR.get(nome_vet)
        if rot:
            rotulos[addr].add(rot)
            tipos[addr].add("vetor")
            entradas[addr].update(por_end.get(addr, []))

    nomes = {}
    for a in entradas:
        r = rotulos.get(a)
        nomes[a] = "_".join(x for x in ORDEM_ROTULO if x in r) if r else nome_padrao(a)
    funcs = sorted(entradas, key=chave_ordem)

    # Sucessores por contexto, sem entrar em chamadas (pula para a continuacao)
    ctx_chamada = defaultdict(set)   # contexto do JSR/JSL -> alvos
    for ctx, _, _, alvo in calls:
        ctx_chamada[ctx].add(alvo)
    suc = defaultdict(set)
    for de, para, kind in edges:
        if kind not in ("call", "return"):
            suc[de].add(para)
    for site, _, cont, _ in returns:
        suc[site].add(cont)

    # Alcance de cada funcao (contextos)
    membros = {}
    for a in funcs:
        fila = deque(c for c in entradas[a] if c in inst)
        vistos = set(fila)
        while fila:
            c = fila.popleft()
            for n in suc.get(c, ()):
                if n not in vistos and n in inst:
                    vistos.add(n)
                    fila.append(n)
        membros[a] = vistos

    end_da_func = {a: {endereco(c) for c in m} for a, m in membros.items()}
    donos = defaultdict(list)        # endereco de instrucao -> funcoes (em ordem)
    for a in funcs:
        for e in end_da_func[a]:
            donos[e].append(a)

    # Chamadas entre funcoes
    chama = {a: set() for a in funcs}
    chamadores = defaultdict(set)
    por_site = defaultdict(set)
    for site, alvos in ctx_chamada.items():
        por_site[site] = {endereco(x) for x in alvos}
    for a in funcs:
        for c in membros[a]:
            if c in por_site:
                chama[a] |= por_site[c]
    for a, cs in chama.items():
        for c in cs:
            chamadores[c].add(a)

    hw_global = defaultdict(lambda: {"area": "", "leit": set(), "escr": set(), "funcs": set()})
    linhas, info = [], {}
    for a in funcs:
        ends = end_da_func[a]
        bytes_tot = sum(inst[por_end[e][0]]["length"] for e in ends)
        regs_l, regs_e = set(), set()
        for e in ends:
            for ctx in por_end[e]:
                h = inst[ctx].get("hardware_access")
                if not h:
                    continue
                tipo = tipo_acesso(inst[ctx]["mnemonic"])
                if "leitura" in tipo:
                    regs_l.add(h["address"])
                if "escrita" in tipo:
                    regs_e.add(h["address"])
                hw_global[h["address"]]["funcs"].add(a)
        hw_txt = " ".join(x for x in (
            ("W[%s]" % faixas(regs_e)) if regs_e else "",
            ("R[%s]" % faixas(regs_l)) if regs_l else "") if x)
        compartilhada = any(len(donos[e]) > 1 for e in ends)
        info[a] = {"comp": compartilhada}
        linhas.append([
            a, nomes[a], "/".join(sorted(tipos[a])), len(entradas[a]),
            len(ends), bytes_tot, len(chamadores.get(a, ())),
            " ".join(nomes[c] for c in sorted(chama[a], key=chave_ordem) if c in nomes),
            hw_txt, "sim" if compartilhada else "nao"])

    # contagens globais de hardware (todas as instrucoes, nao so as de funcoes)
    for e, ctxs in por_end.items():
        for ctx in ctxs:
            h = inst[ctx].get("hardware_access")
            if h:
                g = hw_global[h["address"]]
                g["area"] = h.get("area", "")
                tipo = tipo_acesso(inst[ctx]["mnemonic"])
                if "leitura" in tipo:
                    g["leit"].add(e)
                if "escrita" in tipo:
                    g["escr"].add(e)

    cab = ["endereco", "nome", "tipo_chamada", "contextos_entrada", "instrucoes", "bytes",
           "chamadores", "chamadas", "hardware", "compartilhada"]
    with open(os.path.join(saida, "funcoes.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(cab)
        w.writerows(linhas)

    # Desvios por contexto de origem, para os rotulos
    desvios = defaultdict(set)
    for de, para, kind in edges:
        if kind in ("branch", "branch_taken", "jump"):
            desvios[de].add(para)

    for linha in linhas:
        a = linha[0]
        ends = sorted(end_da_func[a], key=chave_ordem)
        mem = membros[a]
        alvos_desvio = defaultdict(set)
        rotulos_dest = set()
        alvos_chamada = defaultdict(set)
        for c in mem:
            for p in desvios.get(c, ()):
                alvos_desvio[endereco(c)].add(endereco(p))
                rotulos_dest.add(endereco(p))
            if c in por_site:
                alvos_chamada[endereco(c)] |= por_site[c]
        with open(os.path.join(saida, "funcoes", nome_padrao(a) + ".txt"), "w") as f:
            f.write("; funcao %s (%s)\n" % (a, linha[1]))
            for k, v in zip(cab[2:], linha[2:]):
                f.write("; %s: %s\n" % (k, v))
            f.write(";\n")
            for e in ends:
                if e in rotulos_dest:
                    f.write("L_%s:\n" % e.replace(":", ""))
                ctxs = [c for c in por_end[e] if c in mem] or por_end[e]
                i0 = inst[ctxs[0]]
                fl = sorted({flags(c) for c in ctxs})
                fl_txt = ",".join(fl) if len(fl) <= 3 else "%s,... (%d estados)" % (",".join(fl[:2]), len(fl))
                extra = ""
                if e in alvos_desvio:
                    extra += "  -> " + " ".join("L_" + x.replace(":", "") for x in sorted(alvos_desvio[e], key=chave_ordem))
                if e in alvos_chamada:
                    extra += "  => " + " ".join(nomes.get(x, nome_padrao(x)) for x in sorted(alvos_chamada[e], key=chave_ordem))
                hws = set()
                for c in ctxs:
                    h = inst[c].get("hardware_access")
                    if h:
                        hws.add("%s %s%s" % (h["address"], tipo_acesso(inst[c]["mnemonic"]),
                                            " indexado" if h.get("indexed") else ""))
                hw_txt = "  ; hw: " + ", ".join(sorted(hws)) if hws else ""
                f.write("%s  %-10s  %-4s %-12s [%s]%s%s\n" % (
                    e, i0["bytes"], i0["mnemonic"], i0["mode"], fl_txt, extra, hw_txt))

    with open(os.path.join(saida, "hardware.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["endereco", "area", "leituras", "escritas", "funcoes"])
        for reg in sorted(hw_global, key=chave_ordem):
            g = hw_global[reg]
            w.writerow([reg, g["area"], len(g["leit"]), len(g["escr"]),
                        " ".join(nomes[x] for x in sorted(g["funcs"], key=chave_ordem))])

    cobertas = set(donos)
    cobertura = 100.0 * len(cobertas) / total_inst

    perfil_txt = gerar_perfil(args.perfil, saida, nomes, donos) if args.perfil else ""

    def arvore(raiz, prof=4):
        out, expandidas = [], set()

        def desc(a, nivel, caminho):
            ind = "  " * nivel
            tag = "%s (%s)" % (nomes[a], a)
            if a in caminho:
                out.append(ind + tag + " [recursao]")
                return
            if a in expandidas and chama[a]:
                out.append(ind + tag + " [ja expandida acima]")
                return
            out.append(ind + tag)
            expandidas.add(a)
            if nivel >= prof:
                if chama[a]:
                    out[-1] += " ..."
                return
            for c in sorted(chama[a], key=chave_ordem):
                desc(c, nivel + 1, caminho | {a})
        desc(raiz, 0, frozenset())
        return out

    res = ["RESUMO DO MAPA DE FUNCOES DO 65816 (RNRR)",
           "Funcoes: %d" % len(funcs),
           "Instrucoes distintas (por BB:AAAA) na analise: %d" % total_inst,
           "Instrucoes em alguma funcao: %d" % len(cobertas),
           "Cobertura: %.2f%%" % cobertura,
           "Funcoes com codigo compartilhado: %d" % sum(1 for a in funcs if info[a]["comp"])]
    sem = sorted(set(por_end) - cobertas, key=chave_ordem)
    if sem:
        res.append("Instrucoes fora de funcao: %d (primeiras: %s)" % (len(sem), " ".join(sem[:10])))
    res += ["", "30 MAIORES FUNCOES (instrucoes)"]
    for l in sorted(linhas, key=lambda l: (-l[4], chave_ordem(l[0])))[:30]:
        res.append("  %-8s %-14s %5d instrucoes %6d bytes" % (l[0], l[1], l[4], l[5]))
    res.append("")
    for rot in ("NMI", "IRQ"):
        alvo = next((a for a in funcs if rot in nomes[a].split("_")), None)
        res.append("ARVORE DE CHAMADAS A PARTIR DE %s (profundidade 4)" % rot)
        res.extend("  " + x for x in arvore(alvo)) if alvo else res.append("  (nao encontrada)")
        res.append("")
    res.append("FUNCOES QUE ESCREVEM NAS PORTAS DO APU ($2140-$2143)")
    apu = []
    for a in funcs:
        portas = set()
        for e in end_da_func[a]:
            for ctx in por_end[e]:
                h = inst[ctx].get("hardware_access")
                if h and h["address"][3:] in PORTAS_APU and "escrita" in tipo_acesso(inst[ctx]["mnemonic"]):
                    portas.add(h["address"][3:])
        if portas:
            apu.append("  %-8s %-14s portas %s" % (a, nomes[a], " ".join(sorted(portas))))
    res.extend(apu or ["  (nenhuma)"])
    if perfil_txt:
        res += ["", perfil_txt]
    with open(os.path.join(saida, "resumo.txt"), "w") as f:
        f.write("\n".join(res) + "\n")
    print("\n".join(res[:6]))
    print("pronto em %.1f s -> %s" % (time.time() - t0, saida))


def gerar_perfil(caminho, saida, nomes, donos):
    exec_por_func = defaultdict(int)
    fora = total = 0
    with open(caminho, newline="") as f:
        for lin in csv.reader(f):
            if not lin or lin[0].strip().lower() == "endereco":
                continue
            addr = lin[0].strip().upper()
            try:
                n = int(lin[1])
            except (IndexError, ValueError):
                continue
            total += n
            dono = donos.get(addr)
            if not dono and len(addr) == 7:
                # espelho LoROM do mesmo byte: 00<->80, 01<->81 ...
                dono = donos.get("%02X%s" % (int(addr[:2], 16) ^ 0x80, addr[2:]))
            if dono:
                exec_por_func[min(dono, key=chave_ordem)] += n
            else:
                fora += n
    ordem = sorted(exec_por_func.items(), key=lambda kv: (-kv[1], chave_ordem(kv[0])))

    def pct(n):
        return 100.0 * n / total if total else 0.0
    with open(os.path.join(saida, "perfil_funcoes.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["funcao", "execucoes", "percentual"])
        for a, n in ordem:
            w.writerow(["%s %s" % (a, nomes[a]), n, "%.3f" % pct(n)])
        if fora:
            w.writerow(["(fora de funcoes)", fora, "%.3f" % pct(fora)])
    out = ["TOP 30 FUNCOES POR EXECUCOES (perfil %s; total %d)" % (os.path.basename(caminho), total)]
    for a, n in ordem[:30]:
        out.append("  %-8s %-14s %12d  %6.2f%%" % (a, nomes[a], n, pct(n)))
    if fora:
        out.append("  (fora de funcoes: %d, %.2f%%)" % (fora, pct(fora)))
    return "\n".join(out)


if __name__ == "__main__":
    main()
