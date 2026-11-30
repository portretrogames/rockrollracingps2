/*
 * brr_adpcm.h - conversor de amostras BRR (SNES) para o ADPCM do SPU2 (PS2).
 *
 * Codigo proprio (nao deriva do snes9x nem do snes9x-ps2).
 *
 * BRR: bloco de 9 bytes = 16 amostras (cabecalho: shift 7-4, filtro 3-2,
 *      loop bit 1, fim bit 0; nibbles com sinal, o alto primeiro).
 * ADPCM do SPU2: bloco de 16 bytes = 28 amostras (byte 0: filtro 7-4 e shift
 *      3-0; byte 1: flags; 14 bytes de nibbles, o BAIXO primeiro).
 *      Flags: bit 0 = fim do trecho (pula para o endereco de laco),
 *             bit 1 = repetir, bit 2 = inicio do laco.
 *
 * O codificador nao usa malloc, nem double, nem buffers grandes: a amostra BRR
 * e decodificada em fluxo, 28 amostras por vez.
 */
#ifndef BRR_ADPCM_H
#define BRR_ADPCM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BRR_ADPCM_LACO_NENHUM 0xFFFFFFFFu
/* limite padrao do laco desenrolado (usado quando max_amostras_laco == 0) */
#define BRR_ADPCM_LACO_MAX_PADRAO (28u * 256u)

typedef struct {
    uint32_t bytes;          /* bytes ADPCM gerados (multiplo de 16) */
    uint32_t amostras;       /* amostras ADPCM geradas (blocos * 28) */
    uint32_t laco_bloco;     /* indice do bloco do inicio do laco, ou 0xFFFFFFFF sem laco */
    uint8_t  tem_laco;
    uint8_t  laco_aproximado;/* 1 = o comprimento do laco nao fecha exato (arredondado) */
    uint16_t blocos_brr;     /* blocos BRR lidos */
} BrrAdpcmInfo;

/*
 * Converte a amostra BRR que comeca em aram[inicio] (enderecos de 16 bits, dao a
 * volta em 0xFFFF) para blocos ADPCM do SPU2.
 *   laco            : endereco de laco do diretorio de amostras (so vale se o
 *                     bloco final do BRR tem o bit loop ligado).
 *   saida/capacidade: buffer do chamador e seu tamanho em bytes.
 *   max_amostras_laco: limite do laco desenrolado (0 = padrao 28*256).
 *   info            : pode ser NULL.
 * Devolve 0 se ok; -1 capacidade pequena; -2 amostra sem bloco de fim em 64 KB;
 * -3 endereco de laco nao coincide com nenhum bloco da amostra.
 */
int brr_para_adpcm(const uint8_t aram[65536], uint16_t inicio, uint16_t laco,
                   uint8_t *saida, uint32_t capacidade,
                   uint32_t max_amostras_laco, BrrAdpcmInfo *info);

/*
 * Decodifica n_amostras exatamente como o SNES (mesma aritmetica do dsp_rapido.c),
 * seguindo o laco. Cada valor e clamp16(s)*2. Depois de um fim sem laco devolve 0.
 */
int brr_decodifica(const uint8_t aram[65536], uint16_t inicio, uint16_t laco,
                   int16_t *saida, uint32_t n_amostras);

/*
 * Decodifica n_blocos de ADPCM do SPU2 em sequencia (preditor continua entre
 * blocos, flags ignoradas, nao segue o laco). Gera n_blocos * 28 amostras.
 */
void adpcm_decodifica(const uint8_t *adpcm, uint32_t n_blocos, int16_t *saida);

#ifdef __cplusplus
}
#endif

#endif /* BRR_ADPCM_H */
