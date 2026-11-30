#ifndef RNRR_SOM_SPU2_PS2_H
#define RNRR_SOM_SPU2_PS2_H
/* v4a: vozes do SNES no SPU2 (veja som_spu2.c). */
int som_spu2_liga(void);    /* depois do audsrv iniciado; 0 = ok */
/* a cada passo do jogo, depois do som do passo ir para o audsrv; nao_aceitas = amostras do passo
   que o audsrv nao aceitou */
void som_spu2_passo(unsigned nao_aceitas);
void som_spu2_para(void);   /* silencia as vozes (pausa, fim) */
#endif
