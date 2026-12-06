#ifndef RNRR_SOM_SPU2_PS2_H
#define RNRR_SOM_SPU2_PS2_H
/* v4a: vozes do SNES no SPU2 (veja som_spu2.c). */
int som_spu2_liga(void);    /* depois do audsrv iniciado; 0 = ok */
/* a cada passo do jogo, depois do som do passo ir para o audsrv; nao_aceitas = amostras do passo
   que o audsrv nao aceitou */
void som_spu2_passo(unsigned nao_aceitas);
void som_spu2_para(void);   /* silencia as vozes (pausa, fim) */
void som_spu2_captura(int capturando);   /* kit 0.21: 1 = vozes so no EE (captura do tema), 0 = volta */
/* v4e: devolvidos pelo IOP no envio de eventos: blocos em silencio por falta de som desde a partida
   (log da bancada) e o nivel real do anel do audsrv (amostras), com som_spu2_fila_nova = 1 quando
   chegou um nivel novo (o ritmo do EE se acerta por ele e zera a marca) */
extern unsigned som_spu2_faltas, som_spu2_fila;
extern int som_spu2_fila_nova;
#endif
