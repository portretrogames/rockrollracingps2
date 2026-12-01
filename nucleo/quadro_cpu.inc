/* quadro_cpu.inc - PS2 v4k: o 65816 em laco, com os registradores em variaveis locais
 * (incluido pelo quadro.c, depois do quadro_rotinas.inc).
 *
 * O caminho de sempre (js_quadro_roda) roda uma instrucao por vez: busca o plano, chama o
 * corpo generico da base (registradores na memoria, parametros numa tabela) e volta ao laco
 * dos eventos (~160 instrucoes do EE por instrucao do 65816). Aqui as instrucoes do modo
 * nativo leem o opcode e os operandos da ROM e rodam com a CPU numa copia local, ate o
 * proximo evento. Um switch so pelo opcode: os casos de memoria (grupo ALU, LDX/LDY/STX/STY/
 * STZ/CPX/CPY/BIT e RMW) vem do testes/gerar_cpu65816.py (build/gerado/cpu65816.inc); o resto
 * (desvios, saltos, pilha, flags, transferencias) esta aqui. Mesmo resultado que os corpos da
 * base, com as mesmas convencoes deles:
 *  - leitura/escrita de 16 bits: o 2o byte no mesmo banco (endereco + 1 com volta em $FFFF),
 *    menos nos modos longos (long, long,X, [dp], [dp],Y), que andam os 24 bits;
 *  - RMW de 16 bits escreve o byte alto primeiro; pilha, dp e sr no banco 0;
 *  - o barramento aberto fica com o ultimo byte lido ou escrito (os bytes da instrucao nao
 *    passam pelo barramento: nos corpos eles sao parametros); JMP (abs,X) le a tabela pelo
 *    barramento, JSR (abs,X) le a tabela antes de empilhar;
 *  - o tempo: os mesmos ciclos do plano (a entrada da tabela direta, QEnt) e o MEMSEL de agora.
 * So entra o que e WRAM ou ROM: uma instrucao que tocaria outro endereco (I/O, PPU, som, DMA)
 * nao roda aqui (cada caso confere todos os enderecos antes de mudar algo; o barramento aberto
 * volta ao de antes) e vai pelo corpo da base, que e o certo para ela; o mesmo para o modo
 * emulacao, o modo decimal no ADC/SBC, opcodes raros (BRK, COP, WAI, STP, XCE, MVN/MVP,
 * TSB/TRB, WDM, JMP (abs), JML [abs]), instrucao sem entrada na tabela direta, PC nos lacos em
 * C (quadro_rotinas.inc) e na espera do quadro. Antes do laco nao pode haver interrupcao
 * pendente (o laco nao muda NMI/IRQ: so o I/O e os eventos mudam).
 * -DRNRR_SEM_CPU_LACO desliga. -DRNRR_CONFERE_CPU (PC) roda cada instrucao do laco, desfaz
 * e roda o corpo da base, e compara a CPU, as escritas e o barramento aberto. */
#if !defined(RNRR_CONFERIR) && !defined(RNRR_SEM_CPU_LACO) && !defined(RNRR_CONFERE_ROTINAS) && !defined(RNRR_TESTE_SEM_SPC)
#define Q_CPU_LACO 1

typedef struct { uint16_t a, x, y, d, s, pc; uint8_t dbr, pbr, p; } QC;

/* PCs onde o laco para antes de rodar (o laco do quadro trata): lacos em C, espera do quadro e,
 * com RNRR_MEDE_PARTES, a entrada e a saida das rotinas medidas */
static uint8_t g_qc_para[8192];
static uint8_t g_qc_para_ok;
static void qc_para_monta(void) {   /* das mesmas funcoes que decidem (sem lista copiada) */
    unsigned pc, k = 0;
    for (pc = 0x8000u; pc <= 0xFFFFu; pc++) {
        int para = pc == Q_PC_ESPERA;
#ifdef Q_ROTINAS_C
        para |= q_rotina_tipo((uint16_t)pc, &k) >= 0;
#endif
#ifdef RNRR_MEDE_PARTES
        para |= q_med_ponto((uint16_t)pc);
#endif
        if (para) g_qc_para[pc >> 3] |= (uint8_t)(1u << (pc & 7u));
    }
    (void)k;
    g_qc_para_ok = 1;
}
#define QC_PARA(pc) (g_qc_para[(pc) >> 3] & (1u << ((pc) & 7u)))

#ifdef RNRR_CONFERE_CPU
/* escritas feitas pelo laco (para desfazer e comparar) */
static struct { uint32_t a; uint8_t antes, v; } g_qc_esc[16];
static unsigned g_qc_nesc;
#define QC_REGISTRA(a_, antes_, v_) do { if (g_qc_nesc < 16u) { g_qc_esc[g_qc_nesc].a = (a_); g_qc_esc[g_qc_nesc].antes = (antes_); \
    g_qc_esc[g_qc_nesc].v = (v_); } g_qc_nesc++; } while (0)
#else
#define QC_REGISTRA(a_, antes_, v_) do { } while (0)
#endif

/* Ponteiros para o byte do endereco: WRAM ou ROM (as mesmas regras do q_le/q_escreve e da
 * memoria rapida dos corpos); 0 = outro (I/O, barramento aberto). A escrita na ROM vai para um
 * lixo (descartada). O do banco 0 (dp, pilha, sr) e mais curto. */
static uint8_t g_qc_lixo;
static inline const uint8_t *qc_pl0(JSV10_2Machine *m, uint32_t a) {
    a &= 0xFFFFu;
    if (a < 0x2000u) return &m->wram[a];
    if (a >= 0x8000u) return &m->rom[a & 0x7FFFu];
    return 0;
}
static inline uint8_t *qc_pe0(JSV10_2Machine *m, uint32_t a) {
    a &= 0xFFFFu;
    if (a < 0x2000u) return &m->wram[a];
    if (a >= 0x8000u) return &g_qc_lixo;
    return 0;
}
static inline const uint8_t *qc_pl(JSV10_2Machine *m, uint32_t a) {
    const uint32_t b = (a >> 16) & 0xFFu, o = a & 0xFFFFu;
    if ((b & 0xFEu) == 0x7Eu) return &m->wram[((b & 1u) << 16) | o];
    if (o >= 0x8000u) return &m->rom[((b & 0x1Fu) << 15) | (o & 0x7FFFu)];
    if (!(b & 0x40u) && o < 0x2000u) return &m->wram[o];
    return 0;
}
static inline uint8_t *qc_pe(JSV10_2Machine *m, uint32_t a) {
    const uint32_t b = (a >> 16) & 0xFFu, o = a & 0xFFFFu;
    if ((b & 0xFEu) == 0x7Eu) return &m->wram[((b & 1u) << 16) | o];
    if (o >= 0x8000u) return &g_qc_lixo;
    if (!(b & 0x40u) && o < 0x2000u) return &m->wram[o];
    return 0;
}
#define QC_MAIS1(a_) (((a_) & 0xFF0000u) | (((a_) + 1u) & 0xFFFFu))
#define QC_ESC(p_, a_, v_) do { const uint8_t v__ = (uint8_t)(v_); QC_REGISTRA((a_), *(p_), v__); *(p_) = v__; ob = v__; } while (0)

/* flags */
#define QF(m_, on) (c.p = (uint8_t)((on) ? (c.p | (m_)) : (c.p & (uint8_t)~(m_))))
#define QNZ8(v) do { const uint8_t v_ = (uint8_t)(v); c.p = (uint8_t)((c.p & 0x7Du) | (v_ & 0x80u) | (v_ ? 0u : 2u)); } while (0)
#define QNZ16(v) do { const uint16_t v_ = (uint16_t)(v); c.p = (uint8_t)((c.p & 0x7Du) | ((v_ >> 8) & 0x80u) | (v_ ? 0u : 2u)); } while (0)
#define QC_CMP8(r, v) do { const uint16_t r_ = (uint16_t)((r) & 0xFFu), w_ = (uint16_t)((v) & 0xFFu); QF(JS_P_C, r_ >= w_); QNZ8(r_ - w_); } while (0)
#define QC_CMP16(r, v) do { const uint16_t r_ = (uint16_t)(r), w_ = (uint16_t)(v); QF(JS_P_C, r_ >= w_); QNZ16(r_ - w_); } while (0)
#define QC_ADC8(v) do { if (c.p & JS_P_D) NAO; { const uint32_t a_ = c.a & 0xFFu, b_ = (v) & 0xFFu, s_ = a_ + b_ + (c.p & JS_P_C); \
    QF(JS_P_V, (~(a_ ^ b_) & (a_ ^ s_) & 0x80u) != 0u); QF(JS_P_C, s_ > 0xFFu); \
    c.a = (uint16_t)((c.a & 0xFF00u) | (s_ & 0xFFu)); QNZ8(s_); } } while (0)
#define QC_ADC16(v) do { if (c.p & JS_P_D) NAO; { const uint32_t a_ = c.a, b_ = (uint16_t)(v), s_ = a_ + b_ + (c.p & JS_P_C); \
    QF(JS_P_V, (~(a_ ^ b_) & (a_ ^ s_) & 0x8000u) != 0u); QF(JS_P_C, s_ > 0xFFFFu); \
    c.a = (uint16_t)s_; QNZ16(s_); } } while (0)
#define QC_SBC8(v) do { if (c.p & JS_P_D) NAO; { const int32_t a_ = c.a & 0xFFu, b_ = (v) & 0xFFu, s_ = a_ - b_ - (int32_t)(1u - (c.p & JS_P_C)); \
    const uint8_t r_ = (uint8_t)s_; QF(JS_P_V, ((a_ ^ b_) & (a_ ^ r_) & 0x80) != 0); QF(JS_P_C, s_ >= 0); \
    c.a = (uint16_t)((c.a & 0xFF00u) | r_); QNZ8(r_); } } while (0)
#define QC_SBC16(v) do { if (c.p & JS_P_D) NAO; { const int32_t a_ = c.a, b_ = (uint16_t)(v), s_ = a_ - b_ - (int32_t)(1u - (c.p & JS_P_C)); \
    const uint16_t r_ = (uint16_t)s_; QF(JS_P_V, ((a_ ^ b_) & (a_ ^ r_) & 0x8000) != 0); QF(JS_P_C, s_ >= 0); \
    c.a = r_; QNZ16(r_); } } while (0)
#define LDX8or16(reg, v) do { if (x8) { (reg) = (uint16_t)((v) & 0xFFu); QNZ8(reg); } else { (reg) = (uint16_t)(v); QNZ16(reg); } } while (0)
#define LDA8or16(v) do { if (m8) { c.a = (uint16_t)((c.a & 0xFF00u) | ((v) & 0xFFu)); QNZ8(c.a); } else { c.a = (uint16_t)(v); QNZ16(c.a); } } while (0)
/* pilha no banco 0: confere os bytes antes, depois mexe */
#define PILHA_ESC(n_) uint8_t *s0_ = qc_pe0(m, c.s), *s1_ = (n_) > 1 ? qc_pe0(m, (uint16_t)(c.s - 1u)) : s0_, \
    *s2_ = (n_) > 2 ? qc_pe0(m, (uint16_t)(c.s - 2u)) : s0_; if (!s0_ || !s1_ || !s2_) NAO
#define PUSH_A(p_, v_) do { QC_ESC((p_), c.s, (v_)); c.s--; } while (0)
#define PILHA_LE(n_) const uint8_t *s1_ = qc_pl0(m, (uint16_t)(c.s + 1u)), *s2_ = (n_) > 1 ? qc_pl0(m, (uint16_t)(c.s + 2u)) : s1_, \
    *s3_ = (n_) > 2 ? qc_pl0(m, (uint16_t)(c.s + 3u)) : s1_, *s4_ = (n_) > 3 ? qc_pl0(m, (uint16_t)(c.s + 4u)) : s1_; \
    if (!s1_ || !s2_ || !s3_ || !s4_) NAO

/* Roda instrucoes ate o evento, ate uma que nao e daqui ou ate max. Devolve quantas rodaram. */
static __attribute__((noinline)) unsigned q_cpu_laco(JSV10_2Machine *m, uint32_t evento, unsigned max) {
    QC c;
    unsigned n = 0;
    JSCPU *cpu = &m->cpu;
    uint32_t vc = Q.vclock;                      /* local: as escritas de byte na WRAM poderiam ser o Q */
    const unsigned ms = m->memsel ? 1u : 0u;     /* so o $420D muda o MEMSEL (I/O: nao roda aqui) */
    uint8_t ob = m->open_bus;
    const QEnt *tab = 0;                         /* tabela direta do banco do programa */
    const uint8_t *rb = 0;                       /* o banco do programa na ROM */
    if (cpu->e || !m->rom) return 0;
    if (!g_qc_para_ok) qc_para_monta();
    c.a = cpu->a; c.x = cpu->x; c.y = cpu->y; c.d = cpu->d; c.s = cpu->s; c.pc = cpu->pc;
    c.dbr = cpu->dbr; c.pbr = cpu->pbr; c.p = cpu->p;
    while (n < max && vc < evento) {
        const QEnt *e;
        const uint8_t *code;
        uint32_t o1, w1, l1;
        uint8_t ob0;
        uint16_t pc;
        unsigned m8, x8;
#ifdef RNRR_PERFIL_PC
        const uint8_t pbr0 = c.pbr;
#endif
        if (!tab) {   /* comeco ou o banco do programa mudou */
            if ((c.pbr & 0xFEu) == 0x7Eu || !(tab = g_qtab[c.pbr])) break;   /* codigo na WRAM ou sem tabela */
            rb = m->rom + ((uint32_t)(c.pbr & 0x1Fu) << 15);
        }
        pc = c.pc;
        /* os 3 ultimos bytes do banco ficam com a base: os operandos lidos abaixo (ate code[3])
         * nao passam do banco nem do fim da ROM */
        if (!(pc & 0x8000u) || pc > 0xFFFCu || QC_PARA(pc)) break;
        e = &tab[pc & 0x7FFFu];
        if ((e->mc & 15u) != (8u | (((unsigned)c.p >> 4) & 3u))) break;
        code = rb + (pc & 0x7FFFu);
        o1 = code[1];
        w1 = o1 | ((uint32_t)code[2] << 8);
        l1 = w1 | ((uint32_t)code[3] << 16);
        m8 = (c.p & JS_P_M) != 0u; x8 = (c.p & JS_P_X) != 0u;
        ob0 = ob;
#define NAO goto nao_e_daqui
        switch (code[0]) {
#include "cpu65816.inc"
        /* ------------------------------------------------------------- desvios --- */
#define DESVIO(cond) { const uint16_t prox = (uint16_t)(pc + 2u); c.pc = (cond) ? (uint16_t)(prox + (int8_t)o1) : prox; goto feita; }
        case 0x10: DESVIO(!(c.p & JS_P_N))
        case 0x30: DESVIO(c.p & JS_P_N)
        case 0x50: DESVIO(!(c.p & JS_P_V))
        case 0x70: DESVIO(c.p & JS_P_V)
        case 0x80: DESVIO(1)
        case 0x90: DESVIO(!(c.p & JS_P_C))
        case 0xB0: DESVIO(c.p & JS_P_C)
        case 0xD0: DESVIO(!(c.p & JS_P_Z))
        case 0xF0: DESVIO(c.p & JS_P_Z)
#undef DESVIO
        case 0x82: c.pc = (uint16_t)(pc + 3u + (uint16_t)w1); goto feita;   /* BRL */
        /* --------------------------------------------------------- saltos e pilha --- */
        case 0x4C: c.pc = (uint16_t)w1; goto feita;
        case 0x5C: c.pbr = (uint8_t)(l1 >> 16); c.pc = (uint16_t)w1; tab = 0; goto feita;
        case 0x7C: {   /* JMP (abs,X): a tabela no banco do programa, pelo barramento */
            const uint8_t *t0 = qc_pl(m, ((uint32_t)c.pbr << 16) | (uint16_t)(w1 + c.x)),
                          *t1 = qc_pl(m, ((uint32_t)c.pbr << 16) | (uint16_t)(w1 + c.x + 1u));
            if (!t0 || !t1) NAO;
            c.pc = (uint16_t)(*t0 | (*t1 << 8)); ob = *t1; goto feita; }
        case 0x20: { const uint16_t r = (uint16_t)(pc + 2u); PILHA_ESC(2);
                     PUSH_A(s0_, r >> 8); PUSH_A(s1_, r); c.pc = (uint16_t)w1; goto feita; }
        case 0xFC: { const uint16_t r = (uint16_t)(pc + 2u);   /* JSR (abs,X): a tabela antes da pilha */
                     const uint8_t *t0 = qc_pl(m, ((uint32_t)c.pbr << 16) | (uint16_t)(w1 + c.x)),
                                   *t1 = qc_pl(m, ((uint32_t)c.pbr << 16) | (uint16_t)(w1 + c.x + 1u));
                     uint16_t dest;
                     PILHA_ESC(2);
                     if (!t0 || !t1) NAO;
                     dest = (uint16_t)(*t0 | (*t1 << 8));   /* antes de empilhar: a tabela pode estar na pilha */
                     PUSH_A(s0_, r >> 8); PUSH_A(s1_, r); c.pc = dest; goto feita; }
        case 0x22: { const uint16_t r = (uint16_t)(pc + 3u); PILHA_ESC(3);
                     PUSH_A(s0_, c.pbr); PUSH_A(s1_, r >> 8); PUSH_A(s2_, r);
                     c.pbr = (uint8_t)(l1 >> 16); c.pc = (uint16_t)w1; tab = 0; goto feita; }
        case 0x60: { PILHA_LE(2); c.s = (uint16_t)(c.s + 2u); ob = *s2_; c.pc = (uint16_t)((*s1_ | (*s2_ << 8)) + 1u); goto feita; }
        case 0x6B: { PILHA_LE(3); c.s = (uint16_t)(c.s + 3u); ob = *s3_;
                     c.pc = (uint16_t)((*s1_ | (*s2_ << 8)) + 1u); c.pbr = *s3_; tab = 0; goto feita; }
        case 0x40: { PILHA_LE(4); c.s = (uint16_t)(c.s + 4u); ob = *s4_;
                     c.p = *s1_; if (c.p & JS_P_X) { c.x &= 0xFFu; c.y &= 0xFFu; }
                     c.pc = (uint16_t)(*s2_ | (*s3_ << 8)); c.pbr = *s4_; tab = 0; goto feita; }
        case 0x48: if (m8) { PILHA_ESC(1); PUSH_A(s0_, c.a); } else { PILHA_ESC(2); PUSH_A(s0_, c.a >> 8); PUSH_A(s1_, c.a); }
                   c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0xDA: if (x8) { PILHA_ESC(1); PUSH_A(s0_, c.x); } else { PILHA_ESC(2); PUSH_A(s0_, c.x >> 8); PUSH_A(s1_, c.x); }
                   c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x5A: if (x8) { PILHA_ESC(1); PUSH_A(s0_, c.y); } else { PILHA_ESC(2); PUSH_A(s0_, c.y >> 8); PUSH_A(s1_, c.y); }
                   c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x08: { PILHA_ESC(1); PUSH_A(s0_, c.p); c.pc = (uint16_t)(pc + 1u); goto feita; }
        case 0x8B: { PILHA_ESC(1); PUSH_A(s0_, c.dbr); c.pc = (uint16_t)(pc + 1u); goto feita; }
        case 0x4B: { PILHA_ESC(1); PUSH_A(s0_, c.pbr); c.pc = (uint16_t)(pc + 1u); goto feita; }
        case 0x0B: { PILHA_ESC(2); PUSH_A(s0_, c.d >> 8); PUSH_A(s1_, c.d); c.pc = (uint16_t)(pc + 1u); goto feita; }
        case 0xF4: { PILHA_ESC(2); PUSH_A(s0_, w1 >> 8); PUSH_A(s1_, w1); c.pc = (uint16_t)(pc + 3u); goto feita; }
        case 0x62: { const uint16_t v = (uint16_t)(pc + 3u + w1); PILHA_ESC(2); PUSH_A(s0_, v >> 8); PUSH_A(s1_, v); c.pc = (uint16_t)(pc + 3u); goto feita; }
        case 0xD4: { const uint16_t pa = (uint16_t)(c.d + o1);   /* PEI */
                     const uint8_t *p0 = qc_pl0(m, pa), *p1 = qc_pl0(m, (uint16_t)(pa + 1u));
                     PILHA_ESC(2);
                     if (!p0 || !p1) NAO;
                     { const uint8_t lo = *p0, hi = *p1; PUSH_A(s0_, hi); PUSH_A(s1_, lo); }
                     c.pc = (uint16_t)(pc + 2u); goto feita; }
        case 0x68: if (m8) { PILHA_LE(1); c.s++; ob = *s1_; c.a = (uint16_t)((c.a & 0xFF00u) | *s1_); QNZ8(c.a); }
                   else { PILHA_LE(2); c.s = (uint16_t)(c.s + 2u); ob = *s2_; c.a = (uint16_t)(*s1_ | (*s2_ << 8)); QNZ16(c.a); }
                   c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0xFA: if (x8) { PILHA_LE(1); c.s++; ob = *s1_; c.x = *s1_; QNZ8(c.x); }
                   else { PILHA_LE(2); c.s = (uint16_t)(c.s + 2u); ob = *s2_; c.x = (uint16_t)(*s1_ | (*s2_ << 8)); QNZ16(c.x); }
                   c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x7A: if (x8) { PILHA_LE(1); c.s++; ob = *s1_; c.y = *s1_; QNZ8(c.y); }
                   else { PILHA_LE(2); c.s = (uint16_t)(c.s + 2u); ob = *s2_; c.y = (uint16_t)(*s1_ | (*s2_ << 8)); QNZ16(c.y); }
                   c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x28: { PILHA_LE(1); c.s++; ob = *s1_; c.p = *s1_; if (c.p & JS_P_X) { c.x &= 0xFFu; c.y &= 0xFFu; } c.pc = (uint16_t)(pc + 1u); goto feita; }
        case 0xAB: { PILHA_LE(1); c.s++; ob = *s1_; c.dbr = *s1_; QNZ8(c.dbr); c.pc = (uint16_t)(pc + 1u); goto feita; }
        case 0x2B: { PILHA_LE(2); c.s = (uint16_t)(c.s + 2u); ob = *s2_; c.d = (uint16_t)(*s1_ | (*s2_ << 8)); QNZ16(c.d); c.pc = (uint16_t)(pc + 1u); goto feita; }
        /* ------------------------------------------------------------- flags --- */
        case 0x18: c.p &= (uint8_t)~JS_P_C; c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x38: c.p |= JS_P_C; c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x58: c.p &= (uint8_t)~JS_P_I; c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x78: c.p |= JS_P_I; c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0xD8: c.p &= (uint8_t)~JS_P_D; c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0xF8: c.p |= JS_P_D; c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0xB8: c.p &= (uint8_t)~JS_P_V; c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0xC2: c.p &= (uint8_t)~o1; c.pc = (uint16_t)(pc + 2u); goto feita;
        case 0xE2: c.p |= (uint8_t)o1; if (c.p & JS_P_X) { c.x &= 0xFFu; c.y &= 0xFFu; } c.pc = (uint16_t)(pc + 2u); goto feita;
        case 0xEA: c.pc = (uint16_t)(pc + 1u); goto feita;
        /* ---------------------------------------------------- transferencias --- */
        case 0xAA: LDX8or16(c.x, c.a); c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0xA8: LDX8or16(c.y, c.a); c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0xBA: LDX8or16(c.x, c.s); c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x9B: LDX8or16(c.y, c.x); c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0xBB: LDX8or16(c.x, c.y); c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x8A: LDA8or16(c.x); c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x98: LDA8or16(c.y); c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x5B: c.d = c.a; QNZ16(c.d); c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x7B: c.a = c.d; QNZ16(c.a); c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x1B: c.s = c.a; c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x3B: c.a = c.s; QNZ16(c.a); c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x9A: c.s = c.x; c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0xEB: c.a = (uint16_t)((c.a << 8) | (c.a >> 8)); QNZ8(c.a); c.pc = (uint16_t)(pc + 1u); goto feita;
        /* ------------------------------------------------- inc/dec registrador --- */
        case 0xE8: LDX8or16(c.x, c.x + 1u); c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0xC8: LDX8or16(c.y, c.y + 1u); c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0xCA: LDX8or16(c.x, c.x - 1u); c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x88: LDX8or16(c.y, c.y - 1u); c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x1A: LDA8or16(c.a + 1u); c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x3A: LDA8or16(c.a - 1u); c.pc = (uint16_t)(pc + 1u); goto feita;
        /* --------------------------------------------- deslocamentos do acumulador --- */
        case 0x0A: if (m8) { const uint16_t v = c.a & 0xFFu; QF(JS_P_C, v & 0x80u); c.a = (uint16_t)((c.a & 0xFF00u) | ((v << 1) & 0xFFu)); QNZ8(c.a); }
                   else { QF(JS_P_C, c.a & 0x8000u); c.a = (uint16_t)(c.a << 1); QNZ16(c.a); }
                   c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x4A: if (m8) { const uint16_t v = c.a & 0xFFu; QF(JS_P_C, v & 1u); c.a = (uint16_t)((c.a & 0xFF00u) | (v >> 1)); QNZ8(c.a); }
                   else { QF(JS_P_C, c.a & 1u); c.a = (uint16_t)(c.a >> 1); QNZ16(c.a); }
                   c.pc = (uint16_t)(pc + 1u); goto feita;
        case 0x2A: { const unsigned cin = c.p & JS_P_C;
                   if (m8) { const uint16_t v = c.a & 0xFFu; QF(JS_P_C, v & 0x80u); c.a = (uint16_t)((c.a & 0xFF00u) | (((v << 1) | cin) & 0xFFu)); QNZ8(c.a); }
                   else { QF(JS_P_C, c.a & 0x8000u); c.a = (uint16_t)((c.a << 1) | cin); QNZ16(c.a); }
                   c.pc = (uint16_t)(pc + 1u); goto feita; }
        case 0x6A: { const unsigned cin = c.p & JS_P_C;
                   if (m8) { const uint16_t v = c.a & 0xFFu; QF(JS_P_C, v & 1u); c.a = (uint16_t)((c.a & 0xFF00u) | (v >> 1) | (cin ? 0x80u : 0u)); QNZ8(c.a); }
                   else { QF(JS_P_C, c.a & 1u); c.a = (uint16_t)((c.a >> 1) | (cin ? 0x8000u : 0u)); QNZ16(c.a); }
                   c.pc = (uint16_t)(pc + 1u); goto feita; }
        default: NAO;
        }
nao_e_daqui:
        ob = ob0;
        break;
feita:
        vc += e->ciclos[ms];
#if defined(RNRR_PERFIL_MODELO) && !defined(RNRR_CONFERE_CPU)   /* na conferencia quem conta e a base */
        g_perfil_modelo[e->mc >> 4]++;   /* como no caminho da base */
#endif
#ifdef RNRR_PERFIL_PC
        { extern uint32_t *g_perfil_pc; if (g_perfil_pc) g_perfil_pc[((uint32_t)pbr0 << 16) | pc]++; }
#endif
        n++;
    }
    m->open_bus = ob;
    Q.vclock = vc;
    Q.info.instrucoes += n;
    cpu->a = c.a; cpu->x = c.x; cpu->y = c.y; cpu->d = c.d; cpu->s = c.s; cpu->pc = c.pc;
    cpu->dbr = c.dbr; cpu->pbr = c.pbr; cpu->p = c.p;
    return n;
}
#undef NAO

#ifdef RNRR_CONFERE_CPU
/* PC: cada instrucao que o laco faria roda nele, e desfeita, e roda pelo corpo da base; depois do
 * corpo compara a CPU inteira, o barramento aberto, os ciclos e as escritas (endereco, valor e ordem). */
#include <stdio.h>
static struct { int pend; JSCPU cpu; uint8_t ob, op; uint32_t pc24, vc; unsigned nesc; uint32_t a[16]; uint8_t v[16];
                unsigned long iguais, diferentes; } g_qcc;
__attribute__((destructor)) static void q_confere_cpu_fim(void) {
    fprintf(stderr, "laco do 65816 conferido: %lu instrucoes iguais, %lu diferentes\n", g_qcc.iguais, g_qcc.diferentes);
}
static void q_confere_cpu_antes(JSV10_2Machine *m, uint32_t evento) {
    const JSCPU antes = m->cpu;
    const uint8_t ob = m->open_bus;
    const uint32_t vc = Q.vclock, ni = Q.info.instrucoes;
    unsigned i;
    g_qcc.pend = 0;
    if (Q.nmi_pendente | Q.irq_linha) return;
    g_qc_nesc = 0;
    if (!q_cpu_laco(m, evento, 1u)) return;
    g_qcc.cpu = m->cpu; g_qcc.ob = m->open_bus; g_qcc.nesc = g_qc_nesc; g_qcc.vc = Q.vclock;
    g_qcc.pc24 = ((uint32_t)antes.pbr << 16) | antes.pc;
    g_qcc.op = m->rom[((uint32_t)(antes.pbr & 0x1Fu) << 15) | (antes.pc & 0x7FFFu)];
    for (i = 0; i < g_qc_nesc && i < 16u; i++) { g_qcc.a[i] = g_qc_esc[i].a; g_qcc.v[i] = g_qc_esc[i].v; }
    for (i = g_qc_nesc < 16u ? g_qc_nesc : 16u; i-- > 0;) {   /* desfaz, do fim para o comeco (so a WRAM) */
        const uint32_t a = g_qc_esc[i].a, b = (a >> 16) & 0xFFu, o = a & 0xFFFFu;
        if ((b & 0xFEu) == 0x7Eu) m->wram[((b & 1u) << 16) | o] = g_qc_esc[i].antes;
        else if (!(b & 0x40u) && o < 0x2000u) m->wram[o] = g_qc_esc[i].antes;
    }
    m->cpu = antes; m->open_bus = ob; Q.vclock = vc; Q.info.instrucoes = ni;
    js_conf_nesc = 0;
    g_qcc.pend = 1;
}
static void q_confere_cpu_depois(JSV10_2Machine *m) {
    const JSCPU *b = &m->cpu, *l = &g_qcc.cpu;
    int igual;
    unsigned i;
    if (!g_qcc.pend) return;
    g_qcc.pend = 0;
    igual = b->a == l->a && b->x == l->x && b->y == l->y && b->d == l->d && b->s == l->s && b->pc == l->pc &&
            b->dbr == l->dbr && b->pbr == l->pbr && b->p == l->p && b->e == l->e && m->open_bus == g_qcc.ob &&
            js_conf_nesc == g_qcc.nesc && Q.vclock == g_qcc.vc;
    for (i = 0; igual && i < g_qcc.nesc && i < 16u; i++) igual = js_conf_esc[i].a == g_qcc.a[i] && js_conf_esc[i].v == g_qcc.v[i];
    if (igual) { g_qcc.iguais++; return; }
    if (g_qcc.diferentes++ < 40u) {
        fprintf(stderr, "65816 diferente em %06X op %02X: base A%04X X%04X Y%04X D%04X S%04X PC%02X:%04X DB%02X P%02X ob%02X esc%u"
                " / laco A%04X X%04X Y%04X D%04X S%04X PC%02X:%04X DB%02X P%02X ob%02X esc%u\n",
                (unsigned)g_qcc.pc24, g_qcc.op, b->a, b->x, b->y, b->d, b->s, b->pbr, b->pc, b->dbr, b->p, m->open_bus, js_conf_nesc,
                l->a, l->x, l->y, l->d, l->s, l->pbr, l->pc, l->dbr, l->p, g_qcc.ob, g_qcc.nesc);
        for (i = 0; i < 16u && (i < js_conf_nesc || i < g_qcc.nesc); i++)
            fprintf(stderr, "   escrita %u: base %06X=%02X laco %06X=%02X\n", i,
                    i < js_conf_nesc ? (unsigned)js_conf_esc[i].a : 0u, i < js_conf_nesc ? js_conf_esc[i].v : 0u,
                    i < g_qcc.nesc ? (unsigned)g_qcc.a[i] : 0u, i < g_qcc.nesc ? g_qcc.v[i] : 0u);
    }
}
#endif
#undef QC_MAIS1
#undef QC_ESC
#undef QF
#undef QNZ8
#undef QNZ16
#undef QC_CMP8
#undef QC_CMP16
#undef QC_ADC8
#undef QC_ADC16
#undef QC_SBC8
#undef QC_SBC16
#undef LDX8or16
#undef LDA8or16
#undef PILHA_ESC
#undef PUSH_A
#undef PILHA_LE
#endif
