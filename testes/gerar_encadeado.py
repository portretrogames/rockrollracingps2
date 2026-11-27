#!/usr/bin/env python3
"""Gera build/gerado/encadeado.inc: o codigo do 65816 do jogo com cada instrucao
(contexto) virando uma funcao C propria, com os parametros ja como constantes, e as
instrucoes encadeadas pelo indice do sucessor (v3d, etapa 2 da reescrita em C).

Base: os mesmos dados que o nucleo usa hoje (sem editar nada na referencia):
  - os modelos (templates) de js_v10_2_compact_templates.c: o corpo C de cada tipo de
    instrucao, com os parametros p[N];
  - os blocos js_v10_2_compact_group_*.c: chave do contexto -> modelo + parametros;
  - a tabela de planos de tempo (js_v10_2_timing.c): endereco, tamanho e bytes, para os
    ciclos da busca e para saber se a instrucao esta na ROM.
O corpo gerado e o do modelo com p[N] trocado pelo valor. O "return" do modelo vira:
  - guard_successor  -> conta do tempo (jsv10_2_rapido_depois) e salto para o indice do
    sucessor (a lista "allowed" do modelo, que a base provou);
  - JS_EXEC_STOP / js_stop_now(...) -> enc_falha (mesmo tratamento do laco rapido);
  - JS_EXEC_OK (RTI e afins, sucessor dinamico) -> conta do tempo e volta ao passo.
O arquivo e incluido no fim do modo rapido de nucleo/v10_2_machine.c (-DRNRR_ENCADEADO,
padrao), que define enc_antes/enc_depois/enc_falha. Fica em build/ (fora do git).

Uso: python3 testes/gerar_encadeado.py <pasta scpu> <js_v10_2_timing.c> <saida.inc>
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gerar_indice_corpos as idx  # noqa: E402  (le_bloco)

TEMPLATE = re.compile(
    r"static JSExecResult js_v10_2_template_([0-9A-Fa-f]{3})\(\s*JSCPU \*cpu, const JSBus \*bus, "
    r"JSStop \*stop, const uint32_t \*p\) \{\n(.*?)\n\}\n", re.S)
PARAM = re.compile(r"p\[(\d+)\]")
GUARD = re.compile(
    r"const uint32_t allowed\[\] = \{([^}]*)\};\s*\n\s*return js_v05c_guard_successor\(cpu, stop, "
    r"source_key, allowed, sizeof allowed / sizeof allowed\[0\], JS_STOP_UNPROVED_SUCCESSOR\);")
PLAN = re.compile(r"\{0x([0-9A-F]+)u,0x([0-9A-F]+)u,0x[0-9A-F]+u,0x[0-9A-F]+u,(\d+)u,(\d+)u,"
                  r"(?:\d+u,){16}(\d+)u,\{0x([0-9A-F]+)u,0x([0-9A-F]+)u,0x([0-9A-F]+)u,0x([0-9A-F]+)u\}")


def le_modelos(caminho):
    texto = open(caminho, encoding="utf-8").read()
    modelos = {}
    for num, corpo in TEMPLATE.findall(texto):
        linhas = corpo.split("\n")
        if not linhas[0].strip().startswith("(void)cpu;"):
            raise SystemExit(f"modelo {num}: primeira linha inesperada")
        modelos[int(num, 16)] = "\n".join(linhas[1:])
    if len(modelos) < 300:
        raise SystemExit(f"so {len(modelos)} modelos lidos")
    return modelos


def le_planos(caminho):
    planos = {}
    for chave, end, _op, tam, exe, b0, b1, b2, b3 in PLAN.findall(open(caminho, encoding="utf-8").read()):
        planos[int(chave, 16)] = (int(end, 16), int(tam), int(exe), [int(b, 16) for b in (b0, b1, b2, b3)])
    if len(planos) < 20000:
        raise SystemExit(f"so {len(planos)} planos lidos")
    return planos


# js_v10_2_access_clocks e js_v10_2_classify (v10_2_machine.c), em Python
def ciclos(a, ms):
    bg, page = (a >> 22) & 3, (a >> 8) & 0xFF
    if bg == 1:
        return 8
    if bg == 3:
        return 6 if ms else 8
    if page <= 0x1F:
        return 8
    if page <= 0x3F:
        return 6
    if page <= 0x41:
        return 12
    if page <= 0x5F:
        return 6
    if page <= 0x7F:
        return 8
    if bg == 0:
        return 8
    return 6 if ms else 8


def na_rom(a):
    bank, off = (a >> 16) & 0xFF, a & 0xFFFF
    if bank in (0x7E, 0x7F):
        return False
    return off >= 0x8000   # nos bancos de sistema abaixo de $8000 e WRAM/registrador/open bus


def endereco(plano, i):
    a = plano[0]
    return (a & 0xFF0000) | ((a + i) & 0xFFFF)


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    pasta, tempo, saida = sys.argv[1:]
    modelos = le_modelos(os.path.join(pasta, "js_v10_2_compact_templates.c"))
    planos = le_planos(tempo)
    import glob
    contextos = {}
    for b in sorted(glob.glob(os.path.join(pasta, "js_v10_2_compact_group_*.c"))):
        recs, pars = idx.le_bloco(b)
        for chave, desl, modelo in recs:
            contextos[chave] = (modelo, pars, desl)
    chaves = sorted(contextos)
    # so entram os contextos que o modo rapido executa (mesma regra de jsv10_2_plano)
    rapidos = []
    for k in chaves:
        pl = planos.get(k)
        if not pl or not pl[2] or not 1 <= pl[1] <= 4:
            continue
        if all(na_rom(endereco(pl, i)) for i in range(pl[1])):
            rapidos.append(k)
    indice = {k: i for i, k in enumerate(rapidos)}
    out = []
    w = out.append
    w("/* gerado por testes/gerar_encadeado.py - nao editar (fica em build/, fora do git) */")
    w(f"/* {len(rapidos)} contextos encadeados de {len(chaves)} */")
    w(f"#define ENC_N {len(rapidos)}u")
    w("static const uint32_t g_enc_chave[ENC_N] = {")
    for i in range(0, len(rapidos), 8):
        w("    " + ",".join(f"0x{k:08X}u" for k in rapidos[i:i + 8]) + ",")
    w("};")
    sem_sucessor = 0
    for i, k in enumerate(rapidos):
        modelo, pars, desl = contextos[k]
        corpo = modelos[modelo]
        corpo = PARAM.sub(lambda mm: f"0x{pars[desl + int(mm.group(1))]:X}u", corpo)
        pl = planos[k]
        b0 = sum(ciclos(endereco(pl, j), 0) for j in range(pl[1]))
        b1 = sum(ciclos(endereco(pl, j), 1) for j in range(pl[1]))
        g = GUARD.search(corpo)
        if g:
            permitidos = [int(v, 16) for v in re.findall(r"0x([0-9A-F]+)u", g.group(1))]
            casos = " ".join(f"case 0x{v:08X}u: nx={indice[v]}; break;" for v in permitidos if v in indice)
            troca = ("const uint32_t allowed[] = {" + g.group(1) + "};\n"
                     "    { uint32_t kk=js_cpu_context_key(cpu); int32_t nx=-1;\n"
                     "      if(!enc_permitido(kk,allowed,sizeof allowed/sizeof allowed[0]))\n"
                     "        return enc_falha(e,js_v05c_guard_successor(cpu, stop, source_key, allowed, "
                     "sizeof allowed / sizeof allowed[0], JS_STOP_UNPROVED_SUCCESSOR));\n"
                     f"      switch(kk){{ {casos} default: break; }}\n"
                     "      return enc_depois(e,P_,nx); }")
            corpo = corpo[:g.start()] + troca + corpo[g.end():]
        else:
            sem_sucessor += 1
        corpo = corpo.replace("return JS_EXEC_STOP;", "return enc_falha(e,JS_EXEC_STOP);")
        corpo = re.sub(r"return (js_stop_now\([^;]*\));", r"return enc_falha(e,\1);", corpo)
        corpo = corpo.replace("return JS_EXEC_OK;", "return enc_depois(e,P_,-1);")
        if re.search(r"\breturn (?!enc_)", corpo):
            raise SystemExit(f"contexto {k:08X} (modelo {modelo:03X}): return que nao sei trocar")
        ultimo = pl[3][pl[1] - 1]
        w(f"static int32_t enc_{i}(RnrrEnc *e) {{ /* {k:08X} {pl[0]:06X} modelo {modelo:03X} */")
        w(f"    const JSV10_2TimingPlan *P_ = enc_antes(e, {i}u, {b0}u, {b1}u, 0x{ultimo:02X}u, {pl[1]}u);")
        w("    JSCPU *cpu = &e->m->cpu; const JSBus *bus = &e->bus; JSStop *stop = &e->stop;")
        w("    if (!P_) return -2;")
        w("    (void)cpu; (void)bus; (void)stop;")
        w(corpo)
        w("}")
    w("static int32_t (*const g_enc_fn[ENC_N])(RnrrEnc *) = {")
    for i in range(0, len(rapidos), 8):
        w("    " + ",".join(f"enc_{j}" for j in range(i, min(i + 8, len(rapidos)))) + ",")
    w("};")
    os.makedirs(os.path.dirname(os.path.abspath(saida)), exist_ok=True)
    temp = saida + ".tmp"
    with open(temp, "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")
    os.replace(temp, saida)
    print(f"encadeado: {len(rapidos)} contextos de {len(chaves)}, {sem_sucessor} sem lista de sucessores -> {saida}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
