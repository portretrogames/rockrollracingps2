/* teste_reamostra.c - PC (v4l): confere o kit/snes/reamostra.c.
 * 1) em pedacos como no jogo (533/534 amostras) da o mesmo que tudo de uma vez;
 * 2) grava a saida de 48 kHz para comparar fora (testes/compara_pcm.py, Mesen).
 * Uso: gcc -O2 -Ikit/snes testes/teste_reamostra.c kit/snes/reamostra.c -o /tmp/teste_ream
 *      /tmp/teste_ream entrada32k.raw saida48k.raw */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "reamostra.h"
int main(int argc, char **argv) {
    FILE *f;
    long tam;
    int16_t *in, *o1, *o2;
    unsigned n, m1 = 0, m2, pos = 0, k = 0;
    Reamostra a, b;
    if (argc != 3) { fprintf(stderr, "uso: %s entrada32k.raw saida48k.raw\n", argv[0]); return 2; }
    f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    if (fseek(f, 0, SEEK_END) || (tam = ftell(f)) <= 0 || tam % 4 || fseek(f, 0, SEEK_SET)) {
        fprintf(stderr, "%s: tamanho invalido (precisa ser PCM estereo de 16 bits)\n", argv[1]); return 1;
    }
    n = (unsigned)(tam / 4);
    in = malloc((size_t)n * 4u); o1 = malloc(((size_t)n * 3u / 2u + 4u) * 4u); o2 = malloc(((size_t)n * 3u / 2u + 4u) * 4u);
    if (!in || !o1 || !o2 || fread(in, 4, n, f) != n) { fprintf(stderr, "leitura\n"); return 1; }
    fclose(f);
    ream_inicia(&a); ream_inicia(&b);
    while (pos < n) {   /* como no jogo: 533 ou 534 por passo */
        unsigned p = (k++ % 3u) ? 533u : 534u;
        if (p > n - pos) p = n - pos;
        m1 += ream_converte(&a, in + pos * 2u, p, o1 + m1 * 2u);
        pos += p;
    }
    m2 = ream_converte(&b, in, n, o2);
    if (m1 != m2 || memcmp(o1, o2, (size_t)m1 * 4u)) { fprintf(stderr, "ERRO: em pedacos difere de tudo de uma vez\n"); return 1; }
    f = fopen(argv[2], "wb");
    if (!f || fwrite(o1, 4, m1, f) != m1 || fclose(f)) { perror(argv[2]); return 1; }
    free(in); free(o1); free(o2);
    printf("%u amostras de 32 kHz -> %u de 48 kHz (em pedacos = tudo de uma vez)\n", n, m1);
    return 0;
}
