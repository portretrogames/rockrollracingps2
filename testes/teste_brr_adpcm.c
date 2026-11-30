/*
 * teste_brr_adpcm.c - teste no PC do conversor BRR -> ADPCM do SPU2.
 * gcc -std=c99 -O2 -Wall -Wextra -o /tmp/teste_brr testes/teste_brr_adpcm.c \
 *     nucleo/v10_2_audio/spu2/brr_adpcm.c -lm
 * Imprime uma linha por teste; termina com "TUDO CERTO" (codigo 0) ou "FALHOU" (codigo 1).
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../nucleo/v10_2_audio/spu2/brr_adpcm.h"

static int falhas = 0;
static uint8_t aram[65536];
static uint8_t aram2[65536];

static void confere(int cond, const char *msg) {
    if (!cond) {
        printf("    FALHA: %s\n", msg);
        falhas++;
    }
}

/* ------------------------------------------------------------------ */
/* Codificador BRR so para o teste (formula copiada da descricao do DSP) */
/* ------------------------------------------------------------------ */
typedef struct { int32_t p1, p2; } TdEstado;

static int32_t td_clamp(int32_t x) { return x > 32767 ? 32767 : (x < -32768 ? -32768 : x); }

/* f = 0, 4, 8 ou 12 (bits 3-2 do cabecalho) */
static int32_t td_pred(int f, int32_t p1, int32_t p2) {
    switch (f) {
        case 0: return 0;
        case 4: return p1 + ((-p1) >> 4);
        case 8: return p1 * 2 + ((-(p1 * 2 + p1)) >> 5) - p2 + (p2 >> 4);
        default: return p1 * 2 + ((-(p1 + p1 * 4 + p1 * 8)) >> 6) - p2 + ((p2 * 2 + p2) >> 4);
    }
}

/* decodifica um bloco (cabecalho + 16 nibbles) atualizando o estado */
static void td_bloco(TdEstado *st, uint8_t hdr, const uint8_t nib[16], int16_t out[16]) {
    int shift = hdr >> 4, f = hdr & 0x0c, i;
    for (i = 0; i < 16; i++) {
        int32_t n = nib[i] >= 8 ? nib[i] - 16 : nib[i];
        int32_t s = (n * (1 << shift)) >> 1;
        if (shift >= 13) s = s < 0 ? -0x800 : 0;
        s += td_pred(f, st->p1, st->p2);
        out[i] = (int16_t)(td_clamp(s) * 2);
        st->p2 = st->p1;
        st->p1 = out[i] >> 1;
    }
}

/* escolhe filtro/shift/nibbles (busca gulosa por amostra, forca bruta) */
static void td_codifica(TdEstado *st, const int16_t alvo[16], int forcado,
                        uint8_t *hdr, uint8_t nib[16], int16_t out[16]) {
    int64_t melhor = -1;
    int f, sh, i, n;
    for (f = 0; f < 4; f++) {
        if (forcado >= 0 && f != forcado) continue;
        for (sh = 0; sh <= 12; sh++) {
            int32_t p1 = st->p1, p2 = st->p2;
            int64_t err = 0;
            uint8_t tn[16];
            for (i = 0; i < 16; i++) {
                int32_t pred = td_pred(f * 4, p1, p2);
                int64_t be = -1;
                int bn = 0;
                int16_t bo = 0;
                for (n = -8; n < 8; n++) {
                    int32_t s = ((n * (1 << sh)) >> 1) + pred;
                    int16_t o = (int16_t)(td_clamp(s) * 2);
                    int64_t e = (int64_t)alvo[i] - o;
                    e *= e;
                    if (be < 0 || e < be) { be = e; bn = n; bo = o; }
                }
                tn[i] = (uint8_t)(bn & 15);
                err += be;
                p2 = p1;
                p1 = bo >> 1;
            }
            if (melhor < 0 || err < melhor) {
                melhor = err;
                *hdr = (uint8_t)((sh << 4) | (f * 4));
                memcpy(nib, tn, 16);
            }
        }
    }
    td_bloco(st, *hdr, nib, out);
}

typedef struct { int filtro; int cru; uint8_t bytes[9]; } Spec;

/* gera nb blocos BRR em dst e a reconstrucao em recon (nb*16 amostras) */
static void build_brr(uint8_t *dst, int nb, const int16_t *alvo, const Spec *esp,
                      int laco, int16_t *recon) {
    TdEstado st = { 0, 0 };
    int b, i;
    for (b = 0; b < nb; b++) {
        uint8_t hdr = 0, nib[16];
        if (esp && esp[b].cru) {
            hdr = esp[b].bytes[0];
            for (i = 0; i < 8; i++) {
                nib[2 * i] = esp[b].bytes[1 + i] >> 4;
                nib[2 * i + 1] = esp[b].bytes[1 + i] & 15;
            }
            td_bloco(&st, hdr, nib, recon + b * 16);
        } else {
            td_codifica(&st, alvo + b * 16, esp ? esp[b].filtro : -1, &hdr, nib, recon + b * 16);
        }
        dst[b * 9] = hdr;
        for (i = 0; i < 8; i++) dst[b * 9 + 1 + i] = (uint8_t)((nib[2 * i] << 4) | nib[2 * i + 1]);
    }
    dst[(nb - 1) * 9] |= laco ? 0x03 : 0x01;
}

static void colocar(uint8_t *mem, uint16_t addr, const uint8_t *d, int n) {
    int k;
    for (k = 0; k < n; k++) mem[(uint16_t)(addr + k)] = d[k];
}

static void seno(int16_t *v, int n, double amp, double periodo) {
    int i;
    for (i = 0; i < n; i++) v[i] = (int16_t)lround(amp * sin(6.283185307179586 * i / periodo));
}

/* ------------------------------------------------------------------ */
/* Conferencia de um caso                                               */
/* ------------------------------------------------------------------ */
static uint8_t adpcm[16384], ext[65536];
static int16_t refv[16384], decv[16384];

static double snr_db(const int16_t *ref, const int16_t *dec, uint32_t n) {
    double sig = 0, ruido = 0;
    uint32_t i;
    for (i = 0; i < n; i++) {
        double r = ref[i], d = (double)ref[i] - dec[i];
        sig += r * r;
        ruido += d * d;
    }
    if (ruido == 0) return 99.0;
    if (sig == 0) return 0.0;
    return 10.0 * log10(sig / ruido);
}

typedef struct {
    const char *nome;
    uint16_t inicio, laco;
    int nb_brr;
    int tem_laco;
    uint32_t I;     /* amostras antes do laco */
    uint32_t Lt;    /* comprimento esperado do laco desenrolado */
    const int16_t *recon;
} Caso;

static void roda_caso(const Caso *c) {
    BrrAdpcmInfo info;
    uint32_t nb, b, i, lb = 0, P = 0, ncmp;
    int rc, falhas_antes = falhas;
    double snr1, snr2 = 0;
    memset(&info, 0, sizeof info);
    rc = brr_para_adpcm(aram, c->inicio, c->laco, adpcm, sizeof adpcm, 28u * 256u, &info);
    if (rc != 0) { printf("[%s] rc=%d\n", c->nome, rc); confere(0, "brr_para_adpcm falhou"); return; }
    nb = info.bytes / 16u;
    confere(info.bytes % 16u == 0, "bytes nao e multiplo de 16");
    confere(info.amostras == nb * 28u, "amostras != blocos*28");
    confere(info.blocos_brr == c->nb_brr, "blocos_brr errado");
    confere(info.tem_laco == c->tem_laco, "tem_laco errado");
    confere(info.laco_aproximado == 0, "laco_aproximado inesperado");
    if (c->tem_laco) {
        P = (c->I + 27u) / 28u * 28u;
        lb = P / 28u;
        confere(info.laco_bloco == lb, "laco_bloco errado");
        confere(info.amostras == P + c->Lt, "comprimento total do laco errado");
    } else {
        confere(info.laco_bloco == 0xFFFFFFFFu, "laco_bloco deveria ser 0xFFFFFFFF");
        confere(nb == ((uint32_t)c->nb_brr * 16u + 27u) / 28u, "numero de blocos sem laco errado");
    }
    /* flags */
    for (b = 0; b < nb; b++) {
        uint8_t esp = 0;
        if (c->tem_laco) {
            if (b == lb) esp |= 0x04;
            if (b == nb - 1) esp |= 0x03;
        } else if (b == nb - 1) {
            esp |= 0x01;
        }
        if (adpcm[b * 16 + 1] != esp) {
            printf("    bloco %u: flags 0x%02X, esperado 0x%02X\n", b, adpcm[b * 16 + 1], esp);
            confere(0, "flags do bloco ADPCM erradas");
        }
        confere((adpcm[b * 16] >> 4) <= 4 && (adpcm[b * 16] & 15) <= 12, "filtro/shift fora da faixa");
    }
    /* brr_decodifica confere com a reconstrucao do codificador de teste (1a passada) */
    brr_decodifica(aram, c->inicio, c->laco, refv, nb * 28u);
    ncmp = (uint32_t)c->nb_brr * 16u;
    if (ncmp > nb * 28u) ncmp = nb * 28u;
    for (i = 0; i < ncmp; i++) {
        if (refv[i] != c->recon[i]) {
            printf("    amostra %u: brr_decodifica=%d, codificador de teste=%d\n", i, refv[i], c->recon[i]);
            confere(0, "brr_decodifica difere da reconstrucao do teste");
            break;
        }
    }
    /* SNR linear */
    adpcm_decodifica(adpcm, nb, decv);
    snr1 = snr_db(refv, decv, nb * 28u);
    confere(snr1 >= 30.0, "SNR linear < 30 dB");
    if (!c->tem_laco) {
        printf("[%s] blocos ADPCM=%u amostras=%u SNR=%.1f dB\n", c->nome, nb, nb * 28u, snr1);
    } else {
        /* desenrola o laco do ADPCM 3 vezes (o preditor continua, como no SPU2) */
        uint32_t nl = nb - lb, v, nt;
        int ps, pr, maxpasso = 0;
        memcpy(ext, adpcm, nb * 16u);
        for (v = 0; v < 3; v++) memcpy(ext + (nb + v * nl) * 16u, adpcm + lb * 16u, nl * 16u);
        nt = nb + 3u * nl;
        adpcm_decodifica(ext, nt, decv);
        brr_decodifica(aram, c->inicio, c->laco, refv, nt * 28u);
        snr2 = snr_db(refv, decv, nt * 28u);
        confere(snr2 >= 30.0, "SNR com 3 voltas do laco < 30 dB");
        i = nb * 28u;
        ps = abs((int)decv[i] - (int)decv[i - 1]);
        pr = abs((int)refv[i] - (int)refv[i - 1]);
        for (i = lb * 28u + 1u; i < nb * 28u; i++) {
            int d = abs((int)refv[i] - (int)refv[i - 1]);
            if (d > maxpasso) maxpasso = d;
        }
        printf("[%s] blocos ADPCM=%u laco_bloco=%u amostras=%u SNR=%.1f dB, 3 voltas=%.1f dB\n",
               c->nome, nb, lb, nb * 28u, snr1, snr2);
        printf("    salto no fecho do laco: ADPCM=%d, BRR=%d (maior passo normal do laco no BRR=%d)\n",
               ps, pr, maxpasso);
    }
    if (falhas == falhas_antes) printf("    OK\n");
}

int main(void) {
    static int16_t alvo[1024], recon_a[1024], recon_b[1024], recon_c[1024], recon_d[1024],
                   recon_e[1024], recon_f[1024];
    static uint8_t brr[1024 * 9];
    Spec esp[64];
    Caso c;
    BrrAdpcmInfo info;
    int i, rc;

    memset(aram, 0, sizeof aram);

    /* (a) senoide sem laco, 40 blocos */
    seno(alvo, 40 * 16, 8000, 64);
    build_brr(brr, 40, alvo, NULL, 0, recon_a);
    colocar(aram, 0x0200, brr, 40 * 9);
    c = (Caso){ "a: senoide sem laco", 0x0200, 0x0200, 40, 0, 0, 0, recon_a };
    roda_caso(&c);

    /* (b) laco de 32 amostras (2 blocos), introducao de 48 (3 blocos) */
    seno(alvo, 5 * 16, 12000, 32);
    for (i = 0; i < 5; i++) { esp[i].filtro = (i == 3) ? 0 : -1; esp[i].cru = 0; }
    build_brr(brr, 5, alvo, esp, 1, recon_b);
    colocar(aram, 0x1000, brr, 5 * 9);
    c = (Caso){ "b: laco L=32, intro I=48", 0x1000, 0x1000 + 27, 5, 1, 48, 224, recon_b };
    roda_caso(&c);

    /* (c) laco de 16 amostras (1 bloco), sem introducao */
    seno(alvo, 16, 12000, 16);
    esp[0].filtro = 0; esp[0].cru = 0;
    build_brr(brr, 1, alvo, esp, 1, recon_c);
    colocar(aram, 0x2000, brr, 9);
    c = (Caso){ "c: laco L=16, sem intro", 0x2000, 0x2000, 1, 1, 0, 112, recon_c };
    roda_caso(&c);

    /* (d) laco de 48 amostras (3 blocos) que precisa desenrolar (lcm = 336), intro de 16 */
    seno(alvo, 4 * 16, 12000, 48);
    for (i = 0; i < 4; i++) { esp[i].filtro = (i == 1) ? 0 : -1; esp[i].cru = 0; }
    build_brr(brr, 4, alvo, esp, 1, recon_d);
    colocar(aram, 0x3000, brr, 4 * 9);
    c = (Caso){ "d: laco L=48 desenrolado, I=16", 0x3000, 0x3000 + 9, 4, 1, 16, 336, recon_d };
    roda_caso(&c);

    /* (e) todos os filtros 0..3 e blocos com shift >= 13 */
    seno(alvo, 14 * 16, 9000, 40);
    for (i = 0; i < 14; i++) { esp[i].filtro = i & 3; esp[i].cru = 0; }
    esp[8].cru = 1;
    { static const uint8_t r[9] = { 0xD0, 0x80, 0x08, 0x80, 0x00, 0x88, 0x08, 0x08, 0x80 };
      memcpy(esp[8].bytes, r, 9); }
    esp[9].cru = 1;
    { static const uint8_t r[9] = { 0xF0, 0x00, 0x88, 0x80, 0x00, 0x08, 0x80, 0x88, 0x00 };
      memcpy(esp[9].bytes, r, 9); }
    build_brr(brr, 14, alvo, esp, 0, recon_e);
    colocar(aram, 0x4000, brr, 14 * 9);
    c = (Caso){ "e: filtros 0..3 e shift>=13", 0x4000, 0x4000, 14, 0, 0, 0, recon_e };
    roda_caso(&c);

    /* (f) amostra que da a volta em 0xFFFF da ARAM, sem laco */
    seno(alvo, 10 * 16, 8000, 64);
    build_brr(brr, 10, alvo, NULL, 0, recon_f);
    colocar(aram, 0xFFF0, brr, 10 * 9);
    c = (Caso){ "f: volta em 0xFFFF", 0xFFF0, 0, 10, 0, 0, 0, recon_f };
    roda_caso(&c);

    /* (g) laco aproximado: limite pequeno (100) com L=48 */
    memset(&info, 0, sizeof info);
    rc = brr_para_adpcm(aram, 0x3000, 0x3000 + 9, adpcm, sizeof adpcm, 100, &info);
    printf("[g: limite 100, L=48] rc=%d laco_aproximado=%u amostras=%u laco_bloco=%u\n",
           rc, info.laco_aproximado, info.amostras, info.laco_bloco);
    confere(rc == 0, "rc != 0");
    confere(info.laco_aproximado == 1, "laco_aproximado deveria ser 1");
    if (rc == 0) {
        uint32_t lt = info.amostras - info.laco_bloco * 28u;
        confere(lt >= 28u && lt <= 100u && lt % 28u == 0u, "comprimento do laco aproximado invalido");
        confere(adpcm[info.bytes - 16 + 1] == 0x03, "ultimo bloco deveria ter fim+repetir");
    }
    /* limite menor que o laco (L=48 > 28) */
    memset(&info, 0, sizeof info);
    rc = brr_para_adpcm(aram, 0x3000, 0x3000 + 9, adpcm, sizeof adpcm, 28, &info);
    printf("[g2: limite 28, L=48] rc=%d laco_aproximado=%u amostras=%u\n", rc, info.laco_aproximado, info.amostras);
    confere(rc == 0 && info.laco_aproximado == 1 && info.amostras - info.laco_bloco * 28u == 28u,
            "laco de 28 amostras esperado");

    /* (h) erros */
    rc = brr_para_adpcm(aram, 0x0200, 0x0200, adpcm, 16, 0, &info);
    printf("[h1: capacidade pequena] rc=%d\n", rc);
    confere(rc == -1, "esperado -1");
    memset(aram2, 0, sizeof aram2);
    rc = brr_para_adpcm(aram2, 0x8000, 0x8000, adpcm, sizeof adpcm, 0, &info);
    printf("[h2: sem bloco de fim] rc=%d\n", rc);
    confere(rc == -2, "esperado -2");
    aram2[0x100] = 0x03; /* bloco final com loop, mas o laco aponta para fora da amostra */
    rc = brr_para_adpcm(aram2, 0x100, 0x500, adpcm, sizeof adpcm, 0, &info);
    printf("[h3: laco fora da amostra] rc=%d\n", rc);
    confere(rc == -3, "esperado -3");

    if (falhas == 0) {
        printf("TUDO CERTO\n");
        return 0;
    }
    printf("FALHOU (%d conferencias)\n", falhas);
    return 1;
}
