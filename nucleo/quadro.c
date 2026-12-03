/* quadro.c - PS2 (reescrita em C, etapa 2): o "modo quadro". Veja quadro.h.
 *
 * Tempo: cada quadro tem 262 linhas de 1364 ciclos do relogio mestre (NTSC). O jogo
 * roda instrucao por instrucao; vclock (ciclos desde o comeco do quadro) cresce com uma
 * estimativa dos ciclos de cada instrucao (bytes buscados + ciclos internos do plano).
 * Os eventos acontecem quando vclock passa do ponto deles:
 *   - linhas 1..224: HDMA da linha e desenho da linha (ponto de desenho da linha);
 *   - IRQ por V (VTIME, se ligada em $4200);
 *   - linha 225: inicio do VBlank (quadro pronto, NMI, leitura automatica dos controles);
 *   - linha 262: fim do quadro (novo quadro, HDMA do comeco).
 * O som (SPC700 + DSP) sincroniza pelo relogio virtual a cada acesso as portas $2140-$2143,
 * entao as esperas de eco do jogo fazem o SPC700 andar como no console. */
#include "quadro.h"
#include "ptbr.h"   /* PS2 v4m */
/* PS2 (03/12/2026, medida): o monitor do kit 0.7.0 so no ELF de teste (MONITOR=1 no
 * compilar_port_ps2.sh, -DKIT_MONITOR). Q_MON(n) passa a contar o tempo na secao n: aqui
 * SEC_65816 (e o resto do nucleo), SEC_PPU_GS (linhas e fim do quadro) e SEC_SOM (SPC700 + DSP),
 * de nucleo/secoes_monitor.h. Sem -DKIT_MONITOR some (CRC e ELF de lancamento iguais). */
#include "secoes_monitor.h"   /* desembaracar G (03/12/2026) */
#ifdef KIT_MONITOR
#include "kit/monitor.h"
#define Q_MON(n) KIT_MARCA(n)
#else
#define Q_MON(n) ((void)0)
#endif

#include <stdlib.h>
#include <string.h>

#include "indice_corpos.h"
#include "js_v10_2_scpu_dispatch.h"
#include "perfil.h"
#include "medida.h"
#include "quadro_dma.h"
#include "v10_2_apu.h"
#include "v10_2_ppu.h"

enum {
    Q_LINHA = 1364,                 /* ciclos do relogio mestre por linha */
    Q_LINHAS = 262,
    Q_VBLANK = 225,                 /* primeira linha do VBlank (sem overscan) */
    Q_VISIVEIS = 224,
    Q_PONTO_DESENHO = 1104,         /* onde, na linha, ela e desenhada (as escritas antes valem) */
    Q_HBLANK = 1096,                /* $4212 bit 6 a partir daqui na linha */
    Q_QUADRO = Q_LINHA * Q_LINHAS
};

/* Estado do modo quadro (uma maquina so, como o resto do nucleo). */
static struct {
    JSV10_2Machine *m;
    QuadroDma dma;
    uint32_t vclock;                /* ciclos desde o comeco do quadro */
    uint64_t base;                  /* relogio mestre no comeco do quadro (som) */
    unsigned prox_linha;            /* proxima linha a tratar (0..224; 225 = acabou) */
    uint32_t irq_visto;             /* o temporizador de IRQ ja foi conferido ate aqui */
    uint8_t nmitimen, hdmaen, rdnmi, timeup, irq_linha, nmi_pendente, vblank_feito;
    uint8_t reagenda;               /* o temporizador mudou: recalcular o proximo evento */
    uint16_t vtime, htime;
    uint8_t mpya, mpyb, divb, wrio;
    uint16_t dividendo, rddiv, rdmpy;
    uint8_t joy[8];
    uint8_t desenhar;
    JSQuadroInfo info;
} Q;

const JSQuadroInfo *js_quadro_info(void) { return &Q.info; }

/* ------------------------------------------------------------- planos e corpos --- */
typedef struct { uint32_t chave; const JSV10_2TimingPlan *p; const uint32_t *par; uint16_t modelo; uint16_t ciclos[2]; } QPlano;
/* 16384 posicoes: a corrida usa ~7.400 contextos; com 4096 as colisoes faziam a busca
 * binaria do plano e do corpo de novo a cada volta. */
enum { Q_CACHE_BITS = 14 };
static QPlano g_qplano[1u << Q_CACHE_BITS];

/* v3i: duas posicoes por entrada (a par de posicoes do mesmo hash): a corrida tinha ~290
 * faltas por quadro com uma so, cada uma com as buscas binarias do plano e do corpo. A
 * nova entra na posicao 0 e a velha desce para a 1. */
static const QPlano *q_plano(uint32_t chave) {
    QPlano *c = &g_qplano[((chave * 2654435761u) >> (32 - Q_CACHE_BITS)) & ~1u];
    const JSV10_2TimingPlan *p;
    const JSV10_2Corpo *k;
    const uint32_t *par = 0;
    unsigned ms;
    if (c[0].p && c[0].chave == chave) return c;
    if (c[1].p && c[1].chave == chave) return &c[1];
    p = js_v10_2_timing_plan(chave);
    if (!p || !p->executable) return 0;
    k = jsv10_2_corpo(chave, &par);
    if (!k) return 0;
    c[1] = c[0];
    c->chave = chave; c->p = p; c->par = par; c->modelo = k->modelo;
    /* estimativa do tempo: os bytes buscados (6 ou 8 ciclos cada, como o MEMSEL e o banco
     * mandam) e o resto dos ciclos do plano a 7 (media entre interno 6 e memoria 8) */
    for (ms = 0; ms < 2u; ms++) {
        unsigned i, t = 0;
        for (i = 0; i < p->length; i++)
            t += js_v10_2_access_clocks((p->address & 0xFF0000u) | (uint16_t)((p->address + i) & 0xFFFFu), (uint8_t)ms);
        if (p->cycle_min > p->length) t += 7u * (p->cycle_min - p->length);
        c->ciclos[ms] = (uint16_t)t;
    }
    return c;
}

/* v3n: tabela direta por banco para o codigo da ROM ($8000-$FFFF): uma entrada pequena por
 * endereco, na ordem do codigo, entao instrucoes vizinhas caem na mesma linha de cache (o
 * hash acima custava uma falta de cache por instrucao, ~2,6 ms por quadro no PS2). A entrada
 * guarda o contexto (E, M, X) da ultima vez; outro contexto, ou codigo fora da ROM, vai pelo
 * hash. As entradas sao do codigo fixo da ROM e nao mudam durante o jogo. */
typedef struct { const uint32_t *par; uint16_t mc; uint8_t ciclos[2]; } QEnt;   /* mc = modelo << 4 | 8 | ctx */
static QEnt *g_qtab[256];
static uint8_t g_qtab_falhou[256];   /* sem memoria para o banco: fica no hash */

/* Preenche a entrada da tabela direta. 0 = nao cabe (fora da ROM, modelo >= 4096, ciclos >= 256
 * ou sem memoria): o laco usa o q_plano. */
static const QEnt *q_entrada_lenta(uint32_t chave) {
    const QPlano *c;
    uint32_t pc = (chave >> 3) & 0xFFFFu, banco = chave >> 19;
    QEnt *e;
    if (g_qtab_falhou[banco]) return 0;
    c = q_plano(chave);
    if (!c || c->modelo >= 4096u || c->ciclos[0] >= 256u || c->ciclos[1] >= 256u) return 0;
    /* uma vez por banco (80, 81, 92 e 00 na corrida), nos primeiros quadros */
    if (!g_qtab[banco] && !(g_qtab[banco] = (QEnt *)calloc(32768u, sizeof(QEnt)))) { g_qtab_falhou[banco] = 1; return 0; }
    e = &g_qtab[banco][pc & 0x7FFFu];
    e->par = c->par;
    e->mc = (uint16_t)((c->modelo << 4) | 8u | (chave & 7u));
    e->ciclos[0] = (uint8_t)c->ciclos[0];
    e->ciclos[1] = (uint8_t)c->ciclos[1];
    return e;
}

static inline const QEnt *q_entrada(uint32_t chave) {
    uint32_t pc = (chave >> 3) & 0xFFFFu;
    const QEnt *t;
    if (!(pc & 0x8000u)) return 0;   /* fora da ROM: so o hash */
    t = g_qtab[chave >> 19];
    if (t) {
        const QEnt *e = &t[pc & 0x7FFFu];
        if ((e->mc & 15u) == (8u | (chave & 7u))) return e;
    }
    return q_entrada_lenta(chave);
}

/* ------------------------------------------------------------------ barramento --- */
static void q_acesso_ppu(JSV10_2PpuAccess *a) {
    JSV10_2Machine *m = Q.m;
    a->scanline = (uint16_t)(Q.vclock / Q_LINHA);
    a->hclock = (uint16_t)(Q.vclock % Q_LINHA);
    a->vblank_start = Q_VBLANK;
    a->nmi_scanline = Q_VBLANK;
    a->odd_frame = m->scheduler.field_odd;
    a->io_port_output = Q.wrio;
    a->external_open_bus = m->open_bus;
}

#ifdef RNRR_MEDE_PARTES
/* v4b: medida por parte (nucleo/medida.h); o som que roda dentro das rotinas medidas tambem
 * vai para MED_SOM_NAS_ROTINAS */
uint32_t g_medida[MED_N];
uint32_t g_medida_vezes[MED_N];
int g_medida_rotina = -1;
static uint32_t q_med_t0;
static uint8_t q_med_pausado;   /* nos eventos do quadro e fora do nucleo a rotina nao conta */
#define Q_MED_SOM_FIM(v) do { const uint32_t d_ = med_agora() - (v); g_medida[MED_SOM] += d_; \
    g_medida_vezes[MED_SOM]++; if (g_medida_rotina >= 0 && !q_med_pausado) g_medida[MED_SOM_NAS_ROTINAS] += d_; } while (0)
/* entrada e saida (o RTS, antes de rodar) das rotinas que falam com o processador de som; a
 * unica lista dos PCs (o laco do 65816, quadro_cpu.inc, para nos mesmos) */
static inline int q_med_entrada(uint16_t pc) {
    return pc == 0xFC4Fu ? MED_FC4F : pc == 0xFC94u ? MED_FC94 : pc == 0xF9F6u ? MED_F9F6 : pc == 0xFA38u ? MED_FA38 : -1;
}
static inline int q_med_saida(int r, uint16_t pc) {   /* r < 0: a saida de qualquer uma */
    return ((r < 0 || r == MED_FC4F) && pc == 0xFC93u) || ((r < 0 || r == MED_FC94) && pc == 0xFCADu) ||
           ((r < 0 || r == MED_F9F6) && (pc == 0xFA30u || pc == 0xFA37u)) || ((r < 0 || r == MED_FA38) && pc == 0xFAE9u);
}
static inline int q_med_ponto(uint16_t pc) { return q_med_entrada(pc) >= 0 || q_med_saida(-1, pc); }
static inline void q_med_pc(uint16_t pc) {
    if (g_medida_rotina < 0) {
        const int r = q_med_entrada(pc);
        if (r >= 0) { g_medida_rotina = r; q_med_t0 = med_agora(); }
        return;
    }
    if (q_med_saida(g_medida_rotina, pc)) {
        g_medida[g_medida_rotina] += med_agora() - q_med_t0;
        g_medida_vezes[g_medida_rotina]++;
        g_medida_rotina = -1;
    }
}
/* os eventos do quadro (linhas, VBlank) nao contam no tempo da rotina */
static inline void q_med_pausa(void) {
    if (g_medida_rotina >= 0 && !q_med_pausado) g_medida[g_medida_rotina] += med_agora() - q_med_t0;
    q_med_pausado = 1;
}
static inline void q_med_volta(void) { if (g_medida_rotina >= 0) q_med_t0 = med_agora(); q_med_pausado = 0; }
#else
#define Q_MED_SOM_FIM(v) do { } while (0)
#endif

static void q_som_em_dia(void) {
#ifdef RNRR_TESTE_SEM_SPC
    return;   /* v4c (teste): o processador de som nao roda */
#endif
    JSV10_2Machine *m = Q.m;
    uint64_t agora = Q.base + Q.vclock;
    MED_INI(tm);
    Q_MON(SEC_SOM);
    if (agora > m->scheduler.master_clock) m->scheduler.master_clock = agora;
    js_v10_2_apu_sync(&m->apu, m->scheduler.master_clock);
    Q_MON(SEC_65816);
    Q_MED_SOM_FIM(tm);
    Q.info.sincronizacoes_som++;
}

/* PS2 v3t: leitura de $2140-$2143 (o mesmo que q_som_em_dia + js_v10_2_apu_cpu_read em q_le_b) */
static uint8_t q_le_porta_som(uint8_t porta) {
    JSV10_2Machine *m = Q.m;
    uint64_t agora = Q.base + Q.vclock;
    uint8_t v;
    MED_INI(tm);
    if (agora > m->scheduler.master_clock) m->scheduler.master_clock = agora;
    Q_MON(SEC_SOM);
    if (js_v10_2_apu_sync_le(&m->apu, m->scheduler.master_clock, porta, &v) != JSV10_2_APU_OK) v = 0;
    Q_MON(SEC_65816);
    Q_MED_SOM_FIM(tm);
    Q.info.sincronizacoes_som++;
    return v;
}

static int q_sistema(uint8_t banco) { return banco <= 0x3Fu || (banco >= 0x80u && banco <= 0xBFu); }

static uint8_t q_le_b(void *ctx, uint8_t r);
static void q_escreve_b(void *ctx, uint8_t r, uint8_t v);

static uint8_t q_le_io(uint16_t off) {
    JSV10_2Machine *m = Q.m;
    unsigned linha = Q.vclock / Q_LINHA, h = Q.vclock % Q_LINHA;
    uint8_t v;
    switch (off) {
    case 0x4210: v = (uint8_t)((Q.rdnmi ? 0x80u : 0u) | 0x02u); Q.rdnmi = 0; return v;
    case 0x4211: v = Q.timeup ? 0x80u : 0u; Q.timeup = 0; Q.irq_linha = 0; return v;
    case 0x4212:
        v = 0;
        if (linha >= Q_VBLANK) v |= 0x80u;
        if (h >= Q_HBLANK || h < 16u) v |= 0x40u;
        if ((Q.nmitimen & 1u) && linha >= Q_VBLANK && linha < Q_VBLANK + 3u) v |= 0x01u;
        return v;
    case 0x4213: return Q.wrio;
    case 0x4214: return (uint8_t)Q.rddiv;
    case 0x4215: return (uint8_t)(Q.rddiv >> 8);
    case 0x4216: return (uint8_t)Q.rdmpy;
    case 0x4217: return (uint8_t)(Q.rdmpy >> 8);
    default:
        if (off >= 0x4218u && off <= 0x421Fu) return Q.joy[off - 0x4218u];
        return m->open_bus;
    }
}

static void q_escreve_io(uint16_t off, uint8_t v);

static uint8_t q_le(JSV10_2Machine *m, uint32_t a) {
    uint8_t banco = (uint8_t)(a >> 16), v;
    uint16_t off = (uint16_t)a;
    if ((banco & 0xFEu) == 0x7Eu) v = m->wram[((uint32_t)(banco & 1u) << 16) | off];
    else if (off >= 0x8000u) v = m->rom[((uint32_t)(banco & 0x1Fu) << 15) | (off & 0x7FFFu)];
    else if (q_sistema(banco)) {
        if (off <= 0x1FFFu) v = m->wram[off];
        else if (off >= 0x2100u && off <= 0x21FFu) v = q_le_b(0, (uint8_t)(off - 0x2100u));
        else if (off == 0x4016u || off == 0x4017u) v = 0;   /* o jogo usa a leitura automatica */
        else if (off >= 0x4200u && off <= 0x421Fu) v = q_le_io(off);
        else if (off >= 0x4300u && off <= 0x437Fu) v = quadro_dma_le(&Q.dma, off);
        else v = m->open_bus;
    } else v = m->open_bus;
    m->open_bus = v;
    return v;
}

#ifdef RNRR_CONFERE_ROTINAS
static void q_hw_registra(uint32_t a, uint8_t v);   /* v4f (quadro_rotinas.inc) */
#endif
static void q_escreve(JSV10_2Machine *m, uint32_t a, uint8_t v) {
    uint8_t banco = (uint8_t)(a >> 16);
    uint16_t off = (uint16_t)a;
    m->open_bus = v;
#ifdef RNRR_CONFERE_ROTINAS
    if (q_sistema(banco) && (off == 0x2118u || off == 0x2119u)) q_hw_registra(a, v);
#endif
    if ((banco & 0xFEu) == 0x7Eu) { m->wram[((uint32_t)(banco & 1u) << 16) | off] = v; return; }
    if (!q_sistema(banco) || off >= 0x8000u) return;            /* ROM: o jogo nao escreve */
    if (off <= 0x1FFFu) { m->wram[off] = v; return; }
    if (off >= 0x2100u && off <= 0x21FFu) { q_escreve_b(0, (uint8_t)(off - 0x2100u), v); return; }
    if (off >= 0x4200u && off <= 0x421Fu) { q_escreve_io(off, v); return; }
    if (off >= 0x4300u && off <= 0x437Fu) { quadro_dma_escreve(&Q.dma, off, v); return; }
}

/* Barramento B ($2100-$21FF): PPU, portas do som, porta da WRAM. */
static uint8_t q_le_b(void *ctx, uint8_t r) {
    JSV10_2Machine *m = Q.m;
    uint8_t v = m->open_bus;
    (void)ctx;
    if (r <= 0x3Fu) {
        JSV10_2PpuAccess a;
        q_acesso_ppu(&a);
        if (js_v10_2_ppu_read(&m->ppu, (uint16_t)(0x2100u + r), &a, &v) != JSV10_2_PPU_OK) v = m->open_bus;
    } else if (r <= 0x7Fu) {
        v = q_le_porta_som((uint8_t)(r & 3u));
    } else if (r == 0x80u) {
        v = m->wram[m->wram_position & 0x1FFFFu];
        m->wram_position = (m->wram_position + 1u) & 0x1FFFFu;
    }
    return v;
}

static void q_escreve_b(void *ctx, uint8_t r, uint8_t v) {
    JSV10_2Machine *m = Q.m;
    (void)ctx;
    if (r <= 0x3Fu) {
        JSV10_2PpuAccess a;
        q_acesso_ppu(&a);
        js_v10_2_ppu_write(&m->ppu, (uint16_t)(0x2100u + r), v, &a);
    } else if (r <= 0x7Fu) {
        q_som_em_dia();
        js_v10_2_apu_cpu_write(&m->apu, (uint8_t)(r & 3u), v);
    } else if (r == 0x80u) {
        m->wram[m->wram_position & 0x1FFFFu] = v;
        m->wram_position = (m->wram_position + 1u) & 0x1FFFFu;
    } else if (r == 0x81u) m->wram_position = (m->wram_position & 0x1FF00u) | v;
    else if (r == 0x82u) m->wram_position = (m->wram_position & 0x100FFu) | ((uint32_t)v << 8);
    else if (r == 0x83u) m->wram_position = (m->wram_position & 0x0FFFFu) | ((uint32_t)(v & 1u) << 16);
}

/* Lado A do DMA/HDMA: no SNES ele nao alcanca o barramento B ($21xx) nem os registradores
 * da CPU/DMA ($4000-$43FF): leitura da o barramento aberto, escrita e descartada. */
static int q_a_bloqueado(uint32_t a) {
    uint16_t off = (uint16_t)a;
    return q_sistema((uint8_t)(a >> 16)) && ((off >= 0x2100u && off <= 0x21FFu) || (off >= 0x4000u && off <= 0x43FFu));
}
static uint8_t q_le_a(void *ctx, uint32_t a) { (void)ctx; a &= 0xFFFFFFu; return q_a_bloqueado(a) ? Q.m->open_bus : q_le(Q.m, a); }
static void q_escreve_a(void *ctx, uint32_t a, uint8_t v) { (void)ctx; a &= 0xFFFFFFu; if (!q_a_bloqueado(a)) q_escreve(Q.m, a, v); }
static const QuadroBarramento g_qbarra = {0, q_le_a, q_escreve_a, q_le_b, q_escreve_b};

static void q_irq_confere(void);

static void q_escreve_io(uint16_t off, uint8_t v) {
    if (off == 0x4200u || (off >= 0x4207u && off <= 0x420Au)) {
        q_irq_confere();   /* o que o contador ja cruzou vale pela configuracao antiga */
        Q.reagenda = 1;
    }
    switch (off) {
    case 0x4200:
        /* NMI ligada durante o VBlank com o pedido ainda de pe dispara na hora */
        if ((v & 0x80u) && !(Q.nmitimen & 0x80u) && Q.rdnmi) Q.nmi_pendente = 1;
        Q.nmitimen = v;
        if (!(v & 0x30u)) { Q.timeup = 0; Q.irq_linha = 0; }
        break;
    case 0x4201: Q.wrio = v; break;
    case 0x4202: Q.mpya = v; break;
    case 0x4203: Q.mpyb = v; Q.rdmpy = (uint16_t)(Q.mpya * v); Q.rddiv = v; break;
    case 0x4204: Q.dividendo = (uint16_t)((Q.dividendo & 0xFF00u) | v); break;
    case 0x4205: Q.dividendo = (uint16_t)((Q.dividendo & 0x00FFu) | ((uint16_t)v << 8)); break;
    case 0x4206:
        Q.divb = v;
        if (v) { Q.rddiv = (uint16_t)(Q.dividendo / v); Q.rdmpy = (uint16_t)(Q.dividendo % v); }
        else { Q.rddiv = 0xFFFFu; Q.rdmpy = Q.dividendo; }
        break;
    case 0x4207: Q.htime = (uint16_t)((Q.htime & 0x100u) | v); break;
    case 0x4208: Q.htime = (uint16_t)((Q.htime & 0x0FFu) | ((uint16_t)(v & 1u) << 8)); break;
    case 0x4209: Q.vtime = (uint16_t)((Q.vtime & 0x100u) | v); break;
    case 0x420A: Q.vtime = (uint16_t)((Q.vtime & 0x0FFu) | ((uint16_t)(v & 1u) << 8)); break;
    case 0x420B: Q.vclock += quadro_dma_geral(&Q.dma, v, &g_qbarra); break;
    case 0x420C: Q.hdmaen = v; break;
    case 0x420D: Q.m->memsel = (uint8_t)(v & 1u); break;
    default: break;
    }
}

/* JSBus dos corpos da base: tudo direto, sem tempo por acesso. */
static uint8_t q_bus_le(void *opaque, uint32_t a, int *ok) { *ok = 1; return q_le((JSV10_2Machine *)opaque, a & 0xFFFFFFu); }
static void q_bus_escreve(void *opaque, uint32_t a, uint8_t v, int *ok) { *ok = 1; q_escreve((JSV10_2Machine *)opaque, a & 0xFFFFFFu, v); }

/* ---------------------------------------------------------------- interrupcoes --- */
static void q_empilha(JSV10_2Machine *m, uint8_t v) {
    q_escreve(m, m->cpu.s, v);
    m->cpu.s = (uint16_t)(m->cpu.s - 1u);
    if (m->cpu.e) m->cpu.s = (uint16_t)(0x0100u | (m->cpu.s & 0xFFu));
}

static int q_interrupcao(JSV10_2Machine *m, int nmi) {
    uint16_t vetor;
    if (m->cpu.e) {
        q_empilha(m, (uint8_t)(m->cpu.pc >> 8)); q_empilha(m, (uint8_t)m->cpu.pc);
        q_empilha(m, (uint8_t)((m->cpu.p | 0x20u) & ~0x10u));   /* B = 0: interrupcao de hardware */
        vetor = nmi ? 0xFFFAu : 0xFFFEu;
    } else {
        q_empilha(m, m->cpu.pbr);
        q_empilha(m, (uint8_t)(m->cpu.pc >> 8)); q_empilha(m, (uint8_t)m->cpu.pc);
        q_empilha(m, m->cpu.p);
        vetor = nmi ? 0xFFEAu : 0xFFEEu;
    }
    m->cpu.p = (uint8_t)((m->cpu.p | JS_P_I) & (uint8_t)~JS_P_D);
    m->cpu.pbr = 0u;
    {   /* PS2 (revisao geral 03/12): o byte baixo e lido antes, como no SNES (a ordem dos operandos
         * de | nao e garantida em C e o ultimo lido fica no barramento aberto) */
        const uint8_t baixo = q_le(m, vetor);
        m->cpu.pc = (uint16_t)(baixo | ((uint16_t)q_le(m, (uint16_t)(vetor + 1u)) << 8));
    }
    js_cpu_normalize(&m->cpu);
    Q.vclock += 8u * 7u;   /* 7-8 ciclos da entrada */
    if (nmi) Q.info.nmis++; else Q.info.irqs++;
    return js_v10_2_timing_plan(js_cpu_context_key(&m->cpu)) != 0;
}

/* a mesma chave do js_cpu_context_key, em linha (uma vez por instrucao) */
static inline uint32_t q_chave(const JSCPU *c) {
    /* v3o: E1 = 7 (E, M e X); E0 = M no bit 1 e X no bit 0, que sao os bits 5 e 4 do P */
    return ((((uint32_t)c->pbr << 16) | c->pc) << 3) | (c->e ? 7u : (((unsigned)c->p >> 4) & 3u));
}

/* -------------------------------------------------------------------- eventos --- */
enum { Q_SEM_IRQ = 0xFFFFFFFFu };

/* Primeiro instante >= desde (neste quadro) em que o temporizador pede IRQ.
 * $4200 bits 5:4: 01 = toda linha no H, 10 = linha V no comeco, 11 = linha V no H. */
static uint32_t q_irq_alvo(uint32_t desde) {
    unsigned modo = (Q.nmitimen >> 4) & 3u;
    uint32_t h = (uint32_t)Q.htime * 4u, t;
    if (!modo) return Q_SEM_IRQ;
    if (modo != 2u && Q.htime > 339u) return Q_SEM_IRQ;
    if (modo == 1u) {
        t = (desde / Q_LINHA) * (uint32_t)Q_LINHA + h;
        if (t < desde) t += Q_LINHA;
        return t < Q_QUADRO ? t : Q_SEM_IRQ;
    }
    if (Q.vtime >= Q_LINHAS) return Q_SEM_IRQ;
    t = Q.vtime * (uint32_t)Q_LINHA + (modo == 3u ? h : 0u);
    return t >= desde ? t : Q_SEM_IRQ;
}

/* Registra os cruzamentos do temporizador ate vclock (neste quadro). irq_visto = primeiro
 * ciclo ainda nao conferido. */
static void q_irq_confere(void) {
    uint32_t t;
    while ((t = q_irq_alvo(Q.irq_visto)) != Q_SEM_IRQ && Q.vclock >= t) {
        Q.timeup = 1; Q.irq_linha = 1;
        Q.irq_visto = t + 1u;
    }
    if (Q.vclock + 1u > Q.irq_visto) Q.irq_visto = Q.vclock + 1u;
}

static uint32_t q_proximo_evento(void) {
    uint32_t e = Q_QUADRO, t;
    if (Q.prox_linha <= Q_VISIVEIS) e = Q.prox_linha * (uint32_t)Q_LINHA + Q_PONTO_DESENHO;
    if (!Q.vblank_feito && Q_VBLANK * (uint32_t)Q_LINHA < e) e = Q_VBLANK * (uint32_t)Q_LINHA;
    t = q_irq_alvo(Q.irq_visto);
    if (t < e) e = t;
    return e;
}

/* Processa os eventos ate vclock. Devolve 1 quando o VBlank comecou (quadro pronto). */
static int q_eventos(void) {
    JSV10_2Machine *m = Q.m;
    int pronto = 0;
    /* IRQ do temporizador: so quando o contador cruza o alvo (pode haver varias por quadro) */
    q_irq_confere();
    /* linhas 0..224: desenha a linha (a 0 nao aparece) e depois roda o HDMA do HBlank dela,
     * que vale para a linha seguinte */
    while (Q.prox_linha <= Q_VISIVEIS && Q.vclock >= Q.prox_linha * (uint32_t)Q_LINHA + Q_PONTO_DESENHO) {
        /* PS2 v4n: depois do NMI (o jogo reescreve as opcoes da pausa na VRAM nele), antes da
         * primeira linha desenhada */
        if (g_ptbr && Q.prox_linha == 1u) ptbr_mapas(&m->ppu);
        if (Q.desenhar && Q.prox_linha >= 1u) {
            Q_MON(SEC_PPU_GS);
            js_v10_2_ppu_render_scanline(&m->ppu, Q.prox_linha, Q.prox_linha - 1u);
            Q_MON(SEC_65816);
        }
        Q.vclock += quadro_hdma_linha(&Q.dma, Q.hdmaen, &g_qbarra);
        Q.prox_linha++;
        Q.info.linhas++;
    }
    /* VBlank: quadro pronto, NMI, controles */
    if (!Q.vblank_feito && Q.vclock >= Q_VBLANK * (uint32_t)Q_LINHA) {
        unsigned i;
        Q.vblank_feito = 1;
        if (Q.desenhar && m->ppu.ps2_gs) { Q_MON(SEC_PPU_GS); m->ppu.ps2_gs->fim_quadro(m->ppu.ps2_gs_ctx, &m->ppu); Q_MON(SEC_65816); }
        /* com o GS a imagem nao passa pelo framebuffer (so no teste, que desenha os dois) */
        if (Q.desenhar && (!m->ppu.ps2_gs || m->ppu.ps2_gs_tambem_soft))
            memcpy(m->published_framebuffer, m->ppu.framebuffer, sizeof(m->published_framebuffer));
        m->frame_ready = 1u;
        m->frame_sequence++;
        Q.rdnmi = 1;
        if (Q.nmitimen & 0x80u) Q.nmi_pendente = 1;
        if (Q.nmitimen & 1u) {
            for (i = 0; i < 2u; i++) {
                uint16_t w = m->scheduler.controller_state[i];
                Q.joy[2u * i] = (uint8_t)w;          /* $4218/$421A: A X L R */
                Q.joy[2u * i + 1u] = (uint8_t)(w >> 8); /* $4219/$421B: B Y Sl St cima baixo esq dir */
            }
        }
        q_som_em_dia();   /* o som anda pelo menos uma vez por quadro, mesmo sem acesso as portas */
        pronto = 1;
    }
    /* fim do quadro */
    /* while: um DMA enorme pode passar de um quadro (o quadro do meio fica sem linhas,
     * VBlank e IRQ; aproximacao aceita, o jogo nao faz isso) */
    while (Q.vclock >= Q_QUADRO) {
        Q.vclock -= Q_QUADRO;
        Q.base += Q_QUADRO;
        Q.irq_visto = 0;          /* o trecho ja andado do quadro novo e conferido abaixo */
        Q.prox_linha = 0;
        Q.vblank_feito = 0;
        Q.rdnmi = 0;
        m->scheduler.field_odd ^= 1u;
        quadro_hdma_inicia_quadro(&Q.dma, Q.hdmaen, &g_qbarra);
        q_irq_confere();
    }
    return pronto;
}

/* ---------------------------------------------------------------------- API --- */
int js_quadro_liga(JSV10_2Machine *m) {
    if (!m) return 0;
    memset(&Q, 0, sizeof(Q));
    Q.m = m;
    quadro_dma_inicia(&Q.dma);
    Q.prox_linha = 0;
    Q.base = m->scheduler.master_clock;
    Q.desenhar = 1;
    Q.wrio = 0xFFu; Q.mpya = 0xFFu; Q.dividendo = 0xFFFFu;   /* valores do power-on */
    Q.htime = Q.vtime = 0x1FFu;
    quadro_hdma_inicia_quadro(&Q.dma, Q.hdmaen, &g_qbarra);
return 1;
}

/* Laco de espera do quadro (80:BD06: LDA $0355 / CMP #2 / BEQ / JSR $F9F6 / BRA): se o
 * NMI ainda nao liberou e a fila de comandos de som esta vazia ($1A5C == $1A5E), nada
 * muda ate o proximo evento: pula para ele. */
#define Q_PC_ESPERA 0xBD06u   /* o laco do 65816 (quadro_cpu.inc) para aqui tambem */
static int q_espera(JSV10_2Machine *m) {
    return m->cpu.pc == Q_PC_ESPERA && m->cpu.pbr == 0x80u && !m->cpu.e &&
           ((m->cpu.dbr & 0x40u) == 0u || m->cpu.dbr == 0x7Eu) && m->wram[0x0355] != 2u &&   /* revisao v4f: LDA $0355 na WRAM */
           m->wram[0x1A5C] == m->wram[0x1A5E] && m->wram[0x1A5D] == m->wram[0x1A5F];
}

#include "quadro_rotinas.inc"   /* v3l: rotinas quentes do 65816 em C */
#include "quadro_cpu.inc"       /* v4k: o 65816 em laco com os registradores locais */
#ifdef RNRR_TESTE_SEM_SPC
#include "teste_sem_spc.inc"    /* v4c (teste): rotinas de som do 65816 voltam na hora, sem SPC700 */
#endif

/* toda saida de js_quadro_roda: desliga a conferencia do sucessor e a memoria rapida */
static inline void q_sai_execucao(void) { js_v05c_sem_guarda = 0; js_mem_rapida.wram = 0; }

int js_quadro_roda(JSV10_2Machine *m, int desenhar, JSV10_2Stop *s) {
    JSBus bus;
    JSStop v05;
    if (!m || Q.m != m) return 0;
    js_v10_2_stop_clear(s);
    Q_MON(SEC_65816);
    if (g_ptbr) ptbr_glifos(&m->ppu);   /* PS2 v4m: letras acentuadas na fonte que o jogo carregou */
    Q.desenhar = (uint8_t)(desenhar != 0);
    m->ppu.ps2_sem_desenho = (uint8_t)!Q.desenhar;
    memset(&Q.info, 0, sizeof(Q.info));
    bus.opaque = m; bus.read8 = q_bus_le; bus.write8 = q_bus_escreve;
    m->frame_ready = 0;
    js_stop_clear(&v05);   /* so muda numa parada, e ai a funcao volta */
#ifdef RNRR_MEDE_PARTES
    q_med_volta();
#endif
#ifndef RNRR_CONFERIR
    /* v3i: sem a conferencia do sucessor so dentro do modo quadro (veja v05c_static_cpu.c) */
    js_v05c_sem_guarda = 1;
    /* v3k: WRAM e ROM direto nos corpos (v05c_static_cpu.c); desligado em toda saida */
    if (m->rom) { js_mem_rapida.rom = m->rom; js_mem_rapida.open_bus = &m->open_bus; js_mem_rapida.wram = m->wram; }
#endif
    for (;;) {
        uint32_t evento = q_proximo_evento();
        while (Q.vclock < evento) {
            const QPlano *c;
            const uint32_t *par;
            uint16_t modelo;
            unsigned ciclos[2];
            JSExecResult r;
            JSCPU *cpu = &m->cpu;
            /* v3o: um teste so enquanto nao ha interrupcao pendente (os dois so mudam nos
             * eventos e nas escritas de I/O); a ordem e a de antes: NMI, depois IRQ */
            if (Q.nmi_pendente | Q.irq_linha) {
                if (Q.nmi_pendente) {
                    Q.nmi_pendente = 0;
                    if (!q_interrupcao(m, 1)) goto parou;
                    continue;
                }
                if (!(cpu->p & JS_P_I)) {
                    if (!q_interrupcao(m, 0)) goto parou;
                    continue;   /* a linha de IRQ fica de pe ate o tratador ler $4211 (ou $4200 desligar) */
                }
            }
            if (q_espera(m)) { Q.vclock = evento; Q.info.saltos_espera++; break; }
#ifdef RNRR_CONFERIR
            if (q_chave(cpu) != js_cpu_context_key(cpu)) goto parou;
#endif
#ifdef RNRR_MEDE_PARTES
            if (cpu->pbr == 0x80u) q_med_pc(cpu->pc);
#endif
#ifdef RNRR_TESTE_SEM_SPC
            if (cpu->pbr == 0x80u && cpu->pc >= 0xF9F6u && q_sem_spc(m, cpu)) continue;
#endif
#ifdef Q_ROTINAS_C
#ifdef RNRR_CONFERE_ROTINAS
            q_confere_sai(m, cpu);
            q_confere_entra(m, cpu, evento);
#else
            if (q_rotina_c(m, cpu, evento)) continue;
#endif
#endif
#ifdef Q_CPU_LACO
#ifndef RNRR_CONFERE_CPU
            if (!(Q.nmi_pendente | Q.irq_linha)) {
                unsigned feitas;
                PERFIL_INICIO(tlc);
                feitas = q_cpu_laco(m, evento, ~0u);
                PERFIL_FIM(PERFIL_LACO_CPU, tlc);
                if (feitas) continue;
            }
#else
            q_confere_cpu_antes(m, evento);
#endif
#endif
            {
                const QEnt *e;
                const uint32_t chave = q_chave(cpu);
                PERFIL_INICIO(tpl);
                e = q_entrada(chave);
                if (e) { par = e->par; modelo = (uint16_t)(e->mc >> 4); ciclos[0] = e->ciclos[0]; ciclos[1] = e->ciclos[1]; }
                else {
                    c = q_plano(chave);
                    if (!c) goto parou;
                    par = c->par; modelo = c->modelo; ciclos[0] = c->ciclos[0]; ciclos[1] = c->ciclos[1];
                }
                PERFIL_FIM(PERFIL_PLANO, tpl);
            }
            if (cpu->e > 1u || (cpu->e && ((cpu->p & (JS_P_M | JS_P_X)) != (JS_P_M | JS_P_X)))) goto parou;
#ifdef RNRR_PERFIL_PC
            { extern uint32_t *g_perfil_pc; if (g_perfil_pc) g_perfil_pc[((uint32_t)cpu->pbr << 16) | cpu->pc]++; }
#endif
#ifdef RNRR_PERFIL_MODELO
            g_perfil_modelo[modelo]++;   /* execucoes por modelo (modelo e uint16_t; vetor em perfil.c) */
#endif
            {
                PERFIL_INICIO(tco);
#ifdef RNRR_PERFIL
                const uint64_t som0 = g_perfil[PERFIL_SOM], somv0 = g_perfil_vezes[PERFIL_SOM];
#endif
                r = js_v10_2_compact_execute(cpu, &bus, &v05, modelo, par);
                PERFIL_FIM(PERFIL_CORPO, tco);
#ifdef RNRR_PERFIL
                g_perfil[PERFIL_SOM_CORPO] += g_perfil[PERFIL_SOM] - som0;
                g_perfil_vezes[PERFIL_SOM_CORPO] += g_perfil_vezes[PERFIL_SOM] - somv0;
#endif
            }
            if (r != JS_EXEC_OK) {
                if (s) { s->v05 = v05; s->reason = JSV10_2_STOP_V05; s->source_key = v05.source_key; s->observed_key = v05.observed_key; s->address = v05.address; s->value = v05.value; }
                q_sai_execucao();
                return 0;
            }
            Q.vclock += ciclos[m->memsel ? 1 : 0];   /* MEMSEL depois do corpo (um STA $420D vale ja) */
            Q.info.instrucoes++;
#if defined(Q_CPU_LACO) && defined(RNRR_CONFERE_CPU)
            q_confere_cpu_depois(m);
#endif
            if (Q.reagenda) { Q.reagenda = 0; break; }   /* IRQ reprogramada: novo prazo */
        }
        { int pr; PERFIL_INICIO(tev);
#ifdef RNRR_PERFIL
          const uint64_t som0 = g_perfil[PERFIL_SOM], somv0 = g_perfil_vezes[PERFIL_SOM];
#endif
#ifdef RNRR_MEDE_PARTES
          q_med_pausa();
#endif
          pr = q_eventos(); PERFIL_FIM(PERFIL_RELOGIO, tev);
#ifdef RNRR_MEDE_PARTES
          if (!pr) q_med_volta();   /* no fim do quadro a rotina so volta a contar na proxima chamada */
#endif
#ifdef RNRR_PERFIL
          g_perfil[PERFIL_SOM_EVENTOS] += g_perfil[PERFIL_SOM] - som0;
          g_perfil_vezes[PERFIL_SOM_EVENTOS] += g_perfil_vezes[PERFIL_SOM] - somv0;
#endif
          if (pr) { q_sai_execucao(); return 1; } }
    }
parou:
    q_sai_execucao();
    if (s) {
        s->reason = JSV10_2_STOP_UNKNOWN_CONTEXT;
        s->address = ((uint32_t)m->cpu.pbr << 16) | m->cpu.pc;
        s->source_key = js_cpu_context_key(&m->cpu);
        s->scanline = (uint16_t)(Q.vclock / Q_LINHA);
    }
    return 0;
}
