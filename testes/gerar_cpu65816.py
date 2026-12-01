#!/usr/bin/env python3
"""Gera build/gerado/cpu65816.inc: os casos do switch do laco do 65816 (nucleo/quadro_cpu.inc),
um por opcode do modo nativo, ja com o modo de enderecamento e a operacao.

Convencoes (as dos corpos da base, conferidas instrucao por instrucao com -DRNRR_CONFERE_CPU):
 - 16 bits: o 2o byte no mesmo banco, menos nos modos longos (long, long,X, [dp], [dp],Y);
 - RMW de 16 bits escreve o byte alto primeiro;
 - pilha, dp e sr no banco 0;
 - o barramento aberto (local ob) fica com o ultimo byte lido ou escrito da instrucao.
Cada caso so muda a CPU local e a memoria depois de conferir todos os enderecos (NAO = nao e
daqui: o corpo da base faz a instrucao). Macros e funcoes usadas: veja quadro_cpu.inc.

Uso: python3 testes/gerar_cpu65816.py <saida.inc>
"""
import os
import sys

ALU = {0x00: "ORA", 0x20: "AND", 0x40: "EOR", 0x60: "ADC", 0x80: "STA", 0xA0: "LDA", 0xC0: "CMP", 0xE0: "SBC"}
ALU_MODOS = {0x01: "dpxi", 0x03: "sr", 0x05: "dp", 0x07: "dpil", 0x09: "imm", 0x0D: "abs", 0x0F: "long",
             0x11: "dpiy", 0x12: "dpi", 0x13: "sriy", 0x15: "dpx", 0x17: "dpily", 0x19: "absy", 0x1D: "absx",
             0x1F: "longx"}


def ea(modo):
    """Codigo que calcula o endereco: (linhas, expressao do 2o byte)."""
    if modo == "dp":
        return ["const uint32_t ea = (uint16_t)(c.d + o1);"], "(uint16_t)(ea + 1u)"
    if modo == "dpx":
        return ["const uint32_t ea = (uint16_t)(c.d + o1 + c.x);"], "(uint16_t)(ea + 1u)"
    if modo == "dpy":
        return ["const uint32_t ea = (uint16_t)(c.d + o1 + c.y);"], "(uint16_t)(ea + 1u)"
    if modo == "sr":
        return ["const uint32_t ea = (uint16_t)(c.s + o1);"], "(uint16_t)(ea + 1u)"
    if modo == "abs":
        return ["const uint32_t ea = ((uint32_t)c.dbr << 16) | w1;"], "QC_MAIS1(ea)"
    if modo == "absx":
        return ["const uint32_t ea = ((((uint32_t)c.dbr << 16) | w1) + c.x) & 0xFFFFFFu;"], "QC_MAIS1(ea)"
    if modo == "absy":
        return ["const uint32_t ea = ((((uint32_t)c.dbr << 16) | w1) + c.y) & 0xFFFFFFu;"], "QC_MAIS1(ea)"
    if modo == "long":
        return ["const uint32_t ea = l1;"], "((ea + 1u) & 0xFFFFFFu)"
    if modo == "longx":
        return ["const uint32_t ea = (l1 + c.x) & 0xFFFFFFu;"], "((ea + 1u) & 0xFFFFFFu)"
    if modo in ("dpi", "dpiy", "dpxi"):
        base = "(uint16_t)(c.d + o1 + c.x)" if modo == "dpxi" else "(uint16_t)(c.d + o1)"
        lin = [f"const uint16_t pa = {base};",
               "const uint8_t *p0 = qc_pl0(m, pa), *p1 = qc_pl0(m, (uint16_t)(pa + 1u));",
               "if (!p0 || !p1) NAO;"]
        if modo == "dpiy":
            lin.append("const uint32_t ea = ((((uint32_t)c.dbr << 16) | (uint32_t)(*p0 | (*p1 << 8))) + c.y) & 0xFFFFFFu;")
        else:
            lin.append("const uint32_t ea = ((uint32_t)c.dbr << 16) | (uint32_t)(*p0 | (*p1 << 8));")
        return lin, "QC_MAIS1(ea)"
    if modo in ("dpil", "dpily"):
        lin = ["const uint16_t pa = (uint16_t)(c.d + o1);",
               "const uint8_t *p0 = qc_pl0(m, pa), *p1 = qc_pl0(m, (uint16_t)(pa + 1u)), *p2 = qc_pl0(m, (uint16_t)(pa + 2u));",
               "if (!p0 || !p1 || !p2) NAO;"]
        if modo == "dpily":
            lin.append("const uint32_t ea = ((uint32_t)(*p0 | (*p1 << 8) | (*p2 << 16)) + c.y) & 0xFFFFFFu;")
        else:
            lin.append("const uint32_t ea = (uint32_t)(*p0 | (*p1 << 8) | (*p2 << 16));")
        return lin, "((ea + 1u) & 0xFFFFFFu)"
    if modo == "sriy":
        lin = ["const uint16_t pa = (uint16_t)(c.s + o1);",
               "const uint8_t *p0 = qc_pl0(m, pa), *p1 = qc_pl0(m, (uint16_t)(pa + 1u));",
               "if (!p0 || !p1) NAO;",
               "const uint32_t ea = ((((uint32_t)c.dbr << 16) | (uint32_t)(*p0 | (*p1 << 8))) + c.y) & 0xFFFFFFu;"]
        return lin, "QC_MAIS1(ea)"
    raise ValueError(modo)


TAM = {"dp": 2, "dpx": 2, "dpy": 2, "sr": 2, "abs": 3, "absx": 3, "absy": 3, "long": 4, "longx": 4,
       "dpi": 2, "dpiy": 2, "dpxi": 2, "dpil": 2, "dpily": 2, "sriy": 2}
BANCO0 = {"dp", "dpx", "dpy", "sr"}


def leitura(modo, w, destino="v"):
    """Le w ('8', '16' ou 'r' = pela largura runtime 'larg') para destino; ob = ultimo byte."""
    lin, mais1 = ea(modo)
    pl = "qc_pl0" if modo in BANCO0 else "qc_pl"
    lin.append(f"const uint8_t *q0 = {pl}(m, ea); if (!q0) NAO;")
    if w == "8":
        lin.append(f"const uint16_t {destino} = *q0; ob = (uint8_t){destino};")
    else:
        lin.append(f"const uint8_t *q1 = {pl}(m, {mais1}); if (!q1) NAO;")
        lin.append(f"const uint16_t {destino} = (uint16_t)(*q0 | (*q1 << 8)); ob = *q1;")
    return lin


def escrita(modo, w, valor):
    lin, mais1 = ea(modo)
    pe = "qc_pe0" if modo in BANCO0 else "qc_pe"
    lin.append(f"uint8_t *q0 = {pe}(m, ea); if (!q0) NAO;")
    if w == "8":
        lin.append(f"QC_ESC(q0, ea, (uint8_t)({valor}));")
    else:
        lin.append(f"uint8_t *q1 = {pe}(m, {mais1}); if (!q1) NAO;")
        lin.append(f"QC_ESC(q0, ea, (uint8_t)({valor})); QC_ESC(q1, {mais1}, (uint8_t)(({valor}) >> 8));")
    return lin


def alu(nome, w, v):
    """Operacao do grupo ALU no acumulador; w = '8' ou '16'."""
    if w == "8":
        if nome == "ORA": return [f"c.a = (uint16_t)((c.a & 0xFF00u) | ((c.a | {v}) & 0xFFu)); QNZ8(c.a);"]
        if nome == "AND": return [f"c.a = (uint16_t)((c.a & 0xFF00u) | ((c.a & {v}) & 0xFFu)); QNZ8(c.a);"]
        if nome == "EOR": return [f"c.a = (uint16_t)((c.a & 0xFF00u) | ((c.a ^ {v}) & 0xFFu)); QNZ8(c.a);"]
        if nome == "LDA": return [f"c.a = (uint16_t)((c.a & 0xFF00u) | ({v} & 0xFFu)); QNZ8(c.a);"]
        if nome == "CMP": return [f"QC_CMP8(c.a, {v});"]
        if nome == "ADC": return [f"QC_ADC8({v});"]
        if nome == "SBC": return [f"QC_SBC8({v});"]
    else:
        if nome == "ORA": return [f"c.a |= {v}; QNZ16(c.a);"]
        if nome == "AND": return [f"c.a &= {v}; QNZ16(c.a);"]
        if nome == "EOR": return [f"c.a ^= {v}; QNZ16(c.a);"]
        if nome == "LDA": return [f"c.a = {v}; QNZ16(c.a);"]
        if nome == "CMP": return [f"QC_CMP16(c.a, {v});"]
        if nome == "ADC": return [f"QC_ADC16({v});"]
        if nome == "SBC": return [f"QC_SBC16({v});"]
    raise ValueError(nome)


def bloco(lin, ind="    "):
    return "\n".join(ind + l for l in lin)


def caso(op, corpo8, corpo16, larg, tam, comentario):
    """corpo8/corpo16: linhas para cada largura (ou corpo8 so, se corpo16 is None)."""
    out = [f"case 0x{op:02X}: /* {comentario} */"]
    if corpo16 is None:
        out.append("{")
        out.append(bloco(corpo8))
        out.append("}")
    else:
        out.append(f"if ({larg}) {{")
        out.append(bloco(corpo8))
        out.append("} else {")
        out.append(bloco(corpo16))
        out.append("}")
    if tam is not None:
        out.append(f"c.pc = (uint16_t)(pc + {tam}u); goto feita;")
    else:
        out.append("goto feita;")
    return "\n".join(out)


def gera():
    casos = {}
    # ----- grupo ALU
    for base, nome in ALU.items():
        for off, modo in ALU_MODOS.items():
            op = base + off
            if op == 0x89:
                # BIT #: so Z
                casos[op] = ("case 0x89: /* BIT # */\n"
                             "if (m8) { QF(JS_P_Z, ((c.a & 0xFFu) & o1) == 0u); c.pc = (uint16_t)(pc + 2u); }\n"
                             "else { QF(JS_P_Z, (c.a & w1) == 0u); c.pc = (uint16_t)(pc + 3u); }\ngoto feita;")
                continue
            if modo == "imm":
                casos[op] = (f"case 0x{op:02X}: /* {nome} # */\n"
                             f"if (m8) {{\n{bloco(alu(nome, '8', 'o1'))}\n    c.pc = (uint16_t)(pc + 2u);\n}} else {{\n"
                             f"{bloco(alu(nome, '16', 'w1'))}\n    c.pc = (uint16_t)(pc + 3u);\n}}\ngoto feita;")
                continue
            if nome == "STA":
                casos[op] = caso(op, escrita(modo, "8", "c.a"), escrita(modo, "16", "c.a"), "m8", TAM[modo], f"STA {modo}")
            else:
                c8 = leitura(modo, "8") + alu(nome, "8", "v")
                c16 = leitura(modo, "16") + alu(nome, "16", "v")
                casos[op] = caso(op, c8, c16, "m8", TAM[modo], f"{nome} {modo}")
    # ----- LDX LDY STX STY STZ CPX CPY BIT
    def ldreg(reg, w):
        return [f"{reg} = (uint16_t)(v & 0xFFu); QNZ8({reg});"] if w == "8" else [f"{reg} = v; QNZ16({reg});"]
    tabela = [
        (0xA2, "LDX", "imm"), (0xA6, "LDX", "dp"), (0xAE, "LDX", "abs"), (0xB6, "LDX", "dpy"), (0xBE, "LDX", "absy"),
        (0xA0, "LDY", "imm"), (0xA4, "LDY", "dp"), (0xAC, "LDY", "abs"), (0xB4, "LDY", "dpx"), (0xBC, "LDY", "absx"),
        (0x86, "STX", "dp"), (0x8E, "STX", "abs"), (0x96, "STX", "dpy"),
        (0x84, "STY", "dp"), (0x8C, "STY", "abs"), (0x94, "STY", "dpx"),
        (0x64, "STZ", "dp"), (0x74, "STZ", "dpx"), (0x9C, "STZ", "abs"), (0x9E, "STZ", "absx"),
        (0xE0, "CPX", "imm"), (0xE4, "CPX", "dp"), (0xEC, "CPX", "abs"),
        (0xC0, "CPY", "imm"), (0xC4, "CPY", "dp"), (0xCC, "CPY", "abs"),
        (0x24, "BIT", "dp"), (0x2C, "BIT", "abs"), (0x34, "BIT", "dpx"), (0x3C, "BIT", "absx"),
    ]
    for op, nome, modo in tabela:
        larg = "m8" if nome in ("STZ", "BIT") else "x8"
        reg = {"LDX": "c.x", "LDY": "c.y", "STX": "c.x", "STY": "c.y", "CPX": "c.x", "CPY": "c.y"}.get(nome)
        if modo == "imm":
            if nome.startswith("LD"):
                casos[op] = (f"case 0x{op:02X}: /* {nome} # */\n"
                             f"if (x8) {{ {reg} = (uint16_t)o1; QNZ8({reg}); c.pc = (uint16_t)(pc + 2u); }}\n"
                             f"else {{ {reg} = (uint16_t)w1; QNZ16({reg}); c.pc = (uint16_t)(pc + 3u); }}\ngoto feita;")
            else:
                casos[op] = (f"case 0x{op:02X}: /* {nome} # */\n"
                             f"if (x8) {{ QC_CMP8({reg}, o1); c.pc = (uint16_t)(pc + 2u); }}\n"
                             f"else {{ QC_CMP16({reg}, w1); c.pc = (uint16_t)(pc + 3u); }}\ngoto feita;")
            continue
        if nome in ("STX", "STY"):
            casos[op] = caso(op, escrita(modo, "8", reg), escrita(modo, "16", reg), larg, TAM[modo], f"{nome} {modo}")
        elif nome == "STZ":
            casos[op] = caso(op, escrita(modo, "8", "0"), escrita(modo, "16", "0"), larg, TAM[modo], f"STZ {modo}")
        elif nome.startswith("LD"):
            casos[op] = caso(op, leitura(modo, "8") + ldreg(reg, "8"), leitura(modo, "16") + ldreg(reg, "16"),
                             larg, TAM[modo], f"{nome} {modo}")
        elif nome.startswith("CP"):
            casos[op] = caso(op, leitura(modo, "8") + [f"QC_CMP8({reg}, v);"], leitura(modo, "16") + [f"QC_CMP16({reg}, v);"],
                             larg, TAM[modo], f"{nome} {modo}")
        else:  # BIT
            casos[op] = caso(op, leitura(modo, "8") + ["QF(JS_P_Z, ((c.a & 0xFFu) & v) == 0u); QF(JS_P_N, v & 0x80u); QF(JS_P_V, v & 0x40u);"],
                             leitura(modo, "16") + ["QF(JS_P_Z, (c.a & v) == 0u); QF(JS_P_N, v & 0x8000u); QF(JS_P_V, v & 0x4000u);"],
                             larg, TAM[modo], f"BIT {modo}")
    # ----- RMW na memoria
    rmw = {"ASL": 0x00, "ROL": 0x20, "LSR": 0x40, "ROR": 0x60, "DEC": 0xC0, "INC": 0xE0}
    for nome, base in rmw.items():
        for off, modo in ((0x06, "dp"), (0x0E, "abs"), (0x16, "dpx"), (0x1E, "absx")):
            op = base + off
            corpos = {}
            for w in ("8", "16"):
                mask, sign = ("0xFFu", "0x80u") if w == "8" else ("0xFFFFu", "0x8000u")
                lin, mais1 = ea(modo)
                pe = "qc_pe0" if modo in BANCO0 else "qc_pe"
                # RMW na ROM (escrita para o lixo) vai pela base: o ponteiro de escrita nao serve para ler
                lin.append(f"uint8_t *q0 = {pe}(m, ea); if (!q0 || q0 == &g_qc_lixo) NAO;")
                if w == "16":
                    lin.append(f"uint8_t *q1 = {pe}(m, {mais1}); if (!q1 || q1 == &g_qc_lixo) NAO;")
                    lin.append("const uint16_t v = (uint16_t)(*q0 | (*q1 << 8));")
                else:
                    lin.append("const uint16_t v = *q0;")
                if nome == "ASL": lin.append(f"QF(JS_P_C, v & {sign}); const uint16_t r = (uint16_t)((v << 1) & {mask});")
                if nome == "LSR": lin.append("QF(JS_P_C, v & 1u); const uint16_t r = (uint16_t)(v >> 1);")
                if nome == "ROL": lin.append(f"const uint16_t cin = (uint16_t)(c.p & JS_P_C); QF(JS_P_C, v & {sign}); const uint16_t r = (uint16_t)(((v << 1) | cin) & {mask});")
                if nome == "ROR": lin.append(f"const uint16_t cin = (uint16_t)(c.p & JS_P_C); QF(JS_P_C, v & 1u); const uint16_t r = (uint16_t)((v >> 1) | (cin ? {sign} : 0u));")
                if nome == "INC": lin.append(f"const uint16_t r = (uint16_t)((v + 1u) & {mask});")
                if nome == "DEC": lin.append(f"const uint16_t r = (uint16_t)((v - 1u) & {mask});")
                if w == "16":
                    lin.append(f"QNZ16(r); QC_ESC(q1, {mais1}, (uint8_t)(r >> 8)); QC_ESC(q0, ea, (uint8_t)r);")
                else:
                    lin.append("QNZ8(r); QC_ESC(q0, ea, (uint8_t)r);")
                corpos[w] = lin
            casos[op] = caso(op, corpos["8"], corpos["16"], "m8", TAM[modo], f"{nome} {modo}")
    return casos


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    saida = sys.argv[1]
    casos = gera()
    os.makedirs(os.path.dirname(os.path.abspath(saida)), exist_ok=True)
    temp = f"{saida}.{os.getpid()}.tmp"   # unico: duas geracoes ao mesmo tempo nao se atrapalham
    with open(temp, "w", encoding="utf-8") as f:
        f.write("/* gerado por testes/gerar_cpu65816.py - nao editar */\n")
        for op in sorted(casos):
            f.write(casos[op] + "\n")
    os.replace(temp, saida)
    print(f"65816: {len(casos)} opcodes gerados em {saida}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
