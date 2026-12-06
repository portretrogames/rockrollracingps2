/* ptbr.c - PS2 v4m: traducao PT-BR propria do port, como a do Mario (textos no codigo, sem patch
 * no arquivo da ROM).
 *
 * Textos: os 229 textos pequenos do jogo passam por uma tabela so, $01:DFB6 (mensagem -> ponteiro
 * de 16 bits no banco 01), lida pela rotina $01:DE80, que poe cada byte numa fila ($7E:DB00): byte
 * < $0E e comando ($0D = nova linha, $00 = fim) e o resto vira o tile (byte - $20) da fonte
 * pequena. Com o portugues ligado, o bloco $01:E180-F453 da copia da ROM e remontado com as frases
 * traduzidas (k_ptbr_txt, gerado de ptbr/textos_ptbr.py) e as originais que ficam (nomes,
 * senhas), sem repetir frases iguais, e a tabela passa a apontar para elas.
 *
 * Acentos: a fonte so tem ASCII $20-$5F (maiusculas). As letras acentuadas usam o lugar de
 * simbolos que nenhum texto do jogo usa (# % & * ; < = > @ [ \ ]): a fonte e comprimida na ROM,
 * entao a troca e na VRAM, depois que o jogo a carrega. A fonte muda de lugar conforme a tela
 * ($0000, $6000, $A000); ela e reconhecida pelo CRC32 do glifo "A" original, e cada simbolo e
 * trocado quando o seu glifo original aparece (um ja trocado nao bate mais). O desenho no GS e avisado antes
 * de cada byte mudado, como numa escrita normal na VRAM. */
#include "ptbr.h"
#include <string.h>
#include "ptbr_dados.h"

int g_ptbr;

#define T_TAB 0xDFB6u   /* tabela: 229 ponteiros de 16 bits (banco 01 = arquivo $8000-$FFFF) */
#define T_INI 0xE180u   /* bloco dos textos (logo depois da tabela) */
#define T_FIM 0xF454u   /* fim do bloco (exclusivo): depois vem codigo */

static uint8_t g_orig[T_FIM - T_TAB];   /* tabela + textos originais (para voltar ao ingles) */
static int g_salvo;
static int g_idx_ok;
static int monta_idx(void);

static unsigned le16(const uint8_t *p) { return (unsigned)p[0] | (unsigned)p[1] << 8; }

/* A ROM tem a tabela e o bloco como o esperado? (ponteiros 0 ou dentro do bloco, e cada texto
 * termina dentro dele) */
static int confere_original(const uint8_t *rom) {
    unsigned k;
    if (rom[T_FIM - 1u] != 0u) return 0;
    for (k = 0; k < PTBR_N; k++) {
        const unsigned v = le16(rom + T_TAB + 2u * k);
        if (v == 0u) continue;
        if (v < T_INI || v >= T_FIM) return 0;
    }
    return 1;
}

int ptbr_rom(uint8_t *rom, size_t tam, int ligar) {
    static uint8_t bloco[T_FIM - T_INI];
    unsigned ini[PTBR_N], len[PTBR_N], k, j, n = 0;
    if (!rom || tam != 0x100000u) return 0;
    if (ligar && !g_idx_ok && !monta_idx()) return 0;
    if (!g_salvo) {
        if (!confere_original(rom)) return 0;
        memcpy(g_orig, rom + T_TAB, sizeof g_orig);
        g_salvo = 1;
    }
    if (!ligar) {
        memcpy(rom + T_TAB, g_orig, sizeof g_orig);
        g_ptbr = 0;
        return 1;
    }
    for (k = 0; k < PTBR_N; k++) {
        const unsigned v = le16(g_orig + 2u * k);
        const uint8_t *s;
        unsigned l;
        if (v == 0u) { ini[k] = 0u; len[k] = 0u; continue; }
        if (k_ptbr_txt[k]) { s = (const uint8_t *)k_ptbr_txt[k]; l = (unsigned)strlen(k_ptbr_txt[k]); }
        else { s = g_orig + (v - T_TAB); l = (unsigned)strlen((const char *)s); }
        if (n + l + 1u > sizeof bloco) return 0;   /* nao coube: fica em ingles */
        memcpy(bloco + n, s, l);
        bloco[n + l] = 0u;
        if (!k_ptbr_txt[k])   /* revisao: texto que fica em ingles usa a virgula dos textos (a da fonte vira ponto) */
            for (j = 0; j < l; j++)
                if (bloco[n + j] == ',') bloco[n + j] = (uint8_t)(PTBR_TILE_VIRGULA_TEXTO + 0x20u);
        for (j = 0; j < k; j++)   /* frase igual ja gravada: mesmo ponteiro */
            if (len[j] == l && ini[j] && !memcmp(bloco + (ini[j] - T_INI), bloco + n, l)) break;
        if (j < k) { ini[k] = ini[j]; len[k] = l; continue; }
        ini[k] = T_INI + n; len[k] = l;
        n += l + 1u;
    }
    memset(bloco + n, 0, sizeof bloco - n);
    memcpy(rom + T_INI, bloco, sizeof bloco);
    for (k = 0; k < PTBR_N; k++) {
        rom[T_TAB + 2u * k] = (uint8_t)ini[k];
        rom[T_TAB + 2u * k + 1u] = (uint8_t)(ini[k] >> 8);
    }
    g_ptbr = 1;
    return 1;
}

static uint32_t crc16b(const uint8_t *p) {   /* CRC32 (o do zlib) de 16 bytes */
    uint32_t c = 0xFFFFFFFFu;
    unsigned i, b;
    for (i = 0; i < 16u; i++) {
        c ^= p[i];
        for (b = 0; b < 8u; b++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}
#define CRC_GLIFO_A 0xD1032CC3u   /* "A" (tile $21) da fonte pequena original: aqui esta a fonte */
/* CRC32 dos glifos originais dos simbolos que viram letras acentuadas (iguais nos menus e na
 * corrida). O descompressor escreve a fonte ao longo de varios quadros: um simbolo pode chegar
 * depois da troca dos outros, entao cada um e conferido e trocado por si. */
static const struct { uint8_t tile; uint32_t crc; } k_orig[] = {
    {0x03, 0xE0FE31F8u}, {0x05, 0x75734B22u}, {0x06, 0x4B1300C4u}, {0x0A, 0x5632A17Cu},
    {0x1B, 0x19552DE5u}, {0x1C, 0x6A800473u}, {0x1D, 0xA9626CBFu}, {0x1E, 0x6CCA3985u},
    {0x20, 0xE5A629C1u}, {0x3B, 0x47E84990u}, {0x3C, 0x6F8F4C12u}, {0x3D, 0xA3C75AE3u},
    {0x04, 0x01959B22u},   /* "$" -> "R$" */
};
/* Separador de milhar (R$20.000): a virgula da fonte (tile $0C, usada pela rotina de numeros)
 * vira uma copia do ponto (tile $0E), e as virgulas dos textos usam o tile das aspas, que recebe
 * a virgula original (guardada da VRAM antes de ser trocada; nada da ROM fica no codigo). */
#define TILE_VIRGULA 0x0Cu
#define TILE_PONTO 0x0Eu
#define CRC_VIRGULA 0x52E07F82u
#define CRC_PONTO 0x05957DB7u
#define CRC_ASPAS 0xCC7AB08Au
static uint8_t g_virgula[16];
static int g_tem_virgula;

_Static_assert(sizeof k_orig / sizeof k_orig[0] == PTBR_N_GLIFOS, "k_orig e textos_ptbr.py (ACENTOS) fora de sincronia");

/* revisao: o glifo novo de cada simbolo, pelo indice de k_orig (montado e conferido no ptbr_rom) */
static uint8_t g_idx[PTBR_N_GLIFOS];
static int monta_idx(void) {
    unsigned k, j;
    for (k = 0; k < PTBR_N_GLIFOS; k++) {
        for (j = 0; j < PTBR_N_GLIFOS && k_ptbr_glifo[j].tile != k_orig[k].tile; j++) {}
        if (j == PTBR_N_GLIFOS) return 0;   /* tile sem glifo: listas fora de sincronia */
        g_idx[k] = (uint8_t)j;
    }
    return g_idx_ok = 1;
}

static void escreve(JSV10_2Ppu *p, unsigned base, unsigned tile, const uint8_t *g) {
    unsigned i;
    for (i = 0; i < 16u; i++) {
        const unsigned b = base + tile * 16u + i;
        if (p->vram[b] == g[i]) continue;
        if (p->ps2_gs) p->ps2_gs->antes_vram(p->ps2_gs_ctx, p, (uint16_t)b);
        p->vram[b] = g[i];
        p->vram_known[b] = 1u;
    }
}
static void troca(JSV10_2Ppu *p, unsigned base, unsigned k) {
    escreve(p, base, k_orig[k].tile, k_ptbr_glifo[g_idx[k]].g);
}

/* "LAPS" do canto da corrida: nao vem da tabela de textos (sai de um mapa de tiles comprimido),
 * mas usa a mesma fonte na BG3. A cada quadro o mapa da BG3 e varrido; onde houver L A P S com o
 * mesmo atributo e as duas colunas da esquerda vazias, vira VOLTAS (o numero fica onde estava). */
static void troca_laps(JSV10_2Ppu *p) {
    static const uint8_t laps[4] = {0x2C, 0x21, 0x30, 0x33};                 /* L A P S */
    static const uint8_t voltas[6] = {0x36, 0x2F, 0x2C, 0x34, 0x21, 0x33};   /* V O L T A S */
    const unsigned sc = p->registers[0x09];
    const unsigned base = (sc & 0xFCu) << 9, telas = 1u + (sc & 1u) + ((sc >> 1) & 1u) + ((sc & 3u) == 3u);
    const unsigned chr = ((unsigned)p->registers[0x0C] & 0x0Fu) << 13;
    unsigned t, y, x, j;
    /* revisao: so com a BG3 de texto (modo 0 ou 1) e a fonte do jogo na base de caracteres dela */
    if ((p->registers[0x05] & 7u) > 1u || crc16b(p->vram + ((chr + 0x21u * 16u) & 0xFFFFu)) != CRC_GLIFO_A) return;
    for (t = 0; t < telas; t++) {
        uint8_t *tela = p->vram + ((base + t * 2048u) & 0xFFFFu);   /* 32x32 palavras contiguas */
        if ((uint8_t *)tela + 2048 > p->vram + 0x10000u) break;
        for (y = 0; y < 32u; y++)
            for (x = 2; x <= 28u; x++) {
                uint8_t *w = tela + 2u * (y * 32u + x);
                const uint8_t at = w[1];   /* atributo (paleta, prioridade) do L */
                if (w[0] != laps[0] || (at & 0xC3u)) continue;   /* tile < 256 e sem espelhamento */
                for (j = 1; j < 4u && w[2u * j] == laps[j] && w[2u * j + 1u] == at; j++) {}
                if (j < 4u || w[-4] || (w[-3] & 3u) || w[-2] || (w[-1] & 3u)) continue;   /* 2 colunas vazias */
                for (j = 0; j < 6u; j++) {
                    uint8_t *d = w + 2u * j - 4;
                    const unsigned b = (unsigned)(d - p->vram);
                    if (d[0] != voltas[j]) {
                        if (p->ps2_gs) p->ps2_gs->antes_vram(p->ps2_gs_ctx, p, (uint16_t)b);
                        d[0] = voltas[j]; p->vram_known[b] = 1u;
                    }
                    if (d[1] != at) {
                        if (p->ps2_gs) p->ps2_gs->antes_vram(p->ps2_gs_ctx, p, (uint16_t)(b + 1u));
                        d[1] = at; p->vram_known[b + 1u] = 1u;
                    }
                }
            }
    }
}

/* v4n: a pausa da corrida ("GIVE UP?" / "YES NO", pedido do Guilherme): tambem sai de um mapa de
 * tiles na BG3, com a fonte do jogo (A = 0x21, ? = 0x1F, codigo = letra - 0x20). Medido no PC:
 * "GIVE UP?" na linha y, colunas x..x+7; "YES" na linha y+2 a partir de x+1 e "NO" a partir de x+5;
 * a opcao escolhida pisca (o jogo apaga e reescreve os tiles dela). Vira "DESISTE?", "SIM" e "NAO"
 * (com o A de til, o '*' da fonte, ptbr/textos_ptbr.py). NAO tem uma letra a mais: a coluna x+7 da
 * linha de baixo; quando o jogo apaga o "NO" (piscando), ela e apagada junto. */
static void poe(JSV10_2Ppu *p, uint8_t *d, uint8_t tile, uint8_t at) {
    const unsigned b = (unsigned)(d - p->vram);
    if (d[0] != tile) {
        if (p->ps2_gs) p->ps2_gs->antes_vram(p->ps2_gs_ctx, p, (uint16_t)b);
        d[0] = tile; p->vram_known[b] = 1u;
    }
    if (d[1] != at) {
        if (p->ps2_gs) p->ps2_gs->antes_vram(p->ps2_gs_ctx, p, (uint16_t)(b + 1u));
        d[1] = at; p->vram_known[b + 1u] = 1u;
    }
}
static int tem(const uint8_t *w, const uint8_t *s, unsigned n, uint8_t at) {
    unsigned j;
    for (j = 0; j < n; j++) if (w[2u * j] != s[j] || w[2u * j + 1u] != at) return 0;
    return 1;
}
static void troca_pausa(JSV10_2Ppu *p) {
    static const uint8_t give[8] = {0x27, 0x29, 0x36, 0x25, 0x00, 0x35, 0x30, 0x1F};   /* GIVE UP? */
    static const uint8_t desiste[8] = {0x24, 0x25, 0x33, 0x29, 0x33, 0x34, 0x25, 0x1F}; /* DESISTE? */
    static const uint8_t yes[3] = {0x39, 0x25, 0x33}, sim[3] = {0x33, 0x29, 0x2D};     /* YES, SIM */
    static const uint8_t no[2] = {0x2E, 0x2F}, nao[3] = {0x2E, 0x0A, 0x2F};            /* NO, NAO (A de til) */
    const unsigned sc = p->registers[0x09];
    const unsigned base = (sc & 0xFCu) << 9, telas = 1u + (sc & 1u) + ((sc >> 1) & 1u) + ((sc & 3u) == 3u);
    const unsigned chr = ((unsigned)p->registers[0x0C] & 0x0Fu) << 13;
    unsigned t, y, x;
    /* como no troca_laps: so com a BG3 de texto (modo 0 ou 1) e a fonte do jogo na base dela */
    if ((p->registers[0x05] & 7u) > 1u || crc16b(p->vram + ((chr + 0x21u * 16u) & 0xFFFFu)) != CRC_GLIFO_A) return;
    for (t = 0; t < telas; t++) {
        uint8_t *tela = p->vram + ((base + t * 2048u) & 0xFFFFu);
        if ((uint8_t *)tela + 2048 > p->vram + 0x10000u) break;
        for (y = 0; y + 2u < 32u; y++)
            for (x = 0; x + 8u <= 32u; x++) {
                uint8_t *w = tela + 2u * (y * 32u + x), *b = w + 2u * 64u;   /* b: a linha y+2 */
                const uint8_t at = w[1];
                if ((at & 0xC3u) || (w[0] != give[0] && w[0] != desiste[0])) continue;
                if (!tem(w, give, 8, at) && !tem(w, desiste, 8, at)) continue;
                {   unsigned j; for (j = 0; j < 8u; j++) poe(p, w + 2u * j, desiste[j], at); }
                if (tem(b + 2u, yes, 3, at)) { unsigned j; for (j = 0; j < 3u; j++) poe(p, b + 2u * (1u + j), sim[j], at); }
                if (tem(b + 10u, no, 2, at) && (b[14] == 0x00 || (b[14] == 0x2F && b[15] == at))) {   /* revisao: o O so se for o nosso */
                    unsigned j; for (j = 0; j < 3u; j++) poe(p, b + 2u * (5u + j), nao[j], at);
                } else if (b[10] == 0x00 && b[12] == 0x00 && b[14] == 0x2F && b[15] == at) {
                    poe(p, b + 14u, 0x00, at);   /* o jogo apagou o NO (piscando): o O do NAO sai junto */
                }
            }
    }
}

/* v4n: os textos que saem de mapas de tiles (LAPS, a pausa). Tambem chamado na primeira linha
 * desenhada (quadro.c): o jogo reescreve as opcoes da pausa na VRAM a cada NMI, que vem depois do
 * comeco do js_quadro_roda; trocar so ali deixava "YES" e "NOO" na tela. */
void ptbr_mapas(JSV10_2Ppu *p) {
    if (!g_idx_ok) return;
    troca_laps(p);
    troca_pausa(p);
}

/* revisao (custo): a cada quadro, 16 bases. O "A" passa antes por uma conta barata (soma dos 16
 * bytes = 1551); o CRC so roda se ela bater. Num simbolo ja trocado (o glifo novo inteiro esta la)
 * nao se calcula CRC. */
#define SOMA_GLIFO_A 1551u
void ptbr_glifos(JSV10_2Ppu *p) {
    unsigned base, k, i, soma;
    if (!g_idx_ok) return;
    ptbr_mapas(p);
    for (base = 0; base < 0x10000u; base += 0x1000u) {
        const uint8_t *a = p->vram + base + 0x21u * 16u;
        for (soma = 0, i = 0; i < 16u; i++) soma += a[i];
        if (soma != SOMA_GLIFO_A || crc16b(a) != CRC_GLIFO_A) continue;
        for (k = 0; k < PTBR_N_GLIFOS; k++) {
            const uint8_t *v = p->vram + base + k_orig[k].tile * 16u;
            if (!memcmp(v, k_ptbr_glifo[g_idx[k]].g, 16u)) continue;
            if (crc16b(v) == k_orig[k].crc) troca(p, base, k);
        }
        {   /* virgula e ponto (a ordem importa: a virgula e guardada antes de virar ponto) */
            const uint8_t *vg = p->vram + base + TILE_VIRGULA * 16u;
            const uint8_t *pt = p->vram + base + TILE_PONTO * 16u;
            const uint8_t *as = p->vram + base + PTBR_TILE_VIRGULA_TEXTO * 16u;
            const int virgula_original = memcmp(vg, pt, 16u) && crc16b(vg) == CRC_VIRGULA;
            if (virgula_original && !g_tem_virgula) { memcpy(g_virgula, vg, 16u); g_tem_virgula = 1; }
            if (g_tem_virgula && memcmp(as, g_virgula, 16u) && crc16b(as) == CRC_ASPAS)
                escreve(p, base, PTBR_TILE_VIRGULA_TEXTO, g_virgula);
            if (virgula_original && crc16b(pt) == CRC_PONTO) {
                uint8_t ponto[16];
                memcpy(ponto, pt, 16u);
                escreve(p, base, TILE_VIRGULA, ponto);
            }
        }
    }
}

/* Telas do port (ps2/tema_rnrr.c, kit 0.21): a fonte do jogo nas telas antes do jogo. Onde fica a fonte
 * pequena na VRAM (base em bytes) ou -1; o mesmo teste do ptbr_glifos (o "A" original). */
int ptbr_base_fonte(const uint8_t *vram) {
    unsigned base, i, soma;
    for (base = 0; base < 0x10000u; base += 0x1000u) {
        const uint8_t *a = vram + base + 0x21u * 16u;
        for (soma = 0, i = 0; i < 16u; i++) soma += a[i];
        if (soma == SOMA_GLIFO_A && crc16b(a) == CRC_GLIFO_A) return (int)base;
    }
    return -1;
}

/* O glifo 2bpp (16 bytes) que o port desenhou para a maiuscula acentuada 'letra' (Latin-1: Á À Â Ã É Ê
 * Í Ó Ô Õ Ú Ç), ou NULL se nao tem. */
const uint8_t *ptbr_glifo_letra(unsigned letra) {
    unsigned j;
    if (!letra) return NULL;
    for (j = 0; j < PTBR_N_GLIFOS; j++)
        if (k_ptbr_glifo[j].letra == letra) return k_ptbr_glifo[j].g;
    return NULL;
}
