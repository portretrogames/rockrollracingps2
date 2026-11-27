#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Gera o mapa do programa de som (driver do SPC700) do Rock n' Roll Racing.

Entrada (so leitura): referencia/rnrr-recomp/generated/current/v10_2/
                      V10.2-SMP-DIRECT-REDISCOVERY.json  (analise que a base ja traz)
Saida (em build/mapa_som/, derivada da ROM do usuario: NUNCA vai para o git):
  rotinas.csv        uma linha por rotina
  rotinas/S_AAAA.txt listagem de cada rotina
  resumo.txt         totais, arvore de chamadas, tabelas de despacho, E/S

Uso: python3 testes/mapa/gerar_mapa_som.py [--saida build/mapa_som]
Somente biblioteca padrao do Python 3.

Definicoes usadas:
  - Rotina = entrada inicial, alvo de "direct call" ou alvo de despacho por
    tabela ("source-proved pushed-RET table dispatch").
  - Corpo da rotina = instrucoes alcancaveis da entrada SEM entrar em call
    (a instrucao depois do CALL continua no corpo) e sem cruzar para outra
    "epoch" (o IPL fixo em FFC0 fica de fora), parando em RET.
    "direct jump" (JMP abs) e desvios seguem dentro do corpo (saltos finais).
  - Arestas "return" e de despacho por tabela NAO sao seguidas no corpo.
"""
import argparse
import collections
import csv
import json
import os
import re
import sys

# Caminhos relativos a pasta Codigo/ (dois niveis acima deste arquivo).
RAIZ = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
ENTRADA_JSON = os.path.join(RAIZ, "referencia", "rnrr-recomp", "generated", "current",
                            "v10_2", "V10.2-SMP-DIRECT-REDISCOVERY.json")

K_CALL = "direct call"
K_TAB = "source-proved pushed-RET table dispatch"
K_SEGUE = ("fallthrough", "conditional branch", "conditional fallthrough",
           "direct jump", "unconditional branch")

# Registradores de E/S do SPC700 ($00F0-$00FF).
NOMES_IO = {
    0xF0: "TEST", 0xF1: "CONTROL", 0xF2: "DSPADDR", 0xF3: "DSPDATA",
    0xF4: "PORT0", 0xF5: "PORT1", 0xF6: "PORT2", 0xF7: "PORT3",
    0xF8: "AUX0", 0xF9: "AUX1", 0xFA: "T0TARGET", 0xFB: "T1TARGET",
    0xFC: "T2TARGET", 0xFD: "T0OUT", 0xFE: "T1OUT", 0xFF: "T2OUT",
}
PORTAS = range(0xF4, 0xF8)       # falam com o 65816
DSP = (0xF2, 0xF3)               # endereco/dado do DSP
TIMERS = range(0xFA, 0x100)      # alvos e contadores dos timers

RE_OPERANDO = re.compile(r"#imm|dp|abs|rel")


def h4(v):
    return "%04X" % v


def carregar(caminho):
    with open(caminho, "r", encoding="utf-8") as f:
        d = json.load(f)
    instr = {}
    for i in d["instructions"]:
        instr[int(i["pc"], 16)] = {
            "pc": int(i["pc"], 16),
            "bytes": bytes.fromhex(i["bytes"]),
            "nome": i["name"],
            "len": i["length"],
            "ciclos": i["base_cycles"],
            "epoch": i["epoch"],
        }
    saidas = collections.defaultdict(list)   # pc -> [(alvo, tipo)]
    for e in d["edges"]:
        par = (int(e["to"], 16), e["kind"])
        de = int(e["from"], 16)
        if par not in saidas[de]:
            saidas[de].append(par)
    return d, instr, saidas


def operandos_memoria(ins):
    """Devolve [(endereco, 'leitura'|'escrita'|'leitura/escrita', indexado)] para
    os operandos de memoria da instrucao (direct page com P=0 ou absoluto).
    So interessa o que cai em $00F0-$00FF; o filtro e feito por quem chama."""
    nome, b = ins["nome"], ins["bytes"]
    mnem, _, resto = nome.partition(" ")
    ops = resto.split(",") if resto else []
    res = []

    def endereco(op, pos):
        """Endereco base de um operando textual (dp/abs, com ou sem +X/+Y)."""
        idx = ""
        if op.endswith("+X"):
            idx = "+X"
        elif op.endswith("+Y"):
            idx = "+Y"
        base = op[:-len(idx)] if idx else op
        if base == "dp":
            return b[pos], idx
        if base == "abs":
            return b[pos] | (b[pos + 1] << 8), idx
        return None, ""

    # Casos com dois enderecos ou ordem de bytes diferente da textual.
    if nome == "MOV dp,dp":                 # FA: bytes = origem, destino
        return [(b[1], "leitura", ""), (b[2], "escrita", "")]
    if nome in ("MOV dp,#imm", "CMP dp,#imm"):   # bytes = imediato, dp
        acesso = "escrita" if mnem == "MOV" else "leitura"
        return [(b[2], acesso, "")]
    # Operandos de memoria "puros" (ignora indiretos [dp]+Y: o dp e ponteiro).
    for n, op in enumerate(ops):
        if "[" in op:
            continue
        a, idx = endereco(op, 1)
        if a is None:
            continue
        if mnem in ("MOV", "MOVW"):
            acesso = "escrita" if n == 0 else "leitura"
        elif len(ops) == 1:                  # INC/DEC/ASL/LSR/ROL/INCW dp...
            acesso = "leitura/escrita"
        else:
            acesso = "leitura"
        res.append((a, acesso, idx))
        if mnem in ("MOVW", "ADDW", "INCW") and not idx:
            res.append((a + 1, acesso, idx))   # palavra de 16 bits: a e a+1
    return res


def acessos_io(ins):
    """Subconjunto de operandos_memoria em $F0-$FF (pagina 0 do SPC700)."""
    return [(a, ac, ix) for (a, ac, ix) in operandos_memoria(ins) if 0xF0 <= a <= 0xFF]


def texto_operando(ins, saidas):
    """Reescreve 'MOV A,dp' como 'MOV A,$F4' etc. Caracteres dp/abs/#imm/rel
    sao trocados pelos valores reais, na ordem textual."""
    nome, b = ins["nome"], ins["bytes"]
    if " " not in nome:
        return nome
    if nome in ("MOV dp,dp",):
        vals = ["$%02X" % b[2], "$%02X" % b[1]]
    elif nome in ("MOV dp,#imm", "CMP dp,#imm"):
        vals = ["$%02X" % b[2], "#$%02X" % b[1]]
    elif "rel" in nome:
        r = b[1] - 256 if b[1] >= 128 else b[1]
        vals = ["L_" + h4((ins["pc"] + ins["len"] + r) & 0xFFFF)]
    else:
        vals = []
        for tok in RE_OPERANDO.findall(nome):
            if tok == "dp":
                vals.append("$%02X" % b[1])
            elif tok == "abs":
                vals.append("$%04X" % (b[1] | (b[2] << 8)))
            else:  # #imm
                vals.append("#$%02X" % b[1])
    it = iter(vals)
    return RE_OPERANDO.sub(lambda m: next(it, m.group(0)), nome)


def corpo_da_rotina(entrada, instr, saidas):
    """Instrucoes alcancaveis da entrada sem entrar em call, ate RET.
    Retorna (conjunto de pcs, arestas internas {pc: [destinos]})."""
    vistos = {}
    pilha = [entrada]
    ep = instr[entrada]["epoch"]
    while pilha:
        pc = pilha.pop()
        if pc in vistos or pc not in instr or instr[pc]["epoch"] != ep:
            continue
        ins = instr[pc]
        dest = []
        if ins["nome"].startswith("CALL"):
            dest = [pc + ins["len"]]          # depois da call segue o corpo
        else:
            for (a, k) in saidas.get(pc, []):
                if k in K_SEGUE and a not in dest:
                    dest.append(a)
        dest = [a for a in dest if a in instr and instr[a]["epoch"] == ep]
        vistos[pc] = dest
        pilha.extend(dest)
    return vistos


def sccs(grafo):
    """Tarjan recursivo; devolve lista de componentes (listas de nos)."""
    idx, baixo, pilha, na_pilha, saida = {}, {}, [], set(), []
    cont = [0]

    def vai(v):
        idx[v] = baixo[v] = cont[0]
        cont[0] += 1
        pilha.append(v)
        na_pilha.add(v)
        for w in grafo.get(v, []):
            if w not in idx:
                vai(w)
                baixo[v] = min(baixo[v], baixo[w])
            elif w in na_pilha:
                baixo[v] = min(baixo[v], idx[w])
        if baixo[v] == idx[v]:
            comp = []
            while True:
                w = pilha.pop()
                na_pilha.discard(w)
                comp.append(w)
                if w == v:
                    break
            saida.append(comp)

    for v in list(grafo):
        if v not in idx:
            vai(v)
    return saida


def fmt_regs(regs):
    """regs: {end: set(acessos)} -> texto legivel."""
    partes = []
    for a in sorted(regs):
        ac = regs[a]
        if "leitura/escrita" in ac or ("leitura" in ac and "escrita" in ac):
            t = "leitura/escrita"
        else:
            t = "leitura" if "leitura" in ac else "escrita"
        partes.append("$%02X(%s) %s" % (a & 0xFF if a < 0x100 else a, NOMES_IO.get(a, "?"), t))
    return "; ".join(partes)


def main():
    sys.setrecursionlimit(20000)
    ap = argparse.ArgumentParser(description="Mapa do driver de som do RNRR (SPC700)")
    ap.add_argument("--saida", default=os.path.join("build", "mapa_som"))
    ap.add_argument("--entrada", default=ENTRADA_JSON)
    args = ap.parse_args()

    if not os.path.isfile(args.entrada):
        print("ERRO: nao achei %s" % args.entrada, file=sys.stderr)
        return 1
    d, instr, saidas = carregar(args.entrada)
    pasta = args.saida if os.path.isabs(args.saida) else os.path.join(RAIZ, args.saida)
    os.makedirs(os.path.join(pasta, "rotinas"), exist_ok=True)

    entrada = int(d["initial_entry"], 16)

    # ---- 1. Rotinas -------------------------------------------------------
    alvos_call = set()
    alvos_tab = collections.defaultdict(set)      # alvo -> {pc do despacho}
    tab_alvos = collections.defaultdict(set)      # pc do despacho -> {alvos}
    for de, lst in saidas.items():
        for (a, k) in lst:
            if k == K_CALL:
                alvos_call.add(a)
            elif k == K_TAB:
                alvos_tab[a].add(de)
                tab_alvos[de].add(a)
    entradas = {entrada} | alvos_call | set(alvos_tab)
    entradas = sorted(a for a in entradas if a in instr)

    corpos = {e: corpo_da_rotina(e, instr, saidas) for e in entradas}

    # Em que rotinas cada instrucao esta (corpos podem compartilhar caudas).
    dono = collections.defaultdict(set)
    for e, c in corpos.items():
        for pc in c:
            dono[pc].add(e)

    chamadas = {e: set() for e in entradas}       # e -> rotinas chamadas
    chamadores = {e: set() for e in entradas}     # e -> rotinas que chamam
    for e, c in corpos.items():
        for pc in c:
            for (a, k) in saidas.get(pc, []):
                if k == K_CALL and a in chamadas:
                    chamadas[e].add(a)
                    chamadores[a].add(e)

    def nome(e):
        return "ENTRADA" if e == entrada else "S_" + h4(e)

    linhas = []
    info = {}
    for e in entradas:
        c = corpos[e]
        regs = collections.defaultdict(set)
        for pc in c:
            for (a, ac, ix) in acessos_io(instr[pc]):
                regs[a].add(ac)
                if ix:
                    regs[a].add("leitura")  # indexado: so sinaliza o acesso
        ins_n = len(c)
        nb = sum(instr[pc]["len"] for pc in c)
        cy = sum(instr[pc]["ciclos"] for pc in c)
        epochs = sorted({instr[pc]["epoch"] for pc in c})
        quem = sorted(nome(x) for x in chamadores[e])
        quem += ["TAB_" + h4(p) for p in sorted(alvos_tab.get(e, ()))]
        if e == entrada:
            quem.insert(0, "(partida do IPL)")
        info[e] = {"regs": regs, "n": ins_n, "bytes": nb, "ciclos": cy,
                   "portas": any(a in PORTAS for a in regs),
                   "dsp_w": any(a in DSP and ("escrita" in regs[a] or "leitura/escrita" in regs[a])
                                for a in regs),
                   "dsp": any(a in DSP for a in regs),
                   "timers": any(a in TIMERS for a in regs)}
        linhas.append([h4(e), nome(e), ins_n, nb, cy, " ".join(quem),
                       " ".join(nome(x) for x in sorted(chamadas[e])),
                       fmt_regs(regs), "+".join(epochs)])

    with open(os.path.join(pasta, "rotinas.csv"), "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["endereco", "nome", "instrucoes", "bytes", "ciclos_base",
                    "chamadores", "chamadas", "registradores", "epoch"])
        w.writerows(linhas)

    # ---- 2. Listagens -----------------------------------------------------
    for e in entradas:
        c = corpos[e]
        rotulos = set()
        for pc, dest in c.items():
            ins = instr[pc]
            if ins["nome"].startswith("CALL"):
                continue
            for (a, k) in saidas.get(pc, []):
                if k in ("conditional branch", "unconditional branch", "direct jump"):
                    rotulos.add(a)
        out = ["; %s  (%s)  %d instrucoes, %d bytes, %d ciclos base" % (
            nome(e), h4(e), info[e]["n"], info[e]["bytes"], info[e]["ciclos"]),
            "; chamadores: " + (linhas[entradas.index(e)][5] or "-"),
            "; epoch: " + linhas[entradas.index(e)][8], ""]
        for pc in sorted(c):
            ins = instr[pc]
            if pc in rotulos:
                out.append("L_%s:" % h4(pc))
            extra = ""
            ioacc = acessos_io(ins)
            if ioacc:
                extra = "; " + ", ".join("$%02X %s %s" % (a, NOMES_IO.get(a, "?"), ac)
                                         for (a, ac, ix) in ioacc)
            texto = texto_operando(ins, saidas)
            if ins["nome"].startswith(("CALL", "JMP abs")):
                alvo = ins["bytes"][1] | (ins["bytes"][2] << 8)
                texto = "%s %s" % (ins["nome"].split()[0],
                                   ("S_" if ins["nome"].startswith("CALL") else "L_") + h4(alvo))
            out.append("%s  %-8s  %-22s ; ciclos %d%s" % (
                h4(pc), ins["bytes"].hex().upper(), texto, ins["ciclos"],
                ("  " + extra) if extra else ""))
            if ins["nome"] == "RET" and pc in tab_alvos:
                out.append("      ; despacho por tabela: %d alvos" % len(tab_alvos[pc]))
        with open(os.path.join(pasta, "rotinas", "S_%s.txt" % h4(e)), "w", encoding="utf-8") as f:
            f.write("\n".join(out) + "\n")

    # ---- 3. Resumo --------------------------------------------------------
    r = []
    s = d["summary"]
    n_drv = sum(1 for i in instr.values() if i["epoch"] == "UPLOADED_DRIVER")
    bytes_drv = sum(i["len"] for i in instr.values() if i["epoch"] == "UPLOADED_DRIVER")
    r.append("MAPA DO PROGRAMA DE SOM (SPC700) - Rock n' Roll Racing")
    r.append("Fonte: %s" % os.path.relpath(args.entrada, RAIZ))
    r.append("")
    r.append("TOTAIS")
    r.append("  instrucoes: %d (driver carregado: %d; IPL fixo: %d), arestas: %d" % (
        len(instr), n_drv, len(instr) - n_drv, sum(len(v) for v in saidas.values())))
    r.append("  bytes de codigo do driver (instrucoes alcancadas): %d" % bytes_drv)
    r.append("  entrada inicial: %s; maxima profundidade de retorno na analise: %s" % (
        h4(entrada), s.get("maximum_return_depth")))
    r.append("  rotinas: %d (alvos de call: %d; alvos de despacho por tabela: %d)" % (
        len(entradas), len(alvos_call), len(alvos_tab)))
    r.append("  frontes abertas: %s; terminais: %s" % (s.get("frontier_count"),
             ", ".join("%s (%s)" % (t["pc"], t["kind"]) for t in d.get("terminals", []))))
    soma_cy = sum(info[e]["ciclos"] for e in entradas)
    r.append("  soma dos ciclos base dos corpos (corpos podem compartilhar cauda): %d" % soma_cy)
    r.append("")

    # Arvore de chamadas
    r.append("ARVORE DE CHAMADAS a partir de ENTRADA (%s), profundidade 5" % h4(entrada))
    r.append("  legenda: [P]=portas $F4-$F7 (65816)  [D]=DSP $F2/$F3  [T]=timers  "
             "(*)=ja mostrada acima  ...=corte por profundidade")
    mostradas = set()

    def marcas(e):
        i = info[e]
        m = ("P" if i["portas"] else "") + ("D" if i["dsp"] else "") + ("T" if i["timers"] else "")
        return " [%s]" % m if m else ""

    def arvore(e, prof, recuo):
        rep = e in mostradas
        r.append("%s%s %s%s  (%d ins, %d ciclos)%s" % (
            "  " * recuo, "-" if recuo else "*", nome(e), marcas(e),
            info[e]["n"], info[e]["ciclos"], " (*)" if rep else ""))
        if rep:
            return
        mostradas.add(e)
        filhos = sorted(chamadas[e])
        if prof == 5:
            if filhos:
                r.append("%s  ..." % ("  " * recuo))
            return
        for x in filhos:
            arvore(x, prof + 1, recuo + 1)

    arvore(entrada, 0, 1)
    r.append("")

    # Tabelas de despacho
    r.append("TABELAS DE DESPACHO (RET com enderecos empilhados; provadas pela base)")
    for p in d.get("dynamic_return_table_proofs", []):
        pc = int(p["pc"], 16)
        # O RET do despacho fica numa cauda compartilhada por muitas rotinas:
        # mostra so as primeiras e a contagem.
        donos = sorted(dono.get(pc, ()))
        r.append("  despacho em %s (idioma a partir de %s), esta no corpo de %d rotina(s): %s%s" % (
            p["pc"], p["idiom_start"], len(donos), ", ".join(nome(x) for x in donos[:6]) or "?",
            ", ..." if len(donos) > 6 else ""))
        tb = p.get("table_byte_addresses")
        alvos = sorted(tab_alvos.get(pc, ()))
        r.append("    alvos distintos (pelas arestas): %d; faixa de dados da tabela: %s" % (
            len(alvos), (("%s..%s (%d enderecos)" % (tb[0], tb[-1], len(tb)))
                         if isinstance(tb, list) and tb else str(tb)[:80])))
        r.append("    alvos: " + " ".join(h4(a) for a in alvos))
    r.append("")

    # Quem fala com o 65816 e com o DSP
    def lista(titulo, pred):
        r.append(titulo)
        achou = [e for e in entradas if pred(e)]
        for e in achou:
            r.append("  %s (%s): %s" % (nome(e), h4(e), fmt_regs(info[e]["regs"])))
        if not achou:
            r.append("  (nenhuma)")
        r.append("")

    lista("ROTINAS QUE FALAM COM O 65816 (portas $F4-$F7)", lambda e: info[e]["portas"])
    lista("ROTINAS QUE ESCREVEM NO DSP ($F2/$F3)", lambda e: info[e]["dsp_w"])
    lista("ROTINAS QUE SO LEEM O DSP ($F2/$F3)", lambda e: info[e]["dsp"] and not info[e]["dsp_w"])
    lista("ROTINAS QUE USAM TIMERS ($FA-$FF) ou CONTROLE ($F1)",
          lambda e: info[e]["timers"] or 0xF1 in info[e]["regs"])

    # Laco principal: componentes fortemente conexos dentro de cada rotina que
    # leem timer ou porta (esperando evento). Destaca os da ENTRADA.
    r.append("LACOS DE ESPERA (volta para si mesma lendo timer $FD-$FF ou porta $F4-$F7)")
    cand = []
    for e in entradas:
        for comp in sccs(corpos[e]):
            if len(comp) == 1 and comp[0] not in corpos[e][comp[0]]:
                continue
            le = set()
            for pc in comp:
                for (a, ac, ix) in acessos_io(instr[pc]):
                    if (a in PORTAS or a >= 0xFD) and "escrita" != ac:
                        le.add(a)
            if le:
                cand.append((e, sorted(comp), le))
    cand.sort(key=lambda x: (x[0] != entrada, -len(x[1])))
    for (e, comp, le) in cand[:12]:
        chamam = sorted({a for pc in comp for (a, k) in saidas.get(pc, []) if k == K_CALL})
        r.append("  %s: laco %s..%s, %d instrucoes, le %s; chama: %s" % (
            nome(e), h4(comp[0]), h4(comp[-1]), len(comp),
            ", ".join("$%02X" % a for a in sorted(le)),
            " ".join("S_" + h4(a) for a in chamam) or "-"))
    if not cand:
        r.append("  (nenhum identificado pelas arestas)")
    prin = [x for x in cand if x[0] == entrada]
    if prin:
        e, comp, le = max(prin, key=lambda x: len(x[1]))
        r.append("  => provavel laco principal do driver: em ENTRADA, %s..%s (%d instrucoes)" % (
            h4(comp[0]), h4(comp[-1]), len(comp)))
    r.append("")
    r.append("Saida gravada em %s (rotinas.csv, rotinas/, resumo.txt). Derivada da ROM: nao vai para o git." %
             os.path.relpath(pasta, RAIZ))

    with open(os.path.join(pasta, "resumo.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(r) + "\n")

    print("rotinas: %d | instrucoes: %d | saida: %s" % (len(entradas), len(instr), pasta))
    return 0


if __name__ == "__main__":
    sys.exit(main())
