/* quadro_descomp.inc - PS2 v4f: lacos do 65816 das telas de transicao em C (incluido pelo
 * quadro_rotinas.inc, dentro do Q_ROTINAS_C).
 *
 * Medida (PC, RNRR_PERFIL_PC): no titulo e nas trocas de tela o 65816 roda 13-14 mil instrucoes
 * por quadro (5,9 mil na corrida); no console a logica desses passos custa ~16 ms (corrida ~11).
 * Quase tudo esta em tres lugares:
 *   - 80:8429-84F6: descompressor (LZ com janela de 4 KB na WRAM 7E) que escreve direto na VRAM
 *     ($2118/$2119 a cada 2 bytes, pela sub-rotina 80:84E0);
 *   - 81:F614: CMP $127E / BEQ F614 (espera a interrupcao mudar $127E);
 *   - 80:A3B9: DEX / BNE A3B9 (atraso dos efeitos de brilho, X de 8 bits, 256 voltas).
 * Os tres rodam aqui com a mesma conta de tempo do modo quadro (o custo fixo de cada instrucao
 * no plano, c->ciclos[memsel]) e os mesmos acessos ao barramento pelo q_le/q_escreve, na mesma
 * ordem dos corpos da base (16 bits: baixo e depois alto; leitura-modificacao-escrita de 16 bits:
 * alto e depois baixo; pilha: alto e depois baixo). Uma instrucao so roda aqui se terminar antes
 * do proximo evento do quadro (vclock + custo < evento); a que cruzaria vai pelo caminho normal.
 * As escritas na VRAM saem no vclock do comeco da instrucao, como nos corpos.
 * Conferencia: -DRNRR_CONFERE_ROTINAS (PC) compara CPU, WRAM, vclock, barramento aberto e as
 * escritas de hardware ($2118/$2119, com o vclock) contra as instrucoes originais. */

/* custo de uma instrucao (plano), em cache: 0 = sem plano (o laco nao roda) */
static uint8_t q_cic_ctx(uint8_t banco, uint16_t pc, unsigned ctx, unsigned ms) {
    const QPlano *c = q_plano(((((uint32_t)banco << 16) | pc) << 3) | ctx);
    if (!c || c->ciclos[ms] == 0u || c->ciclos[ms] > 255u) return 0;
    return (uint8_t)c->ciclos[ms];
}

/* escrita de hardware dos lacos (na conferencia vai para um registro em vez do PPU) */
#ifdef RNRR_CONFERE_ROTINAS
typedef struct { uint32_t a, vclock; uint8_t v; } QEscHw;
static struct { int logando, original; QEscHw c[512], o[512]; unsigned nc, no; uint32_t hc, ho; } g_hw;
/* revisao: resumo (FNV-1a) de todas as escritas, alem das 512 primeiras guardadas */
static inline uint32_t q_hw_hash(uint32_t h, uint32_t a, uint8_t v, uint32_t vc) {
    const uint32_t k[3] = {a, v, vc};
    unsigned i, b;
    for (i = 0; i < 3u; i++) for (b = 0; b < 4u; b++) { h ^= (k[i] >> (8u * b)) & 0xffu; h *= 16777619u; }
    return h;
}
#endif
static inline void q_hw_escreve(JSV10_2Machine *m, uint32_t a, uint8_t v) {
#ifdef RNRR_CONFERE_ROTINAS
    if (g_hw.logando) {
        if (g_hw.nc < 512u) { g_hw.c[g_hw.nc].a = a; g_hw.c[g_hw.nc].v = v; g_hw.c[g_hw.nc].vclock = Q.vclock; }
        g_hw.nc++;
        g_hw.hc = q_hw_hash(g_hw.hc, a, v, Q.vclock);
        m->open_bus = v;
        return;
    }
#endif
    q_escreve(m, a, v);
}

/* ---- 81:F614: CMP $127E / BEQ F614 ---- */
static struct { uint8_t pronto, ok; uint32_t volta; } g_espmem_cic[4][2];

static int q_laco_espera_mem(JSV10_2Machine *m, JSCPU *cpu, uint32_t evento) {
    const unsigned ctx = ((unsigned)cpu->p >> 4) & 3u, ms = m->memsel ? 1u : 0u, m8 = (cpu->p & JS_P_M) != 0;
    uint32_t volta, n;
    uint16_t v;
    if (!g_espmem_cic[ctx][ms].pronto) {
        const unsigned a = q_cic_ctx(0x81u, 0xF614u, ctx, ms), b = q_cic_ctx(0x81u, 0xF617u, ctx, ms);
        g_espmem_cic[ctx][ms].volta = a + b; g_espmem_cic[ctx][ms].ok = (uint8_t)(a && b); g_espmem_cic[ctx][ms].pronto = 1;
    }
    volta = g_espmem_cic[ctx][ms].volta;
    if (!g_espmem_cic[ctx][ms].ok || !q_dbr_wram(cpu->dbr) || Q.vclock + volta >= evento) return 0;
    v = m8 ? m->wram[0x127Eu] : q_w16(m->wram, 0x127Eu);
    if (v != (m8 ? (uint16_t)(cpu->a & 0xFFu) : cpu->a)) return 0;   /* nao e espera: BEQ nao tomado */
    /* nada muda $127E ate o proximo evento (so o tratador da interrupcao): voltas inteiras */
    n = (evento - 1u - Q.vclock) / volta;
    Q.vclock += n * volta;
    m->open_bus = m8 ? m->wram[0x127Eu] : m->wram[0x127Fu];   /* ultimo acesso: a leitura do CMP */
    cpu->p = (uint8_t)((cpu->p & (uint8_t)~JS_P_N) | JS_P_Z | JS_P_C);
    Q.info.instrucoes += 2u * n;
    return 1;
}

/* ---- 80:A3B9: DEX / BNE A3B9 (X de 8 bits) ---- */
static struct { uint8_t pronto, ok; uint32_t volta; } g_atraso_cic[4][2];

static int q_laco_atraso(JSV10_2Machine *m, JSCPU *cpu, uint32_t evento) {
    const unsigned ctx = ((unsigned)cpu->p >> 4) & 3u, ms = m->memsel ? 1u : 0u;
    uint32_t volta, n = 0, vc = Q.vclock;
    uint8_t x = (uint8_t)cpu->x;
    if (!(cpu->p & JS_P_X) || (cpu->x & 0xFF00u)) return 0;
    if (!g_atraso_cic[ctx][ms].pronto) {
        const unsigned a = q_cic_ctx(0x80u, 0xA3B9u, ctx, ms), b = q_cic_ctx(0x80u, 0xA3BAu, ctx, ms);
        g_atraso_cic[ctx][ms].volta = a + b; g_atraso_cic[ctx][ms].ok = (uint8_t)(a && b); g_atraso_cic[ctx][ms].pronto = 1;
    }
    volta = g_atraso_cic[ctx][ms].volta;
    if (!g_atraso_cic[ctx][ms].ok) return 0;
    while (vc + volta < evento) {
        x = (uint8_t)(x - 1u);
        vc += volta; n++;
        if (!x) break;
    }
    if (!n) return 0;
    cpu->x = x;
    cpu->p = (uint8_t)((cpu->p & (uint8_t)~(JS_P_N | JS_P_Z)) | (x ? 0u : JS_P_Z) | ((x & 0x80u) ? JS_P_N : 0u));
    cpu->pc = x ? 0xA3B9u : 0xA3BCu;
    Q.vclock = vc;
    Q.info.instrucoes += 2u * n;
    return 1;
}

/* ---- 92:EEF1: LDA $4212 / BIT #$80 / BEQ EEF1 (A de 8 bits) ----
 * PS2 (03/12/2026, medida no console com o monitor do kit): na tela de descanso (a bola que anda
 * pela tela depois de ~5 min parado) o 65816 levava 15,3 ms por passo, e 84% das instrucoes eram
 * este laco esperando o VBlank (~4.100 voltas por quadro; o jogo ficava a ~48 passos/s). O VBlank
 * e um evento do quadro (q_proximo_evento), entao o bit 7 do $4212 nao muda antes do evento: as
 * voltas inteiras que terminam antes dele vao de uma vez. A ultima leitura e feita de verdade (o
 * bit 6, HBlank, depende do ponto da linha), no vclock do comeco da sua volta, como nos corpos. */
static struct { uint8_t pronto, ok; uint32_t volta; } g_espvb_cic[4][2];

static int q_laco_espera_vblank(JSV10_2Machine *m, JSCPU *cpu, uint32_t evento) {
    const unsigned ctx = ((unsigned)cpu->p >> 4) & 3u, ms = m->memsel ? 1u : 0u;
    const uint32_t reg = ((uint32_t)cpu->dbr << 16) | 0x4212u;
    uint32_t volta, n;
    uint8_t v;
    if (!(cpu->p & JS_P_M) || !q_sistema(cpu->dbr)) return 0;   /* A de 8 bits e $4212 no I/O */
    if (!g_espvb_cic[ctx][ms].pronto) {
        const unsigned a = q_cic_ctx(0x92u, 0xEEF1u, ctx, ms), b = q_cic_ctx(0x92u, 0xEEF4u, ctx, ms),
                       c = q_cic_ctx(0x92u, 0xEEF6u, ctx, ms);
        g_espvb_cic[ctx][ms].volta = a + b + c; g_espvb_cic[ctx][ms].ok = (uint8_t)(a && b && c);
        g_espvb_cic[ctx][ms].pronto = 1;
    }
    volta = g_espvb_cic[ctx][ms].volta;
    if (!g_espvb_cic[ctx][ms].ok || Q.vclock + volta >= evento) return 0;
    if (q_le_io(0x4212u) & 0x80u) return 0;   /* ja no VBlank: a volta sai pelo caminho normal */
    n = (evento - 1u - Q.vclock) / volta;      /* voltas inteiras antes do evento (n >= 1) */
    Q.vclock += (n - 1u) * volta;
    v = q_le(m, reg);                          /* a leitura da ultima volta (bit 7 ainda 0) */
    Q.vclock += volta;
    cpu->a = (uint16_t)((cpu->a & 0xFF00u) | v);
    cpu->p = (uint8_t)((cpu->p & (uint8_t)~JS_P_N) | JS_P_Z);   /* LDA: N = 0; BIT #$80: Z = 1 */
    cpu->pc = 0xEEF1u;
    Q.info.instrucoes += 3u * n;
    return 1;
}

/* ---- 80:8429-84F6: descompressor ----
 * Interpretador so dessas instrucoes (listagem em build/mapa/funcoes/F_8083D9.txt e F_8084E0.txt).
 * Fica nele enquanto o PC estiver na regiao e a instrucao couber antes do evento; para antes do
 * RTS de saida (80:8458) e de qualquer coisa fora da lista. */
enum { QD_INI = 0x8429u, QD_FIM = 0x84F6u, QD_N = QD_FIM - QD_INI + 1u };
static uint8_t g_dcic[QD_N][4][2], g_dcic_pronto[QD_N][4][2];

static inline unsigned qd_custo(uint16_t pc, unsigned ctx, unsigned ms) {
    const unsigned i = pc - QD_INI;
    if (!g_dcic_pronto[i][ctx][ms]) { g_dcic[i][ctx][ms] = q_cic_ctx(0x80u, pc, ctx, ms); g_dcic_pronto[i][ctx][ms] = 1; }
    return g_dcic[i][ctx][ms];
}
static inline uint16_t qd_dp(const JSCPU *c, uint8_t o) { return (uint16_t)(c->d + o); }
static inline uint16_t qd_le16(JSV10_2Machine *m, uint32_t a0, uint32_t a1) {
    const uint8_t lo = q_le(m, a0);
    return (uint16_t)(lo | ((uint16_t)q_le(m, a1) << 8));
}
static inline uint16_t qd_le_dp16(JSV10_2Machine *m, const JSCPU *c, uint8_t o) { return qd_le16(m, qd_dp(c, o), (uint16_t)(qd_dp(c, o) + 1u)); }
static inline void qd_esc_dp16(JSV10_2Machine *m, const JSCPU *c, uint8_t o, uint16_t v) {   /* STA dp: baixo, alto */
    q_escreve(m, qd_dp(c, o), (uint8_t)v); q_escreve(m, (uint16_t)(qd_dp(c, o) + 1u), (uint8_t)(v >> 8));
}
static inline void qd_rmw_dp16(JSV10_2Machine *m, const JSCPU *c, uint8_t o, uint16_t v) {   /* RMW: alto, baixo */
    q_escreve(m, (uint16_t)(qd_dp(c, o) + 1u), (uint8_t)(v >> 8)); q_escreve(m, qd_dp(c, o), (uint8_t)v);
}
static inline uint32_t qd_long(JSV10_2Machine *m, const JSCPU *c, uint8_t o) {   /* [dp]: 3 bytes, sem volta na pagina */
    const uint16_t a = qd_dp(c, o);
    const uint32_t b0 = q_le(m, a), b1 = q_le(m, (uint16_t)(a + 1u)), b2 = q_le(m, (uint16_t)(a + 2u));
    return b0 | (b1 << 8) | (b2 << 16);
}
static inline void qd_nz16(JSCPU *c, uint16_t v) { c->p = (uint8_t)((c->p & (uint8_t)~(JS_P_N | JS_P_Z)) | (v ? 0u : JS_P_Z) | ((v & 0x8000u) ? JS_P_N : 0u)); }
static inline void qd_nz8(JSCPU *c, uint8_t v) { c->p = (uint8_t)((c->p & (uint8_t)~(JS_P_N | JS_P_Z)) | (v ? 0u : JS_P_Z) | ((v & 0x80u) ? JS_P_N : 0u)); }
static inline void qd_empilha(JSV10_2Machine *m, JSCPU *c, uint8_t v) { q_escreve(m, c->s, v); c->s = (uint16_t)(c->s - 1u); }
static inline uint8_t qd_desempilha(JSV10_2Machine *m, JSCPU *c) { c->s = (uint16_t)(c->s + 1u); return q_le(m, c->s); }
static inline void qd_inc_dp16(JSV10_2Machine *m, JSCPU *c, uint8_t o, int d) {
    const uint16_t v = (uint16_t)(qd_le_dp16(m, c, o) + (uint16_t)d);
    qd_rmw_dp16(m, c, o, v); qd_nz16(c, v);
}
static inline int qd_z(const JSCPU *c) { return (c->p & JS_P_Z) != 0; }

static int q_descomp(JSV10_2Machine *m, JSCPU *cpu, uint32_t evento) {
    const unsigned ms0 = m->memsel ? 1u : 0u;
    uint32_t n = 0;
    if (cpu->p & JS_P_D) return 0;                         /* ADC sem decimal */
    if (cpu->p & JS_P_X) return 0;                         /* X e Y de 16 bits na regiao toda */
    for (;;) {
        const uint16_t pc = cpu->pc;
        const unsigned ctx = ((unsigned)cpu->p >> 4) & 3u, m8 = (cpu->p & JS_P_M) != 0;
        unsigned custo;
        uint16_t a, t;
        uint32_t ad;
        if (pc < QD_INI || pc > QD_FIM || pc == 0x8458u || cpu->pbr != 0x80u || m->memsel != ms0) break;
        custo = qd_custo(pc, ctx, ms0);
        if (!custo || Q.vclock + custo >= evento) break;
        switch (pc) {
        /* laco de controle e literal (M16, exceto 8449-8452) */
        case 0x8429: if (m8) goto sai; t = qd_le_dp16(m, cpu, 0x44);                                    /* LSR $44 */
            cpu->p = (uint8_t)((cpu->p & (uint8_t)~JS_P_C) | (t & 1u ? JS_P_C : 0u)); t = (uint16_t)(t >> 1);
            qd_rmw_dp16(m, cpu, 0x44, t); qd_nz16(cpu, t); cpu->pc = 0x842B; break;
        case 0x842B: if (m8) goto sai; cpu->a = qd_le_dp16(m, cpu, 0x44); qd_nz16(cpu, cpu->a); cpu->pc = 0x842D; break;   /* LDA $44 */
        case 0x842D: if (m8) goto sai; cpu->p = (uint8_t)((cpu->p & (uint8_t)~JS_P_Z) | ((cpu->a & 0x0100u) ? 0u : JS_P_Z)); cpu->pc = 0x8430; break;   /* BIT #$0100 */
        case 0x8430: cpu->pc = qd_z(cpu) ? 0x8432 : 0x8446; break;                                       /* BNE 8446 */
        case 0x8432: case 0x847A:                                                                         /* LDA [$30] (16) */
            if (m8) goto sai; ad = qd_long(m, cpu, 0x30); cpu->a = qd_le16(m, ad, (ad + 1u) & 0xFFFFFFu); qd_nz16(cpu, cpu->a);
            cpu->pc = (uint16_t)(pc + 2u); break;
        case 0x8434: case 0x8459: case 0x847E: case 0x8491:                                              /* INC $30 */
            if (m8) goto sai; qd_inc_dp16(m, cpu, 0x30, 1); cpu->pc = (uint16_t)(pc + 2u); break;
        case 0x8436: cpu->pc = qd_z(cpu) ? 0x8438 : 0x8441; break;                                       /* BNE 8441 */
        case 0x8438: case 0x845D:                                                                         /* PHA (16) */
            if (m8) goto sai; qd_empilha(m, cpu, (uint8_t)(cpu->a >> 8)); qd_empilha(m, cpu, (uint8_t)cpu->a); cpu->pc = (uint16_t)(pc + 1u); break;
        case 0x8439: case 0x8482: case 0x8495:                                                            /* LDA #$8000 */
            if (m8) goto sai; cpu->a = 0x8000u; qd_nz16(cpu, cpu->a); cpu->pc = (uint16_t)(pc + 3u); break;
        case 0x843C: case 0x8463: case 0x8485: case 0x8498:                                              /* STA $30 */
            if (m8) goto sai; qd_esc_dp16(m, cpu, 0x30, cpu->a); cpu->pc = (uint16_t)(pc + 2u); break;
        case 0x843E: case 0x8465:                                                                         /* PLA (16) */
            if (m8) goto sai; { const uint8_t lo = qd_desempilha(m, cpu); cpu->a = (uint16_t)(lo | ((uint16_t)qd_desempilha(m, cpu) << 8)); }
            qd_nz16(cpu, cpu->a); cpu->pc = (uint16_t)(pc + 1u); break;
        case 0x843F: case 0x8466: case 0x8487: case 0x849A:                                              /* INC $32 */
            if (m8) goto sai; qd_inc_dp16(m, cpu, 0x32, 1); cpu->pc = (uint16_t)(pc + 2u); break;
        case 0x8441: if (m8) goto sai; cpu->a |= 0xFF00u; qd_nz16(cpu, cpu->a); cpu->pc = 0x8444; break;  /* ORA #$FF00 */
        case 0x8444: if (m8) goto sai; qd_esc_dp16(m, cpu, 0x44, cpu->a); cpu->pc = 0x8446; break;      /* STA $44 */
        case 0x8446: if (m8) goto sai;                                                                    /* LSR A */
            cpu->p = (uint8_t)((cpu->p & (uint8_t)~JS_P_C) | (cpu->a & 1u ? JS_P_C : 0u)); cpu->a = (uint16_t)(cpu->a >> 1); qd_nz16(cpu, cpu->a);
            cpu->pc = 0x8447; break;
        case 0x8447: cpu->pc = (cpu->p & JS_P_C) ? 0x8449 : 0x847A; break;                              /* BCC 847A */
        case 0x8449: case 0x84B1: case 0x8489: cpu->p |= JS_P_M; cpu->pc = (uint16_t)(pc + 2u); break;   /* SEP #$20 */
        case 0x8452: case 0x84BA: case 0x848F: cpu->p &= (uint8_t)~JS_P_M; cpu->pc = (uint16_t)(pc + 2u); break;   /* REP #$20 */
        case 0x844B: case 0x848B:                                                                         /* LDA [$30] (8) */
            if (!m8) goto sai; ad = qd_long(m, cpu, 0x30); a = q_le(m, ad);
            cpu->a = (uint16_t)((cpu->a & 0xFF00u) | a); qd_nz8(cpu, (uint8_t)a); cpu->pc = (uint16_t)(pc + 2u); break;
        case 0x844D: case 0x84B5:                                                                         /* STA [$3C] (8) */
            if (!m8) goto sai; ad = qd_long(m, cpu, 0x3C); q_escreve(m, ad, (uint8_t)cpu->a); cpu->pc = (uint16_t)(pc + 2u); break;
        case 0x844F: case 0x84B7:                                                                         /* JSR $84E0 */
            t = (uint16_t)(pc + 2u); qd_empilha(m, cpu, (uint8_t)(t >> 8)); qd_empilha(m, cpu, (uint8_t)t); cpu->pc = 0x84E0; break;
        case 0x8454: case 0x84BC: if (m8) goto sai; qd_inc_dp16(m, cpu, 0x34, 1); cpu->pc = (uint16_t)(pc + 2u); break;   /* INC $34 */
        case 0x8456: cpu->pc = qd_z(cpu) ? 0x8458 : 0x8459; break;                                       /* BNE 8459 */
        case 0x845B: cpu->pc = qd_z(cpu) ? 0x845D : 0x8468; break;                                       /* BNE 8468 */
        case 0x845E: if (m8) goto sai; cpu->a = qd_le_dp16(m, cpu, 0x30); qd_nz16(cpu, cpu->a); cpu->pc = 0x8460; break;  /* LDA $30 */
        case 0x8460: if (m8) goto sai; cpu->a |= 0x8000u; qd_nz16(cpu, cpu->a); cpu->pc = 0x8463; break;  /* ORA #$8000 */
        case 0x8468: case 0x84C0: if (m8) goto sai; qd_inc_dp16(m, cpu, 0x3C, 1); cpu->pc = (uint16_t)(pc + 2u); break;   /* INC $3C */
        case 0x846A: cpu->pc = qd_z(cpu) ? 0x846C : 0x846E; break;                                       /* BNE 846E */
        case 0x846C: case 0x84C4: if (m8) goto sai; qd_inc_dp16(m, cpu, 0x3E, 1); cpu->pc = (uint16_t)(pc + 2u); break;   /* INC $3E */
        case 0x846E: case 0x84CF: cpu->x = (uint16_t)(cpu->x - 1u); qd_nz16(cpu, cpu->x); cpu->pc = (uint16_t)(pc + 1u); break;   /* DEX */
        case 0x846F: cpu->pc = qd_z(cpu) ? 0x8471 : 0x8429; break;                                       /* BNE 8429 */
        case 0x8471: case 0x84D2: cpu->x = 0x1000u; qd_nz16(cpu, cpu->x); cpu->pc = (uint16_t)(pc + 3u); break;   /* LDX #$1000 */
        case 0x8474: case 0x84D5:                                                                         /* LDA $05,S */
            if (m8) goto sai; cpu->a = qd_le16(m, (uint16_t)(cpu->s + 5u), (uint16_t)(cpu->s + 6u)); qd_nz16(cpu, cpu->a);
            cpu->pc = (uint16_t)(pc + 2u); break;
        case 0x8476: case 0x84D7: if (m8) goto sai; qd_esc_dp16(m, cpu, 0x3C, cpu->a); cpu->pc = (uint16_t)(pc + 2u); break;   /* STA $3C */
        case 0x8478: case 0x84DD: cpu->pc = 0x8429; break;                                               /* BRA / JMP 8429 */
        /* cabecalho da copia */
        case 0x847C: if (m8) goto sai; qd_esc_dp16(m, cpu, 0xA2, cpu->a); cpu->pc = 0x847E; break;      /* STA $A2 */
        case 0x8480: cpu->pc = qd_z(cpu) ? 0x8482 : 0x8489; break;                                       /* BNE 8489 */
        case 0x848D: if (!m8) goto sai; q_escreve(m, qd_dp(cpu, 0xA3), (uint8_t)cpu->a); cpu->pc = 0x848F; break;   /* STA $A3 (8) */
        case 0x8493: cpu->pc = qd_z(cpu) ? 0x8495 : 0x849C; break;                                       /* BNE 849C */
        case 0x849C: case 0x84A2: if (m8) goto sai; cpu->a = qd_le_dp16(m, cpu, 0xA2); qd_nz16(cpu, cpu->a); cpu->pc = (uint16_t)(pc + 2u); break;   /* LDA $A2 */
        case 0x849E: if (m8) goto sai; cpu->a &= 0x0FFFu; qd_nz16(cpu, cpu->a); cpu->pc = 0x84A1; break; /* AND #$0FFF */
        case 0x84A1: cpu->y = cpu->a; qd_nz16(cpu, cpu->y); cpu->pc = 0x84A2; break;                    /* TAY (X16, M16) */
        case 0x84A4: if (m8) goto sai; cpu->a &= 0xF000u; qd_nz16(cpu, cpu->a); cpu->pc = 0x84A7; break; /* AND #$F000 */
        case 0x84A7: if (m8) goto sai;                                                                    /* ASL A */
            cpu->p = (uint8_t)((cpu->p & (uint8_t)~JS_P_C) | ((cpu->a & 0x8000u) ? JS_P_C : 0u)); cpu->a = (uint16_t)(cpu->a << 1); qd_nz16(cpu, cpu->a);
            cpu->pc = 0x84A8; break;
        case 0x84A8: case 0x84A9: case 0x84AA: case 0x84AB: if (m8) goto sai;                            /* ROL A */
            { const unsigned c = cpu->p & JS_P_C;
              cpu->p = (uint8_t)((cpu->p & (uint8_t)~JS_P_C) | ((cpu->a & 0x8000u) ? JS_P_C : 0u)); cpu->a = (uint16_t)((cpu->a << 1) | c); }
            qd_nz16(cpu, cpu->a); cpu->pc = (uint16_t)(pc + 1u); break;
        case 0x84AC: if (m8) goto sai;                                                                    /* ADC #$0003 */
            { const uint32_t r = (uint32_t)cpu->a + 3u + (cpu->p & JS_P_C);
              cpu->p = (uint8_t)(cpu->p & (uint8_t)~(JS_P_C | JS_P_V));
              if (r > 0xFFFFu) cpu->p |= JS_P_C;
              if (~(cpu->a ^ 3u) & (cpu->a ^ r) & 0x8000u) cpu->p |= JS_P_V;
              cpu->a = (uint16_t)r; }
            qd_nz16(cpu, cpu->a); cpu->pc = 0x84AF; break;
        case 0x84AF: if (m8) goto sai; qd_esc_dp16(m, cpu, 0x8E, cpu->a); cpu->pc = 0x84B1; break;      /* STA $8E */
        /* laco da copia (84B1-84DB) */
        case 0x84B3:                                                                                      /* LDA [$40],Y (8) */
            if (!m8) goto sai; ad = (qd_long(m, cpu, 0x40) + cpu->y) & 0xFFFFFFu; a = q_le(m, ad);
            cpu->a = (uint16_t)((cpu->a & 0xFF00u) | a); qd_nz8(cpu, (uint8_t)a); cpu->pc = 0x84B5; break;
        case 0x84BE: cpu->pc = qd_z(cpu) ? 0x8458 : 0x84C0; break;                                       /* BEQ 8458 */
        case 0x84C2: cpu->pc = qd_z(cpu) ? 0x84C4 : 0x84C6; break;                                       /* BNE 84C6 */
        case 0x84C6: cpu->y = (uint16_t)(cpu->y + 1u); qd_nz16(cpu, cpu->y); cpu->pc = 0x84C7; break;   /* INY */
        case 0x84C7:                                                                                      /* CPY #$1000 */
            t = (uint16_t)(cpu->y - 0x1000u);
            cpu->p = (uint8_t)((cpu->p & (uint8_t)~(JS_P_N | JS_P_Z | JS_P_C)) | (cpu->y >= 0x1000u ? JS_P_C : 0u) |
                               (t ? 0u : JS_P_Z) | ((t & 0x8000u) ? JS_P_N : 0u));
            cpu->pc = 0x84CA; break;
        case 0x84CA: cpu->pc = (cpu->p & JS_P_C) ? 0x84CC : 0x84CF; break;                              /* BCC 84CF */
        case 0x84CC: cpu->y = 0; qd_nz16(cpu, 0); cpu->pc = 0x84CF; break;                              /* LDY #$0000 */
        case 0x84D0: cpu->pc = qd_z(cpu) ? 0x84D2 : 0x84D9; break;                                       /* BNE 84D9 */
        case 0x84D9: if (m8) goto sai; qd_inc_dp16(m, cpu, 0x8E, -1); cpu->pc = 0x84DB; break;          /* DEC $8E */
        case 0x84DB: cpu->pc = qd_z(cpu) ? 0x84DD : 0x84B1; break;                                       /* BNE 84B1 */
        /* sub-rotina 84E0 (M8): metade do par para a VRAM */
        case 0x84E0: if (!m8) goto sai; qd_empilha(m, cpu, (uint8_t)cpu->a); cpu->pc = 0x84E1; break;   /* PHA (8) */
        case 0x84E1: case 0x84ED: if (!m8) goto sai;                                                      /* LDA $02 / LDA $03 */
            a = q_le(m, qd_dp(cpu, pc == 0x84E1u ? 0x02 : 0x03)); cpu->a = (uint16_t)((cpu->a & 0xFF00u) | a); qd_nz8(cpu, (uint8_t)a);
            cpu->pc = (uint16_t)(pc + 2u); break;
        case 0x84E3: if (!m8) goto sai; a = (uint8_t)(cpu->a ^ 1u); cpu->a = (uint16_t)((cpu->a & 0xFF00u) | a); qd_nz8(cpu, (uint8_t)a); cpu->pc = 0x84E5; break;   /* EOR #1 */
        case 0x84E5: case 0x84EA: if (!m8) goto sai;                                                      /* STA $02 / STA $03 */
            q_escreve(m, qd_dp(cpu, pc == 0x84E5u ? 0x02 : 0x03), (uint8_t)cpu->a); cpu->pc = (uint16_t)(pc + 2u); break;
        case 0x84E7: cpu->pc = qd_z(cpu) ? 0x84ED : 0x84E9; break;                                       /* BEQ 84ED */
        case 0x84E9: case 0x84F2: if (!m8) goto sai;                                                      /* PLA (8) */
            a = qd_desempilha(m, cpu); cpu->a = (uint16_t)((cpu->a & 0xFF00u) | a); qd_nz8(cpu, (uint8_t)a); cpu->pc = (uint16_t)(pc + 1u); break;
        case 0x84EF: case 0x84F3: if (!m8 || (cpu->dbr & 0x40u)) goto sai;                                /* STA $2118 / $2119 */
            q_hw_escreve(m, ((uint32_t)cpu->dbr << 16) | (pc == 0x84EFu ? 0x2118u : 0x2119u), (uint8_t)cpu->a); cpu->pc = (uint16_t)(pc + 3u); break;
        case 0x84EC: case 0x84F6:                                                                         /* RTS */
            { const uint8_t lo = qd_desempilha(m, cpu); t = (uint16_t)(lo | ((uint16_t)qd_desempilha(m, cpu) << 8)); }
            cpu->pc = (uint16_t)(t + 1u); break;
        default: goto sai;   /* nao e comeco de instrucao conhecida */
        }
        Q.vclock += custo;
        n++;
    }
sai:
    Q.info.instrucoes += n;
    return n != 0;
}
