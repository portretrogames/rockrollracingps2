/* quadro_rotinas.inc - PS2 v3l: lacos quentes do 65816 escritos em C (incluido pelo quadro.c).
 *
 * O perfil por endereco da corrida (testes/mapa, 27/11) mostra que 2 rotinas sao 23% das
 * instrucoes: 80:C74F (copia de tabelas) e 80:9D94 (multiplicacao). Quase tudo esta nos lacos
 * delas, que so fazem contas na WRAM (sem hardware). A versao em C fica na cabeca de cada laco
 * e roda voltas inteiras, somando ao vclock exatamente os ciclos que o laco somaria (o modo
 * quadro usa um custo fixo por instrucao, c->ciclos[memsel] do plano), enquanto a volta
 * couber antes do proximo evento do quadro. A volta que cruzaria um evento roda pelo caminho
 * normal, e na volta seguinte o C continua. O estado no fim de cada volta (registradores,
 * flags, WRAM, barramento aberto) e o das instrucoes originais.
 * Condicoes: banco 80, E0, o contexto da analise (M e X de 16 bits), DBR com a pagina baixa
 * na WRAM, Y na faixa do laco. Fora delas o jogo roda as instrucoes de sempre.
 * -DRNRR_SEM_ROTINAS_C desliga. -DRNRR_CONFERE_ROTINAS (PC): roda o C, guarda, desfaz, deixa
 * as instrucoes originais rodarem o mesmo numero de instrucoes e compara CPU, WRAM inteira,
 * barramento aberto e vclock. */

#if !defined(RNRR_SEM_ROTINAS_C) && !defined(RNRR_CONFERIR)
#define Q_ROTINAS_C 1

static inline uint16_t q_w16(const uint8_t *w, uint32_t a) { return (uint16_t)(w[a] | ((uint16_t)w[a + 1u] << 8)); }
static inline void q_p16(uint8_t *w, uint32_t a, uint16_t v) { w[a] = (uint8_t)v; w[a + 1u] = (uint8_t)(v >> 8); }
static inline uint8_t q_nz16(uint16_t v) { return (uint8_t)((v ? 0u : JS_P_Z) | ((v & 0x8000u) ? JS_P_N : 0u)); }

/* DBR com a pagina baixa ($0000-$1FFF) na WRAM: bancos do sistema (00-3F, 80-BF) e 7E. */
static inline int q_dbr_wram(uint8_t dbr) { return (dbr & 0x40u) == 0u || dbr == 0x7Eu; }

/* Ciclos de uma instrucao do banco 80, contexto E0 M16 X16; *falta = 1 se nao houver plano. */
static unsigned q_cic(uint16_t pc, unsigned ms, unsigned *falta) {
    const QPlano *c = q_plano(((((uint32_t)0x80u << 16) | pc) << 3) | 0u);
    if (!c) { *falta = 1u; return 0u; }
    return c->ciclos[ms];
}

/* ---- 80:C74F: 4 lacos de copia de 16 bits (troca dos buffers) ----
 *   L: LDA src1,Y / STA dst1,Y / LDA src2,Y / STA dst2,Y / DEY / DEY / BPL L
 * Sai do laco (BPL nao tomado) para "saida". */
typedef struct { uint16_t pc, src1, dst1, src2, dst2, saida; } QLacoCopia;
static const QLacoCopia g_copias[4] = {
    {0xC759u, 0x13FAu, 0x161Au, 0x150Au, 0x183Au, 0xC769u},
    {0xC76Cu, 0x14FAu, 0x171Au, 0x160Au, 0x193Au, 0xC77Cu},
    {0xC781u, 0x13FAu, 0x172Au, 0x150Au, 0x194Au, 0xC791u},
    {0xC794u, 0x14FAu, 0x182Au, 0x160Au, 0x1A4Au, 0xC7A4u},
};
static struct { uint8_t pronto, ok; uint32_t volta; } g_copia_cic[4][2];

static int q_laco_copia(JSV10_2Machine *m, JSCPU *cpu, uint32_t evento, unsigned k) {
    const QLacoCopia *L = &g_copias[k];
    unsigned ms = m->memsel ? 1u : 0u;
    uint8_t *w = m->wram;
    uint32_t volta, vc = Q.vclock, n = 0;
    uint16_t y = cpu->y, v = 0;
    if (!g_copia_cic[k][ms].pronto) {
        unsigned i, falta = 0, t = 0;
        static const uint8_t rel[7] = {0, 3, 6, 9, 12, 13, 14};
        for (i = 0; i < 7u; i++) t += q_cic((uint16_t)(L->pc + rel[i]), ms, &falta);
        g_copia_cic[k][ms].volta = t; g_copia_cic[k][ms].ok = (uint8_t)!falta; g_copia_cic[k][ms].pronto = 1;
    }
    volta = g_copia_cic[k][ms].volta;
    if (!g_copia_cic[k][ms].ok || y > 0x00FFu || !q_dbr_wram(cpu->dbr) || vc + volta >= evento) return 0;
    do {
        q_p16(w, (uint32_t)L->dst1 + y, q_w16(w, (uint32_t)L->src1 + y));
        v = q_w16(w, (uint32_t)L->src2 + y);
        q_p16(w, (uint32_t)L->dst2 + y, v);
        y = (uint16_t)(y - 2u);
        vc += volta; n++;
    } while (!(y & 0x8000u) && vc + volta < evento);
    m->open_bus = (uint8_t)(v >> 8);           /* ultimo acesso: byte alto do STA dst2,Y */
    cpu->a = v;
    cpu->y = y;
    cpu->p = (uint8_t)((cpu->p & (uint8_t)~(JS_P_N | JS_P_Z)) | q_nz16(y));   /* do ultimo DEY */
    cpu->pc = (y & 0x8000u) ? L->saida : L->pc;
    Q.vclock = vc;
    Q.info.instrucoes += 7u * n;
    return 1;
}

/* ---- 80:9D94: laco da multiplicacao (16 voltas) ----
 *   9DB5: ASL A / ASL $0B9C / BCC 9DBF / CLC / ADC $0B98 / 9DBF: DEY / BNE 9DB5
 * Sai para 9DC2 quando Y chega a 0. */
static struct { uint8_t pronto, ok; uint32_t volta, soma; } g_mult_cic[2];

static int q_laco_mult(JSV10_2Machine *m, JSCPU *cpu, uint32_t evento) {
    unsigned ms = m->memsel ? 1u : 0u;
    uint8_t *w = m->wram, p = cpu->p, ob = m->open_bus;
    uint32_t vc = Q.vclock, n = 0;
    uint16_t a = cpu->a, mult, y = cpu->y;
    if (!g_mult_cic[ms].pronto) {
        unsigned falta = 0;
        g_mult_cic[ms].volta = q_cic(0x9DB5u, ms, &falta) + q_cic(0x9DB6u, ms, &falta) + q_cic(0x9DB9u, ms, &falta) +
                               q_cic(0x9DBFu, ms, &falta) + q_cic(0x9DC0u, ms, &falta);
        g_mult_cic[ms].soma = q_cic(0x9DBBu, ms, &falta) + q_cic(0x9DBCu, ms, &falta);
        g_mult_cic[ms].ok = (uint8_t)!falta; g_mult_cic[ms].pronto = 1;
    }
    if (!g_mult_cic[ms].ok || (p & JS_P_D) || y == 0u || y > 16u || !q_dbr_wram(cpu->dbr)) return 0;
    mult = q_w16(w, 0x0B9Cu);
    for (;;) {
        int c = (mult & 0x8000u) != 0;
        uint32_t custo = g_mult_cic[ms].volta + (c ? g_mult_cic[ms].soma : 0u);
        if (vc + custo >= evento) break;
        a = (uint16_t)(a << 1);                                 /* ASL A */
        mult = (uint16_t)(mult << 1);                           /* ASL $0B9C (escreve o alto e depois o baixo) */
        ob = (uint8_t)mult;
        p = (uint8_t)((p & (uint8_t)~JS_P_C) | (c ? JS_P_C : 0u));
        if (c) {                                                /* CLC / ADC $0B98 */
            uint16_t b = q_w16(w, 0x0B98u);
            uint32_t r = (uint32_t)a + b;
            p = (uint8_t)(p & (uint8_t)~(JS_P_C | JS_P_V));
            if (r > 0xFFFFu) p |= JS_P_C;
            if (~(a ^ b) & (a ^ r) & 0x8000u) p |= JS_P_V;
            a = (uint16_t)r;
            ob = w[0x0B99u];                                    /* le o baixo e depois o alto */
            n += 2u;
        }
        y = (uint16_t)(y - 1u);                                 /* DEY */
        vc += custo; n += 5u;
        if (!y) break;
    }
    if (!n) return 0;
    q_p16(w, 0x0B9Cu, mult);
    m->open_bus = ob;
    cpu->a = a;
    cpu->y = y;
    cpu->p = (uint8_t)((p & (uint8_t)~(JS_P_N | JS_P_Z)) | q_nz16(y));
    cpu->pc = y ? 0x9DB5u : 0x9DC2u;
    Q.vclock = vc;
    Q.info.instrucoes += n;
    return 1;
}

/* ---- 80:FC6F e 80:FC9E: espera do eco do som ----
 *   L: CPX $2140 / BNE L      (X de 8 bits; a leitura sincroniza o som, como sempre)
 * Cada volta le a porta no mesmo vclock da instrucao original, pelo q_le_porta_som (v3t: o mesmo
 * caminho do q_le para $2140 nos bancos do sistema, sem a decodificacao do endereco). */
static struct { uint8_t pronto, ok; uint32_t volta; } g_espera_cic[2][2];

static int q_laco_espera(JSV10_2Machine *m, JSCPU *cpu, uint32_t evento, unsigned k) {
    unsigned ms = m->memsel ? 1u : 0u;
    uint32_t n = 0, volta;
    uint8_t x = (uint8_t)cpu->x, v, p = cpu->p;
    if (!g_espera_cic[k][ms].pronto) {
        unsigned falta = 0;
        const QPlano *a = q_plano(((((uint32_t)0x80u << 16) | cpu->pc) << 3) | 3u);
        const QPlano *b = q_plano(((((uint32_t)0x80u << 16) | (uint16_t)(cpu->pc + 3u)) << 3) | 3u);
        if (!a || !b) falta = 1;
        g_espera_cic[k][ms].volta = falta ? 0u : (uint32_t)a->ciclos[ms] + b->ciclos[ms];
        g_espera_cic[k][ms].ok = (uint8_t)(!falta && g_espera_cic[k][ms].volta); g_espera_cic[k][ms].pronto = 1;
    }
    volta = g_espera_cic[k][ms].volta;
    if (!g_espera_cic[k][ms].ok || (cpu->dbr & 0x40u)) return 0;   /* $2140 so nos bancos do sistema */
#ifndef RNRR_CONFERIR
    /* v3v: as voltas inteiras de uma vez no som (js_v10_2_apu_espera): o mesmo que uma
     * q_le_porta_som por volta; o resultado do CPX sai so da ultima leitura. Se o som
     * falhar, as voltas que sobram seguem pelo laco de sempre (que le 0 a cada volta). */
    /* so quando o relogio do agendador nao esta a frente: entao cada volta le no instante
     * Q.base + Q.vclock, como o q_le_porta_som */
    if (Q.vclock + volta < evento && Q.base + Q.vclock >= m->scheduler.master_clock) {
        const unsigned max = (evento - Q.vclock - 1u) / volta;   /* voltas que cabem antes do evento */
        JSV10_2ApuResult res = JSV10_2_APU_OK;
        unsigned feitas;
        m->scheduler.master_clock = Q.base + Q.vclock;
        feitas = js_v10_2_apu_espera(&m->apu, m->scheduler.master_clock, volta, max, 0u, x, &v, &res);
        if (feitas) {
            const uint64_t ultima = m->scheduler.master_clock + (uint64_t)(feitas - 1u) * volta;
            if (res != JSV10_2_APU_OK) v = 0;
            if (ultima > m->scheduler.master_clock) m->scheduler.master_clock = ultima;
            Q.info.sincronizacoes_som += feitas;
            m->open_bus = v;
            p = (uint8_t)(p & (uint8_t)~(JS_P_N | JS_P_Z | JS_P_C));
            if (x >= v) p |= JS_P_C;
            if (x == v) p |= JS_P_Z;
            if ((uint8_t)(x - v) & 0x80u) p |= JS_P_N;
            Q.vclock += feitas * volta; n += 2u * feitas;
            if (x == v) goto achou;
        }
    }
#endif
    while (Q.vclock + volta < evento) {
        v = q_le_porta_som(0u);                 /* CPX $2140: le no comeco da instrucao */
        m->open_bus = v;                        /* como o q_le */
        p = (uint8_t)(p & (uint8_t)~(JS_P_N | JS_P_Z | JS_P_C));
        if (x >= v) p |= JS_P_C;
        if (x == v) p |= JS_P_Z;
        if ((uint8_t)(x - v) & 0x80u) p |= JS_P_N;
        Q.vclock += volta; n += 2u;
        if (x == v) break;                      /* BNE nao tomado */
    }
#ifndef RNRR_CONFERIR
achou:
#endif
    if (!n) return 0;
    cpu->p = p;
    if (p & JS_P_Z) cpu->pc = (uint16_t)(cpu->pc + 5u);
    Q.info.instrucoes += n;
    return 1;
}

/* Mede um laco em C (RNRR_PERFIL): tempo e chamadas so quando rodou, e o som que andou dentro. */
#ifdef RNRR_PERFIL
static int q_mede_laco(int feito, uint32_t t0, uint64_t som0, uint64_t somv0) {
    if (feito) {
        g_perfil[PERFIL_ROTINAS_C] += (uint32_t)(perfil_agora() - t0);
        g_perfil_vezes[PERFIL_ROTINAS_C]++;
    }
    g_perfil[PERFIL_SOM_ROTINAS] += g_perfil[PERFIL_SOM] - som0;
    g_perfil_vezes[PERFIL_SOM_ROTINAS] += g_perfil_vezes[PERFIL_SOM] - somv0;
    return feito;
}
#define Q_LACO(chamada) q_mede_laco((chamada), t0, som0, somv0)
#else
#define Q_LACO(chamada) (chamada)
#endif

/* Tenta um laco em C no PC atual. 1 = rodou (pelo menos uma volta). Este switch e a unica
 * lista dos PCs (o RNRR_CONFERE_ROTINAS passa por aqui tambem). */
static inline int q_rotina_c(JSV10_2Machine *m, JSCPU *cpu, uint32_t evento) {
    const unsigned mx = cpu->p & (JS_P_M | JS_P_X);
    unsigned k;
    enum { ESPERA, MULT, COPIA };
    unsigned tipo;
    switch (cpu->pc) {   /* quase nunca e um destes */
    case 0xFC6Fu: tipo = ESPERA; k = 0; break;
    case 0xFC9Eu: tipo = ESPERA; k = 1; break;
    case 0x9DB5u: tipo = MULT; k = 0; break;
    case 0xC759u: tipo = COPIA; k = 0; break;
    case 0xC76Cu: tipo = COPIA; k = 1; break;
    case 0xC781u: tipo = COPIA; k = 2; break;
    case 0xC794u: tipo = COPIA; k = 3; break;
    default: return 0;
    }
    if (cpu->pbr != 0x80u || cpu->e) return 0;
    if (tipo == ESPERA ? mx != (JS_P_M | JS_P_X) : mx != 0u) return 0;   /* espera: 8 bits; o resto: 16 */
    {
#ifdef RNRR_PERFIL
        const uint32_t t0 = perfil_agora();
        const uint64_t som0 = g_perfil[PERFIL_SOM], somv0 = g_perfil_vezes[PERFIL_SOM];
#endif
        if (tipo == ESPERA) return Q_LACO(q_laco_espera(m, cpu, evento, k));
        if (tipo == MULT) return Q_LACO(q_laco_mult(m, cpu, evento));
        return Q_LACO(q_laco_copia(m, cpu, evento, k));
    }
}

#ifdef RNRR_CONFERE_ROTINAS
#include <stdio.h>
static struct {
    int ativo;
    uint16_t pc_ini;
    JSCPU cpu;
    uint8_t ob;
    uint32_t vclock, instr;
    uint8_t wram[JSV10_2_WRAM_SIZE];
    unsigned long ok, erro;
} g_cr;
static uint8_t g_cr_antes[JSV10_2_WRAM_SIZE];

/* Roda o C, guarda o resultado e desfaz: as instrucoes originais rodam em seguida. */
static void q_confere_entra(JSV10_2Machine *m, JSCPU *cpu, uint32_t evento) {
    JSCPU antes = *cpu;
    uint8_t ob = m->open_bus;
    uint32_t vc = Q.vclock, ni = Q.info.instrucoes;
    if (g_cr.ativo) return;
    /* a espera do som mexe no SPC700 (nao da para desfazer): conferida pelo CRC do som */
    if (cpu->pc == 0xFC6Fu || cpu->pc == 0xFC9Eu) return;
    memcpy(g_cr_antes, m->wram, sizeof(g_cr_antes));
    if (!q_rotina_c(m, cpu, evento)) return;
    g_cr.cpu = *cpu; g_cr.ob = m->open_bus; g_cr.vclock = Q.vclock; g_cr.instr = Q.info.instrucoes;
    memcpy(g_cr.wram, m->wram, sizeof(g_cr.wram));
    g_cr.pc_ini = antes.pc;
    memcpy(m->wram, g_cr_antes, sizeof(g_cr_antes));
    *cpu = antes; m->open_bus = ob; Q.vclock = vc; Q.info.instrucoes = ni;
    g_cr.ativo = 1;
}

/* Quando as originais rodaram o mesmo numero de instrucoes, compara. */
static void q_confere_sai(JSV10_2Machine *m, const JSCPU *cpu) {
    int dif;
    if (!g_cr.ativo || Q.info.instrucoes != g_cr.instr) return;
    g_cr.ativo = 0;
    dif = memcmp(&g_cr.cpu, cpu, sizeof(*cpu)) != 0 || memcmp(g_cr.wram, m->wram, sizeof(g_cr.wram)) != 0 ||
          g_cr.vclock != Q.vclock || g_cr.ob != m->open_bus;
    if (!dif) { g_cr.ok++; return; }
    if (g_cr.erro++ < 10u) {
        unsigned k;
        printf("LACO 80:%04X DIFERE: C pc=%04X a=%04X x=%04X y=%04X p=%02X ob=%02X vclock=%u | original pc=%04X a=%04X x=%04X y=%04X p=%02X ob=%02X vclock=%u\n",
               g_cr.pc_ini, g_cr.cpu.pc, g_cr.cpu.a, g_cr.cpu.x, g_cr.cpu.y, g_cr.cpu.p, g_cr.ob, g_cr.vclock,
               cpu->pc, cpu->a, cpu->x, cpu->y, cpu->p, m->open_bus, Q.vclock);
        for (k = 0; k < JSV10_2_WRAM_SIZE; k++)
            if (g_cr.wram[k] != m->wram[k]) { printf("  wram %05X: C %02X original %02X\n", k, g_cr.wram[k], m->wram[k]); break; }
    }
}

unsigned long js_quadro_rotinas_resumo(void) {
    printf("lacos em C conferidos: %lu iguais, %lu diferentes\n", g_cr.ok, g_cr.erro);
    return g_cr.erro;
}
#endif
#endif
