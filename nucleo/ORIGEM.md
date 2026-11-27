# nucleo/ — origem e mudanças do port

Cópia do `runtime/` da recompilação estática de Junior-Jones
(`github.com/Junior-Jones/Rock-N-Roll-Racing-SNES-Static-Recomp`, v1.0.0, commit `84fe9a7`,
licença zlib; o gerador do SPC700 usou o Snes9x/byuu como referência, veja
`v10_2_audio/SNES9X-LICENSE.txt`). Só ficaram os arquivos da versão V10.2 usada; os
`v06c`–`v09c`, `v10_1_machine.*` e `v10_1_apu.*` saíram. O código gerado
(`generated/current/v10_2`) continua em `referencia/` e não é copiado nem editado.

Toda mudança do port está marcada com `PS2:` no comentário. **Regra:** o jogo tem de ficar
igual à base. `testes/bench_pc.c` com 7.200 quadros sem botão (abertura, título e duas
corridas de demonstração) dá imagem `D53C3CC4` e som `6595B005`, os mesmos com
`BASE=1` (runtime original). Mude, compile e confira antes de qualquer commit.

## Mudanças (v1, 27/11/2026)

| Arquivo | Mudança | Por que |
|---|---|---|
| `v10_2_machine.c` | Som sincronizado só quando a linha muda (e nas portas $2140-$2143, como antes), não a cada acesso ao barramento. | O SPC700 roda igual em qualquer tamanho de pedaço; ~7 sincronizações por instrução viraram ~1 por linha. |
| `v10_2_machine.c` | `jsv10_2_salto`/`jsv10_2_salta`: o relógio pula de uma vez os passos de 2 ciclos-mestre que só contam (sem IRQ H/V, sem leitura automática dos controles, entre o início da linha e o próximo evento ou o desenho). `-DRNRR_SEM_SALTO` volta ao passo a passo. | ~180 mil chamadas do `tick2` por quadro. |
| `v10_2_machine.c` | `jsv10_2_plano`: tabela de 4.096 posições (chave do contexto → plano) antes da busca binária nas 24.835 entradas. | ~15 idas à RAM por instrução no EE. |
| `v10_2_machine.c`, `v10_2_audio/sc_static_apu.cpp`, `v10_2_audio/dsp/project_static_dsp.c` | Hashes de conferência (eventos, sincronizações, portas, passos do DSP, PCM) só com `-DRNRR_CONFERIR`. | ~17 mil por quadro, com contas de 64 bits; ninguém lê no jogo. |
| `v10_2_audio/sc_static_apu.cpp` | Conferência do relógio do som (divisão de 64 bits) só com `-DRNRR_CONFERIR`. | `__udivdi3` por software no EE. |
| `v10_2_apu.cpp` | Estado do APU (`update_status`) só refeito quando há erro. | memset + ~20 campos a cada sincronização. |
| `v10_2_renderer.c` | Desenho por linha (`bg_linha`, `escolhe`): cada camada uma vez por linha em vetores de prioridade e cor, janelas por linha, brilho por tabela, máscaras no lugar de divisões, sub-tela só calculada quando a mistura de cores a usa. Mosaico, offset-por-bloco (modos 2/4/6) e modo 7 seguem o cálculo antigo ponto a ponto. `-DRNRR_PPU_ANTIGA` volta ao desenho da base. | O `screenpx` buscava mapa e bloco de novo a cada ponto, duas vezes com a sub-tela. |
| `perfil.h`, `perfil.c` + ganchos | `-DRNRR_PERFIL`: tempo por parte (desenho, som, DSP, busca do plano, corpo, relógio), em ciclos do EE (registrador Count) ou ns no PC. | Medir no console. |
