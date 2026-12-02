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

## Mudanças (v2, 27/11/2026)

| Arquivo | Mudança | Por que |
|---|---|---|
| `v10_2_machine.c` | `jsv10_2_avanco_direto`: leitura/escrita de ROM e WRAM e ciclo interno com o relógio avançado de uma vez quando o salto cobre o acesso. | ~6 acessos por instrução, cada um com 2 avanços. |
| `v10_2_machine.c` | `jsv10_2_prefetch_direto`: os bytes da instrução (na ROM) buscados de uma vez quando não há NMI/DMA pendente e o salto cobre a soma. | Cada byte passava pelo caminho inteiro de leitura. |
| `v10_2_machine.c` + `indice_corpos.h` + `testes/gerar_indice_corpos.py` | Índice único chave → corpo gerado (modelo + parâmetros), montado na compilação dos blocos da base (`build/gerado/indice_corpos.c`); o cache do plano guarda o corpo e `jsv10_2_executa_corpo` faz as mesmas checagens do `js_v10_2_scpu_step`. `-DRNRR_SEM_INDICE` volta ao despacho da base. | Switch de 81 blocos + busca binária em cada bloco. |
| `v10_2_machine.c` | Salto do relógio também com IRQ H/V ligada (para antes do `htimer` ou fora da linha `vtimer`), durante o refresh da DRAM e durante a leitura automática dos controles. | Na corrida o jogo liga a IRQ H/V: ~35 mil passos lentos por quadro. |
| `v10_2_machine.c` | Som sincronizado uma vez por quadro (início do VBlank), não toda linha. `-DRNRR_SOM_POR_LINHA` volta ao da v1. | Cada troca entre 65816, SPC700/DSP e desenho esvazia o cache de instruções do EE. |
| `v10_2_audio/smp/core.cpp` + `testes/gerar_smp_por_opcode.py` | SPC700 por opcode (101 casos, `build/gerado/smp_por_opcode.inc`) montado dos próprios corpos por endereço (o script confere que cada opcode tem um corpo só). `-DRNRR_SMP_POR_PC` volta ao da base. | 1.629 corpos espalhados em ~290 KB. |
| `v10_2_audio/sc_static_apu.cpp` | `sc_static_sdsp_advance` chama `js_dsp_v10_33_step_phase` direto. | Chamado a cada ciclo do SPC700. |
| `v10_2_ppu.c/.h`, `v10_2_renderer.c` | Sprites decodificados guardados enquanto a OAM (`ps2_versao_oam`) e o `$2101` não mudam; janelas por faixa uma vez por linha; camadas por grupos de 8 pontos (as 8 cores do grupo de uma vez); lista de camadas e cor de fundo por linha. | O desenho era ~metade das instruções na corrida. |

## Mudanças (v3, a partir de 27/11/2026: núcleo menos exato, decisão do usuário)

| Arquivo | Mudança | Por que |
|---|---|---|
| `v10_2_ppu.h`, `v10_2_renderer.c`, `v10_2_machine.c` | `ps2_sem_desenho`: com 1, o quadro em andamento não desenha as linhas nem publica a imagem (`ps2/jogo.c` liga quando o quadro não vai para a tela; `-DRNRR_DESENHA_1_EM_2` no bench pula os ímpares). Com 0 (padrão) tudo igual à base. As flags de `$213E` (sprites demais na linha) ficam as do último quadro desenhado. | v3a: corrida 183 → 165 ms no PS2 com 1 em 2; CRC do som igual (o jogo não depende do desenho). |
| `v10_2_machine.c/.h` | **Modo rápido do 65816** (`jsv10_2_rapido_*`, padrão; `-DRNRR_EXATO` ou `-DRNRR_CONFERIR` desligam): acessos a ROM/WRAM direto na memória, só somando o tempo (`ps2_devido`); ciclos internos somados no fim (esperado − acessos); o relógio é pago antes de qualquer acesso a registrador, antes do caminho exato e quando a dívida passaria de um evento (`ps2_limite`, calculado pelo `jsv10_2_salto`); várias instruções seguidas por passo (até 256, para no quadro pronto ou em interrupção); ciclos da busca dos bytes guardados no cache do plano. Fica no caminho exato: código fora da ROM, DMA pendente, parada pendente. | v3b: corrida no PS2 165 → **113 ms** (com 1 em 2). Mesmos CRCs de imagem e som da base em 2400 e 7200 quadros (o tempo só muda de lugar dentro da instrução, e nenhum evento cai no meio). |
| `v10_2_audio/sc_static_apu.cpp`, `dsp/project_static_dsp.c/.h` | **DSP atrasado** (padrão; `-DRNRR_DSP_EXATO` ou `-DRNRR_CONFERIR` voltam ao ciclo a ciclo): o avanço do DSP só soma; o DSP anda de uma vez antes de o SPC700 ler/escrever um registrador do DSP e no fim de cada sincronização. `js_dsp_v10_33_step_32`: as 32 fases de uma amostra em sequência (cópia do switch). Leituras/escritas da ARAM pelo SPC700 no meio do trecho podem ficar fora de ordem com as do DSP. | v3c: corrida no PS2 113 → **101 ms** (com 1 em 2). CRC do som igual nos 7200 quadros do teste. |
| `v10_2_machine.c` + `testes/gerar_encadeado.py` | **Instruções geradas e encadeadas** (`-DRNRR_ENCADEADO`, desligado por padrão): cada contexto vira uma função C com o corpo do modelo e os parâmetros como constantes (`build/gerado/encadeado.inc`, 25 MB, fora do git), que devolve o índice do sucessor; o antes/depois de cada instrução é o mesmo do modo rápido (`enc_antes`/`enc_depois`). | v3d: mesmos CRCs; no PC −20% de instruções, mas no PS2 101 → 100 ms e o ELF vai a 18 MB: o custo não estava no despacho. Fica como o começo do gerador da reescrita em C. |

## Modo quadro (v3e, 27/11/2026: etapa 2 da reescrita em C)

| Arquivo | O que é | Por que |
|---|---|---|
| `quadro.c/.h` (Claude) | O jogo roda instrução por instrução (os mesmos corpos e provas da base) sem relógio por acesso: o tempo é estimado pelo plano de cada instrução e só os eventos do quadro (desenho e HDMA de cada linha, IRQ por V, VBlank/NMI/controles, fim do quadro) fazem o resto andar. O som sincroniza pelo relógio virtual em cada acesso às portas $2140-$2143 e no VBlank. O laço de espera do quadro (80:BD06) pula para o próximo evento quando a fila de som está vazia. Registradores de CPU ($4200-$421F), porta da WRAM e multiplicação/divisão próprios. Ligado por `-DRNRR_QUADRO` (o port usa por padrão; `EXATO=1` no `compilar_port_ps2.sh` volta ao exato). | Corrida no PS2 (1 em 2): 100 → **60 ms** (com o perfil; desenho 18,7, som 23,4, 65816 18,1). Imagem igual à do exato nas telas paradas; a demonstração da corrida diverge na posição dos carros (tempo aproximado). |
| `quadro_dma.c/.h` (Copilot) | DMA geral e HDMA (direto, indireto, repetir) sem relógio, com teste `testes/teste_quadro_dma.c`. | O DMA do núcleo antigo é preso ao agendador. |

### Correções do modo quadro após a revisão (27/11/2026)

Revisão do Codex + Antigravity (13 achados) e depois do ChatGPT + Gemini (4 achados). CRCs de imagem e som iguais aos de antes nos 2400 quadros (3BC0F1DB / D1C6861A): o jogo não passa por nenhum desses casos, então as mudanças valem para a exatidão, não para o que aparece.

- **Corrigido:**
  - **DMA/HDMA, lado A:** não alcança $2100-$21FF nem $4000-$43FF nos bancos de sistema.
  - **DMA $2180 ↔ WRAM:** não funciona (de A para B não faz nada; de B para A grava $FF).
  - **HDMA:** contador de linhas de 8 bits (`$80` = 128 linhas).
  - **Modo emulação:** a IRQ/NMI empilha P com B=0.
  - **Linhas:** cada linha 0..224 é desenhada (a 0 não aparece) e só depois roda o HDMA dela.
  - **Linha de IRQ:** fica de pé até ler `$4211`, ou até `$4200` desligar o temporizador.
  - **Temporizador:** modos H, V e HV, disparando só quando o contador cruza o alvo, com várias IRQs por quadro. Conferido antes de cada escrita em $4200/$4207-$420A. A escrita refaz o prazo do laço. Na virada do quadro o cursor volta a 0.
  - **Fim do quadro:** em laço.
  - **`$4201`:** guardado (`$4213`/latch).
  - **Valores do power-on:** `$4202`, `$4204/5`, H/VTIME.
  - **Cache do plano:** 16K posições; a corrida no PC caiu de 0,869 para 0,809 ms.
- **Descartado:**
  - **DMA geral de uma vez,** sem se dividir em pedaços: aproximação de propósito. O jogo só faz DMA em VBlank ou com a tela desligada.
  - **Progressão da leitura automática dos controles:** o jogo lê $4218/$421A depois do VBlank, já prontos.
  - **Bits de barramento aberto em $4210-$4212:** o jogo testa só os bits definidos.
  - **"$4211 não zera a linha de IRQ":** já zerava (`q_le_io`).

## DSP rápido (v3f, 27/11/2026)

| Arquivo | Mudança | Por que |
|---|---|---|
| `v10_2_audio/dsp/project_static_dsp.c` | `DSP_RAPIDO` (padrão; `-DRNRR_DSP_EXATO` ou `-DRNRR_CONFERIR` voltam): leituras/escritas da ARAM direto (o `smp.cpp` marca os 64 KB como conhecidos no power-on, então a máscara nunca muda o resultado), sem os contadores de leitura e o registro do último registrador; o `% 12` da interpolação vira subtração (posição < 19); o `% período` do envelope vira máscara de 2^k mais `% 3`/`% 5` constantes (conferido nos 30720 valores do contador). | DSP no PS2 14,6 → 7,2 ms por quadro na corrida; total 60 → 50 ms. Som com o mesmo CRC (modo quadro 2400: D1C6861A; exato 7200: 6595B005). |

Revisão (Antigravity + Codex), todos descartados:
- **"O eco marca bytes como desconhecidos no começo":** é só a contabilidade da prova. O DSP de verdade usa o que está na ARAM, como o modo rápido, e o CRC do som é igual em 7200 quadros.
- **"ARAM nula":** os únicos chamadores (power-on e restauração do estado em `sc_static_apu.cpp`) passam os 64 KB alocados.
- **"Estado salvo com posição de interpolação fora da faixa":** o port não tem estados salvos. O estado só vem do próprio DSP, que limita a posição a 0x7FFF.
- **"Falta `#else`":** estilo.

## SPC700 rápido (v3f, 27/11/2026)

| Arquivo | Mudança | Por que |
|---|---|---|
| `v10_2_audio/smp/*`, `sc_static_apu.cpp` | `RNRR_SMP_RAPIDO` (padrão; `-DRNRR_SMP_EXATO`, `-DRNRR_DSP_EXATO` ou `-DRNRR_CONFERIR` voltam): cada ciclo só soma (`smp.ciclos`); os três temporizadores andam de uma vez (`Timer::avanca`, o mesmo que N `tick()`) antes de ler $FD-$FF, antes de escrever $F1/$FA-$FC e no fim de cada sincronização; o DSP anda pela diferença de `smp.ciclos` (sem a chamada por ciclo); leituras sem a máscara de ARAM conhecida (o reset marca tudo e, com o DSP rápido, nada desmarca); o opcode de cada endereço conferido pelo `sc_aot_prepare` uma vez e guardado (`aot_op`/`aot_ok`, a volta compara de novo com o byte lido). | SPC700 no PS2 8,7 → 5,3 ms por quadro na corrida; total 50,4 → 47,8 ms. Mesmos CRCs (modo quadro 2400 e exato 7200). |

Revisão (Antigravity + Codex; o Codex não achou nada):
- **Corrigido:** `Timer::avanca` em conta fechada, sem o laço por passo. Conferido contra `tick()` um a um em 4 milhões de estados aleatórios.
- **Corrigido:** a restauração de estado zera o atraso do DSP (`dsp_reinicia`).
- **Descartado:** "o cache do opcode pula conferências". O `sc_aot_prepare` só olha o endereço e o primeiro byte, e o único efeito dele é contar a instrução. O cache guardado pelo byte lido dá o mesmo resultado, até na faixa da IPL ROM.
- **Descartado:** "72 KB sobram no modo exato". Não muda o resultado.

## Desenho pelo GS (v3h, 27/11/2026)

| Arquivo | Mudança | Por que |
|---|---|---|
| `v10_2_ppu.h/.c` | `ps2_gs` (ganchos `linha`, `antes_vram`, `antes_cgram`, `fim_quadro`), `ps2_gs_ctx`, `ps2_gs_tambem_soft`. Antes de a VRAM ou a CGRAM mudar de valor, o PPU avisa (só com os ganchos ligados). | O desenho pelo GS (`gs/desenho_gs.c`) guarda as linhas em faixas e precisa desenhá-las antes de a VRAM ou a CGRAM mudar. |
| `v10_2_renderer.c` | Com ganchos, `render_scanline` entrega a linha ao gancho (e desenha também com `tambem_soft`). Exporta `desenha_linha_soft`, `obj_linha`, `prio_bg`, `prio_obj`, `bpp` (o mesmo código do desenhador). | O GS usa as mesmas prioridades e os mesmos OBJ por linha do desenhador. |
| `quadro.c` | No VBlank, chama `fim_quadro`; com o GS, não copia o framebuffer (ninguém o lê). | — |
| `gs/desenho_gs.c` (Claude) | Faixas de linhas com o mesmo estado; por faixa, tiles 8x8 com o Z = prioridade do SNES (distintas nos modos 0/1/3); OBJ por linha (como o desenhador); brilho por linha. O que o GS não faz (outros modos, janelas, mistura, mosaico, 16x16, hires) vai pelo desenhador de software, linha a linha. | Conferido no PC contra o desenhador (`-DRNRR_GS_PC`, rasterizador `gs/gs_pc.c`): 0 quadros diferentes em 7200. Na corrida: 1 faixa e ~2.800 tiles por quadro. |

## Modo quadro mais leve (v3i, 27/11/2026)

| Arquivo | Mudança | Por que |
|---|---|---|
| `v05c_static_cpu.c/.h`, `quadro.c` | `js_v05c_sem_guarda`: dentro do `js_quadro_roda` (e sem `RNRR_CONFERIR`), a conferência do sucessor de cada instrução é desligada. Um contexto que a base não conhece continua parando na busca do plano. Um conhecido roda o corpo feito para aquele PC e aquelas flags. Com `RNRR_CONFERIR` ela fica ligada, e os 2400 quadros dão o mesmo CRC (nunca dispara). | Calculava a chave e procurava numa lista a cada instrução. |
| `quadro.c` | Chave do contexto calculada em linha (conferida contra `js_cpu_context_key` com `RNRR_CONFERIR`). `js_stop_clear` uma vez por quadro. Cache de planos com 2 posições por entrada (a nova entra na 0 e a velha desce, só depois de achar o plano). | Corrida no PC de 0,74 para 0,70 ms. No console, a lógica da corrida caiu ~1-2 ms (~20-22 ms). |

Revisão: os dois revisores pediram para manter a conferência. Ficou ligada com `RNRR_CONFERIR` e restrita ao modo quadro. Sem conferência ela fica desligada, por decisão de projeto (v3, menos exato), pelo motivo acima. Corrigidos: o escopo da flag e a ordem do cache.

## DSP por amostra (v3j, 27/11/2026)

| Arquivo | Mudança | Por que |
|---|---|---|
| `v10_2_audio/dsp/dsp_rapido.c/.h` (API do Claude, `.equipe/tarefas/dsp_rapido.md`; conferido e ajustado pelo Claude) | O DSP calculado uma amostra por vez, voz por voz (uma função de voz chamada 8 vezes: cabe na cache de 16 KB do EE). Mesmas contas do `project_static_dsp.c`, na ordem do pipeline: vozes 1-7, eco e mistura, latches, KON/KOFF, contador e ruído, voz 0. Sem a contabilidade da prova. Leituras da ARAM só onde usadas, com o byte de dados do key-on lido no endereço antigo, como a referência. | DSP no PS2 de 7,2 para 4,8 ms por quadro (som de 13,0 para 8,9 ms). No console, a lógica da corrida caiu de ~20-22 para ~19-20 ms (~43 passos de jogo por segundo). |
| `v10_2_audio/sc_static_apu.cpp` | `RNRR_DSP_AMOSTRA` (padrão com o SPC700 rápido; `-DRNRR_DSP_FASES` volta ao de 32 fases). O DSP anda em amostras inteiras pela diferença de `smp.ciclos`; uma leitura ou escrita de registrador no meio de uma amostra vale para a amostra inteira (até 31 ciclos). | Som com as mesmas contas: as primeiras 860 amostras com som são idênticas, e o resto difere em trechos curtos (nota começando 1 amostra antes ou depois) que voltam a ser idênticos (`testes/compara_pcm.py`, `RNRR_PCM=` no bench). CRCs novos do som: modo quadro 2400 3EC5F1FE; exato 7200 24E29C18. A imagem não muda. |

Revisão (Antigravity + Codex):
- **Corrigidos:**
  - `BASE=1` incluía o `dsp_rapido.c`;
  - leituras da ARAM a cada amostra;
  - leitura de registrador do diagnóstico no DSP inativo;
  - aviso se o `RNRR_PCM` não abre.
- **Descartados:**
  - "escrita em $80-$FF": o `mmio_write` do SPC700 já a ignora;
  - "deslocamento de negativo": mesma conta da base (GCC faz o deslocamento aritmético);
  - "eco antes da voz 0": só muda se o buffer de eco cobrir os dados BRR da voz 0;
  - estados salvos: o port não tem;
  - macros e o `g_dsp` parado: estilo e memória.

## Lógica mais rápida, guiada por medida (v3k-v3n, 27/11/2026)

Medida antes de mudar: no console, corrida, só a lógica (`-DRNRR_SO_LOGICA` no bench), contadores do EE só no tempo do núcleo (`RNRR_CONTADORES`). Início: 21,9 ms por quadro, 4,60 M instruções do EE (IPC 0,71), 24 mil faltas de cache de instrução e 34 mil de dados por quadro. O tempo vai mais na quantidade de instruções do que na cache. `-O2` (20,9 ms) e `-Os` (22,0 ms) perdem para `-O3` (19,5 ms). Perfil por endereço do 65816 (`RNRR_PERFIL_PC`, agora também no modo quadro) e do SPC700 (`RNRR_PERFIL_SPC`, novo).

| Arquivo | Mudança | Por que / resultado |
|---|---|---|
| `v05c_static_cpu.c/.h`, `quadro.c` (v3k) | `js_mem_rapida`: no modo quadro, `js_bus_read8/write8` leem e escrevem a WRAM e a ROM direto, com as mesmas regras do `q_le`/`q_escreve` (barramento aberto incluído). O resto (I/O) vai pelo barramento de sempre. Ligado ao entrar em `js_quadro_roda` e desligado em toda saída; desligado com `RNRR_CONFERIR`. | Tira a chamada por ponteiro e duas funções por acesso. Console: 22,3 para 20,4 ms. |
| `quadro_rotinas.inc` (novo, v3l), `quadro.c` | Laços quentes do 65816 em C, na cabeça de cada laço: as 4 cópias de 80:C74F, a multiplicação de 80:9D94 e as duas esperas do eco do som (80:FC6F, 80:FC9E: a mesma leitura de $2140 pelo `q_le`, no mesmo vclock). Cada volta soma exatamente os ciclos que as instruções somariam (custo fixo do plano) e só roda se couber antes do próximo evento. A volta que cruzaria um evento vai pelas instruções. `-DRNRR_SEM_ROTINAS_C` desliga. `-DRNRR_CONFERE_ROTINAS` (PC) roda o C, desfaz, deixa as instruções originais rodarem e compara CPU, WRAM inteira, barramento aberto e vclock. | Instruções do 65816 interpretadas de 8.255 para 6.114 por quadro. Conferência: 116.935 voltas iguais, nenhuma diferente (7.200 quadros). A espera do som mexe no SPC700 e não dá para desfazer: conferida pelo CRC do som. Console: ~0,3 ms. |
| `v10_2_audio/smp/ocioso.cpp` (novo, v3m), `smp.cpp/.hpp` | O laço ocioso do driver de som (0457-046D com as chamadas 0580 e 05C8, ~65% das instruções do SPC700 na corrida) em C: as mesmas leituras pelo `mmio_read` (o T2OUT no 70º ciclo da volta), as mesmas escritas (pilha e $0344), os mesmos ciclos e o mesmo estado no fim. Só sem comando do 65816 nas portas, com o código esperado na ARAM e com a volta inteira antes do fim da sincronização. `-DRNRR_SEM_SMP_OCIOSO` desliga. | Instruções do SPC700 de 4.504 para 2.433 por quadro. Console: SPC700 de 4,15 para 3,14 ms. |
| `v10_2_audio/dsp/dsp_rapido.c` (v3m) | Voz com envelope 0: a saída é 0 sem a interpolação, e as somas da mistura são puladas. Com EVOL L, EVOL R e EFB em 0 (o jogo nunca liga o eco audível), o FIR não é calculado. O buffer de eco continua lido e escrito na ARAM. `-DRNRR_CONTA_DSP` (PC) conta os casos. | 46% das vozes-amostra com envelope 0 na corrida. Console: DSP de 5,2 para 4,2 ms. |
| `quadro.c` (v3n) | Tabela direta por banco para o código da ROM ($8000-$FFFF de 80, 81 e 92): uma entrada de 8 bytes por endereço (parâmetros, modelo com o contexto, ciclos), na ordem do código. Outro contexto, modelo ≥ 4096, ciclos ≥ 256 ou código fora da ROM vão pelo hash de antes. Perfil das partes do modo quadro com `RNRR_PERFIL` (plano, corpo, eventos). | A busca do plano custava ~124 ciclos por instrução (falta de cache no hash de ~390 KB): de 2,57 para 1,02 ms. Console: 19,5 para 17,2 ms. |
| `testes/bench_pc.c` | `RNRR_SO_LOGICA` (nenhum quadro desenhado); contadores do EE somados só no tempo do núcleo; `RNRR_PERFIL_SPC`; resumos de `RNRR_CONFERE_ROTINAS` e `RNRR_CONTA_DSP`. | Medir a lógica como o port (o desenho do port é pelo GS). |

CRCs iguais aos de antes em todas as mudanças: modo quadro 1 em 2, 2400 quadros imagem 76078022 e som 3EC5F1FE; 7200 quadros imagem 604125A0 e som A3403867; com `RNRR_CONFERIR`, som D1C6861A.

Resultado no console (bench, só a lógica, corrida): 21,9 para 17,2 ms por quadro. No port, A/B com os mesmos passos da corrida (cada linha do medidor são os mesmos 60 passos): lógica 21,4 para 18,6 ms, passo com desenho 30,9 para 27,9 ms, de 38,7 para 43,6 passos de jogo por segundo.

Revisão (Antigravity + Codex):
- **Corrigidos:**
  - MEMSEL lido antes do corpo: o custo agora é escolhido depois (um `STA $420D` vale na hora, como antes da v3n);
  - laço ocioso: as checagens baratas primeiro (tempo, pilha, portas), para no `sc_aot_fail`, não roda com rastreio ligado (`sc_static_apu_trace_ligado`), e o `RNRR_PERFIL_SPC` conta as voltas feitas em C;
  - tabela direta: sem segunda busca no hash fora da ROM, e falta de memória lembrada por banco;
  - `RNRR_CONFERE_ROTINAS` faz o bench sair com erro se algum laço diferir, e não compila junto com `RNRR_CONFERIR`;
  - saída única do estado do modo quadro (`q_sai_execucao`), memória rápida só com ROM;
  - espera do som não liga com custo 0.
- **Descartados:**
  - `mark_aram_known` na escrita de $0344: o `op_write` do SPC700 rápido também não chama;
  - liberar as tabelas no fim: a máquina vive o programa inteiro (4 bancos, 1 MB no PS2);
  - `calloc` dentro do quadro: uma vez por banco, nos primeiros quadros.

## Laço do quadro por bloco e perfil das partes (v3o, 27/11/2026)

| Arquivo | Mudança | Por que / resultado |
|---|---|---|
| `quadro.c`, `quadro_rotinas.inc` | Um teste só (`nmi_pendente \| irq_linha`) enquanto não há interrupção pendente, na mesma ordem de antes; chave do contexto sem desvios (bits 5 e 4 do P); PC primeiro na espera do quadro e nos laços em C. | Console (A/B, mesmas opções): 16,56 para 16,49 ms, dentro do ruído. O custo do laço não está nesses testes. |
| `perfil.h`, `quadro.c`, `testes/bench_pc.c` | Com `RNRR_PERFIL`: tempo dos laços em C e quanto do som roda dentro dos corpos, dos eventos e dos laços em C. | Console: som 7,47 ms, quase todo no VBlank (5,84 ms dentro dos eventos; os eventos sem o som são 0,28 ms). Corpos do 65816 sem o som: 5,34 ms (~256 ciclos do EE por instrução do SNES). |

CRCs iguais (2400 e 7200, `RNRR_CONFERIR`); laços em C conferidos: 18.494 iguais.

## Corpos do 65816 numa unidade só (v3p, 27/11/2026)

| Arquivo | Mudança | Por que / resultado |
|---|---|---|
| `corpos_unidade.c` (novo), `testes/fontes_nucleo.sh` | Os modelos de corpo (`js_v10_2_compact_templates.c` da base, sem editar) e as funções auxiliares (`v05c_static_cpu.c`) compilados juntos, para o GCC pôr em linha as 3 a 5 chamadas de cada instrução (endereço, leitura ou escrita, operação, conferência do sucessor). Mesmo código. `-DRNRR_SEM_UNIDADE` no OPT volta aos dois separados. | Os modelos mais usados são espalhados (os 25 primeiros são 57% das execuções, nenhum passa de 5%; `-DRNRR_PERFIL_MODELO` no bench do PC), então um caminho rápido por modelo ganharia pouco. Console (A/B, mesma árvore): 16,50 para 15,61 ms. Testado e descartado: o laço do quadro na mesma unidade (15,18 para 15,67 ms, pior). |
| `quadro_rotinas.inc`, `quadro.c`, `testes/bench_pc.c` | Revisão do v3o: o `switch` dos laços em C é a única lista dos PCs; o perfil dos laços só mede quando um laço roda; as linhas de som por origem contam as chamadas. `RNRR_PERFIL_MODELO` (PC): execuções por modelo. | Corrida: 119 laços em C por quadro; 557 sincronizações do som dentro da espera em C. |

CRCs iguais (2400 e 7200, `RNRR_CONFERIR`); laços em C conferidos: 18.494 iguais.

Revisão do v3p (Antigravity + Codex), sem achado grave:
- **Corrigidos:** um `switch` só com os PCs dos laços em C (havia dois); o perfil conta o laço só quando ele roda; `g_perfil_modelo` definido no `perfil.c` (linka fora do bench); nota no `corpos_unidade.c` sobre nomes compartilhados; o `fontes_nucleo.sh` confere que tirou os 2 arquivos.
- **Descartado:** limite do índice do `g_perfil_modelo` (o modelo é `uint16_t`, sempre < 65536).

Port na corrida (mesmos passos, linhas 14 a 30 do medidor): 38,7 (antes de hoje), 43,6 (v3n), **57,2 passos de jogo por segundo** (v3p). No trecho mais longo (linhas 14 a 27): lógica 13,1 ms, passo com desenho 22,6 ms, 20 imagens a cada 60 passos (1 em 3): ~61 passos por segundo, a velocidade certa. Os trechos mais pesados (lógica ~18-19 ms) ainda ficam abaixo.

## Som: menos custo por instrução do SPC700 e por voz do DSP (v3q, 27/11/2026)

Medida (console, instruções do EE com `RNRR_PERFIL_INSTR`): as vozes do DSP fazem ~254 instruções por voz e amostra, a ~1 instrução por ciclo (o custo é de quantidade, não de cache); o SPC700 faz ~245 instruções do EE por instrução dele. O DSP por amostra divide em vozes 3,76 ms e eco com mistura 0,27 ms.

| Arquivo | Mudança | Resultado (console, A/B, mesmas opções) |
|---|---|---|
| `smp/core.cpp`, `smp/smp.hpp/.cpp`, `smp/ocioso.cpp`, `sc_static_apu.cpp` | Opcode conferido numa tabela só (`aot_val`: 0x100 \| opcode, uma leitura no lugar de duas); sem rastreio de instrução ligado (o normal), a instrução atual é marcada direto (`sc_pc_atual`, `sc_programa_iniciado`) sem chamar a função de rastreio em outro arquivo. | 15,85 para 15,24 ms. |
| `dsp/dsp_rapido.c` | Um só lugar chama a voz (laço das vozes 1..7, o meio da amostra, a voz 0 no fim, na mesma ordem), com a voz em linha: uma cópia só do código. | 15,24 para 15,11 ms. |
| — | Testados e desfeitos, sem ganho: o `op_step` do SPC700 em linha no `enter` (15,24 para 15,32); caminho curto para a voz muda e parada e divisibilidade por 3 e 5 sem divisão no contador do envelope (15,86 para 15,85). | |

`RNRR_PERFIL`: o DSP mostra a amostra inteira e o eco com a mistura. `RNRR_CONTA_DSP` (PC): decodificações BRR (11% das vozes-amostra) e vozes fora do repouso. CRCs iguais (2400 e 7200, `RNRR_CONFERIR`).

Revisão do v3q (Antigravity + Codex), sem defeito de execução:
- **Corrigidos:** as marcas da instrução atual viraram globais de verdade declaradas no `sc_static_apu.h` (`sc_pc_atual`, `sc_programa_iniciado`, `sc_rastreio_instrucao`; o rastreio usa as mesmas por referência) e a constante `SC_PROGRAMA_INICIO`, no lugar de ponteiros crus sem cabeçalho; `PERFIL_DSP_AMOSTRA` no lugar do nome que dizia "vozes"; o bench confere na compilação um nome por parte do perfil; `g_cd` declarado uma vez.
- **Esclarecido:** os CRCs desta lista são com os caminhos rápidos ligados (o padrão do port: SPC700 rápido, DSP por amostra), 2400 e 7200 quadros; o `RNRR_CONFERIR` desliga esses caminhos e serve para o resto.
- **Descartado por ora:** `noinline` no `meio_da_amostra` (os 15,11 ms medidos já são com ele em linha; sem medida que mostre problema).

## DSP em lote por voz (v3r, 27/11/2026)

| Arquivo | Mudança | Resultado (console, A/B) |
|---|---|---|
| `dsp/dsp_rapido.c/.h`, `sc_static_apu.cpp` | O estado global de cada amostra (latches, KON/KOFF, contador do envelope, ruído, DIR) virou `DsprGlobal`, avançado por uma função só (`avanca_global`), e a voz recebe esse estado, a saída da voz anterior (PMON) e onde somar a mistura e o eco. `dspr_amostras(n)`: com a escrita do eco desligada (FLG bit 5; o jogo nunca liga, conferido em 7.200 quadros) a ARAM e os registradores não mudam no lote, então o estado global de cada amostra é calculado antes e cada voz roda todas as amostras seguidas (voz 0, depois 1..7; a voz 1 usa a voz 0 da amostra anterior), com a mistura e o eco somados na ordem de antes e o eco rodando no fim, amostra por amostra. Com a escrita do eco ligada, ou `-DRNRR_DSP_SEM_LOTE`, amostra por amostra como antes. | 15,11 para 14,89 ms; DSP de 4,36 para 3,95 ms. PCM idêntico (CRC do som igual em 2400 e 7200). |
| — | Testado e desfeito: cópias locais dos registradores da voz, de ENVX/OUTX/ENDX e do estado da voz durante o lote (14,89 para 15,00 ms). | |

Revisão do v3r (Antigravity + Codex): equivalência do lote confirmada pelos dois (ordem dos `clamp16`, PMON, DIR, guarda do eco).
- **Corrigidos:** o estado global não é mais recalculado no laço do eco (copiado uma vez no fim); um vetor só de estados (`ctx`, com a cópia `pos0` para o DIR da amostra 0); os vetores do lote saíram da pilha (~3 KB) para o `DspRapido` (`lote`); `saida0_ultima` com valor inicial e guarda para `m` fora de 1..64; o NON virou `ruido_on`.
- Console depois das correções: 14,91 ms (igual, dentro do ruído). Port na corrida (A/B, mesmos passos): 58,0 passos por segundo nas linhas 14-30, 54,4 nas linhas 10-45.

## Picos da corrida: custo de cada sincronização CPU→SPC (v3s, 27/11/2026)

Nos picos da corrida (linhas 39-40, 46-47 e 51-52 do medidor) o 65816 manda dados ao SPC (80:FC4F) com espera de eco: ~2.100 sincronizações por quadro contra 1 nos quadros leves. O SPC700 não fica girando; o custo é o de cada sincronização.

| Arquivo | Mudança | Resultado (console, A/B) |
|---|---|---|
| `sc_static_apu.cpp` | `copy_error` sem `snprintf` (cópia direta, ou só zera a string quando não há erro). | junto com a linha de baixo: 14,91 para 14,04 ms; pior quadro 30,8 para 26,5 ms |
| `sc_audio_clock_profile.h` | `sc_audio_clock_advance` em 32 bits quando cabe (sem `__udivdi3`/`__umoddi3`, o R5900 não divide 64 bits), pela identidade 2^32 = 328125×13089 + 139171. Conferido contra a fórmula de 64 bits em 20 milhões de casos, 0 diferenças. | |
| `sc_static_apu.cpp` | `sync_impl` volta logo quando o relógio pedido é o atual (`master==g_master`): pula a segunda sincronização de delta zero em cada leitura da porta. | 14,04 para 13,83 ms; pior quadro 26,5 para 25,5 ms |

CRCs iguais: 2400 = 3EC5F1FE/76078022, 7200 = A3403867/604125A0, CONFERIR = D1C6861A.

Revisão do v3s (Antigravity + Codex), sem defeito de execução (3 achados BAIXA):
- **Corrigidos:** o retorno de delta zero do `sync_impl` fica fora do `-DRNRR_CONFERIR`, que volta a conferir o acumulador em toda sincronização; o comentário de `sc_audio_clock_div33` diz a pré-condição real (o chamador passa no máximo 5.140.062.460).
- **Descartado:** "o retorno de delta zero pode pular algum efeito do resto do `sync_impl`": com delta zero o laço não roda e o resto da fase não muda; está documentado no comentário.
- O `check.sh` esperava os CRCs de som da base, de antes da v3j (DSP por amostra, mudança registrada acima). Atualizado para 400 = 3F79536D e 7200 = 24E29C18, conferidos iguais na v3j, na v3r e na v3s.
- Port na corrida (A/B com a v3r, demonstração do jogo, linhas 36-62 do medidor): lógica dos picos 23,6/23,5/22,7/24,6 ms para 19,6/19,2/19,1/20,2 ms (linhas 40, 46, 47, 52); trechos leves ~0,4 ms menos (10,4-12 ms).

## Leitura da porta do som numa chamada só (v3t, 27/11/2026)

| Arquivo | Mudança | Resultado (console, A/B) |
|---|---|---|
| `quadro.c`, `quadro_rotinas.inc`, `v10_2_apu.cpp/.h`, `sc_static_apu.cpp/.h` | A leitura de $2140-$2143 (`q_le_b` e a espera do eco em C) era `js_v10_2_apu_sync` + `js_v10_2_apu_cpu_read`, cada um com as próprias guardas e uma `sync_impl` (a segunda de delta zero). Agora `q_le_porta_som` chama `js_v10_2_apu_sync_le`, que faz as guardas uma vez e `sc_static_apu_sync_le_porta`: `sync_impl`, o registro do encontro de delta zero, a leitura e o registro do evento da porta, na mesma ordem de antes. A espera do eco chama `q_le_porta_som` direto, sem decodificar o endereço (só roda nos bancos do sistema). Fora do caso comum (guarda falha) e com `-DRNRR_CONFERIR`, as duas chamadas de antes. | 13,82 para 13,39 ms; pior quadro 25,5 para 22,7 ms |

CRCs iguais: modo quadro 2400 som 3EC5F1FE (imagem 3BC0F1DB no PC), 7200 som A3403867 (imagem 43755A65 no PC, igual à v3s); `RNRR_CONFERIR` D1C6861A; `check.sh` 400 e 7200 iguais.

Revisão do v3t (Antigravity + Codex): Codex sem achado. Descartado (Gemini, BAIXA): "`last_master_clock` avança mesmo quando a sincronização falha"; o `js_v10_2_apu_sync` original também avança, então é o comportamento de antes.
Port na corrida (A/B com a v3s, demonstração, linhas 36-62): lógica dos picos 19,6/19,2/19,1/20,2 para 18,3/18,0/17,9/18,9 ms; nos trechos mais leves (linhas 56-61) 10,4 para 11,2 ms, provável efeito da disposição do código (a v3t não mexe nesse caminho).

## OBJ do desenho pelo GS direto no formato do GS (v3u, 28/11/2026)

Medida antes (callgrind no PC, `-DRNRR_GS_PC`, quadros de pico da corrida): fora do desenhador de software (que no bench desenha junto só para comparar) e do rasterizador do PC (no PS2 é o GS), o custo do desenho no EE é o dos OBJ: `obj_linha`, o laço de 256 pontos do `g_linha` (cor BGR555 e Z em duas tabelas) e outro laço de 256 pontos no `p_fim` (BGR555 para CT32). No port, um passo desenhado custava ~11,8 ms a mais que um só de lógica nos picos.

| Arquivo | Mudança | Resultado (port, A/B com a v3t) |
|---|---|---|
| `v10_2_renderer.c/ppu.h` | `objline` guarda a faixa de x com OBJ da linha; `js_v10_2_ppu_obj_linha_x` devolve essa faixa (o resto igual). | |
| `gs/desenho_gs.c/.h` | O OBJ de cada linha vai direto em CT32 com o Z no alfa (`G.obj`), só dentro da faixa com OBJ (a faixa da vez anterior é zerada antes); as cores das paletas de OBJ em CT32 (`pal32`) são refeitas quando a CGRAM muda (gancho `antes_cgram`) e a cada quadro; os Z usados saem prontos (`z_usados`). O alvo recebe `fim(obj, tem_obj, z_usados, brilho)`. | |
| `ps2/gs_ps2.c`, `gs/gs_pc.c` | `p_fim` copia as linhas prontas (`memcpy` de 1 KB); o rasterizador do PC volta o CT32 ao BGR555 (5 bits de cima de cada canal). | Passo desenhado na corrida 2,5-3,8 ms mais barato (pico da linha 52: 30,7 para 26,9 ms; linhas 46-47: 29,4 para 26,6); trechos leves com todos os passos desenhados a 15,5 ms (60 por 60). Lógica igual. |

Conferido no PC: modo quadro com o GS (`-DRNRR_QUADRO -DRNRR_GS_PC`), 7200 quadros, 0 diferentes do desenhador de software; CRCs do núcleo iguais (`check.sh`; modo quadro 7200 som A3403867, imagem 43755A65). O GS sem o modo quadro (`-DRNRR_GS_PC` só) não desenha nada (0 quadros) já antes desta versão.

Revisão do v3u (Antigravity + Codex): Codex sem achado. **Corrigido** (Gemini, BAIXA): a faixa de x no `objline` é somada em variáveis locais e gravada uma vez no fim (as globais ao lado das escritas em `pals`/`pris`, ponteiros de byte, eram relidas e regravadas a cada ponto). Conferido de novo: 7200 quadros, 0 diferentes; `check.sh` igual.

## Espera do eco do som de uma vez (v3v, 28/11/2026)

Nos picos da corrida o 65816 lê a porta 0 do som ~900 vezes por quadro na espera em C (80:FC6F/FC9E, `CPX $2140 / BNE`), e cada leitura passava pela sincronização inteira.

| Arquivo | Mudança | Resultado |
|---|---|---|
| `sc_static_apu.cpp/.h`, `v10_2_apu.cpp/.h`, `quadro_rotinas.inc` | `sc_static_apu_espera_porta` (por `js_v10_2_apu_espera`) faz as leituras da espera num laço só: em cada uma, o mesmo da `sync_impl` + leitura (SPC700 até o instante, os dois registros do encontro, a leitura e o registro do evento), parando ao ler o valor esperado ou no limite de voltas antes do evento. Os timers, o DSP e as amostras são acertados uma vez no fim (os três andam pela diferença de ciclos). Da 2ª leitura em diante o delta é sempre o da volta: o relógio do som anda por soma com vai-um, sem divisão. Só quando o relógio do agendador não está à frente; com `-DRNRR_CONFERIR`, falha do som ou fora disso, o laço de antes. | PC (callgrind, quadros 2340-2400 da corrida, só lógica): 290,9 para 279,4 milhões de instruções (-4%). Console: medir (PS2 desligado no dia). |

CRCs iguais: modo quadro 2400 som 3EC5F1FE (imagem 3BC0F1DB no PC), 7200 som A3403867 (imagem 43755A65); `RNRR_CONFERIR` D1C6861A; `check.sh` 400 e 7200 iguais.

Revisão do v3v (Antigravity + Codex), casos de borda que o jogo não alcança, todos corrigidos:
- (Gemini ALTA) `passo*15664` estourava 32 bits com passo >= 274.194: a guarda agora é `passo <= UINT32_MAX/15664`.
- (Gemini ALTA, Codex MÉDIA) um 1º salto maior que um bloco (131.072 ciclos do SPC700) mudava o resto da fase antes de desistir: o 1º salto é calculado numa cópia e, se não couber, a função devolve 0 sem mexer em nada (o chamador segue pela sincronização de sempre).
- (Codex MÉDIA) com a escrita do eco ligada, o DSP pode escrever em $F4-$F7 na ARAM antes da leitura: nesse caso timers e DSP andam a cada volta, logo depois do SPC700, como na `sync_impl` (conferido com `-DRNRR_DSP_FASES`, que passa sempre por esse ramo: som D1C6861A, igual ao `RNRR_CONFERIR`).
- (Gemini MÉDIA, Codex BAIXA) fila de amostras num lote muito longo: teto de 2^20 ciclos mestres por chamada.
- (Gemini BAIXA) multiplicação de 64 bits por volta virou soma.
- Descartado: "não acertar timers e DSP depois de uma falha": a `sync_impl` original também acerta antes de conferir a falha.
CRCs iguais depois das correções (2400, 7200, `check.sh`, `RNRR_CONFERIR`); PC 279,6 milhões de instruções nos picos.

2ª rodada da revisão do v3v:
- (Codex MÉDIA) **Corrigido:** mesmo com a escrita do eco desligada, o DSP lê a ARAM (amostras BRR, eco); acertado só no fim, ele poderia ler um byte que o SPC700 mudou numa volta depois. Agora timers e DSP andam a cada volta logo depois do SPC700, como na `sync_impl` (a ordem SPC700/DSP é a mesma de antes, sem exceção). Custo: PC 281,5 milhões de instruções nos picos (era 290,9 na v3t; 279,6 com o DSP só no fim).
- (Gemini MÉDIA) **Corrigido:** o 1º salto era calculado duas vezes; agora a conta da guarda é usada na 1ª volta. (A parte "divisão de 64 bits" não vale: é o caminho de 32 bits.)
- (Gemini BAIXA) **Corrigido:** o teto do lote só divide quando vale (`max*passo` antes).
CRCs iguais (2400, 7200, `check.sh`, `RNRR_CONFERIR`, `RNRR_DSP_FASES` D1C6861A).

## Sprites de cada linha por máscara e cores por tabela (v3w, 29/11/2026)

Depois da v3u, o que sobrava do desenho dos OBJ no EE era o `objline` (~4.500 instruções do PC por linha nos picos): os 128 objetos conferidos em toda linha (com cópia da estrutura), e a cor de cada ponto tirada bit a bit.

| Arquivo | Mudança | Resultado (PC, callgrind, quadros 2340-2400 com o GS) |
|---|---|---|
| `v10_2_renderer.c` | Quando os objetos decodificados mudam (o cache `objs_decodificados`, pela OAM e pelo $2101), `obj_mascaras` monta uma máscara de 128 bits por linha (objeto n na linha y se `((y+1-o.y)&255) < o.height` e o teste de x passa, os dois testes do laço original). O `objline` percorre só os bits da linha, na mesma ordem (first..127, 0..first-1; o próximo bit pelo de Bruijn, o R5900 não tem ctz) e com o mesmo limite de 32 (`range_over`, por uma variável local: o desenhador de software não zera a flag por linha). As 8 cores de um tile saem de uma tabela (cada byte do plano espalhado em 8 bytes, uma tabela para o espelhado); um tile sem ponto na linha não escreve nada. `-DRNRR_PPU_ANTIGA` mantém o `objline` de antes. | `objline` 60,4 para 17,5 milhões de instruções (-71%); `g_linha` (OBJ do desenho pelo GS) 72,4 para 29,5 (-59%). Console: medir. |

Conferido: teste sorteado (OAM, VRAM, $2101, `first`, flags já ligadas) do `objline` novo contra o da v3v, 960 mil linhas, 0 diferentes (37 mil com `range_over`, 168 mil com `time_over`, ~2.000 voltas com `first` != 0); GS no modo quadro 7200 quadros, 0 diferentes; CRCs iguais (modo quadro 2400/7200, `check.sh` 400/7200 — o desenhador de software usa o mesmo `objline`).

Revisão do v3w (Antigravity + Codex): Codex sem achado (conferiu as 128 ordens de começo, as 32 posições do de Bruijn e a virada 255/0 da máscara). Gemini, BAIXA: **aceitos** o tile vazio testado antes da tabela (`d == 0`) e uma tabela só de 2 KB (o espelhado lê os bytes na ordem contrária; a cache de dados do EE tem 8 KB); **descartado** "o `objline` duplicado sob `RNRR_PPU_ANTIGA`": aquela cópia é o código da base, mantido como referência, como o resto desse modo. Depois das mudanças: teste sorteado 960 mil linhas, 0 diferentes; GS 7200 quadros, 0 diferentes; CRCs iguais.

Testado e desfeito (29/11): emendar as fases das instruções de várias fases do SPC700 dentro do `op_step` (com as mesmas conferências do `enter`: tempo, falha, PC 0457). PC, quadros de pico: 281,57 contra 281,51 milhões de instruções, sem ganho: nos picos cada sincronização dá poucos ciclos ao SPC700, então a instrução para por falta de tempo, não pela volta ao `enter`. CRCs eram iguais.

## Medida no console da v3v e da v3w (29/11/2026) — v3v desfeita

- **Teste só lógica** (`-O3 -DRNRR_QUADRO -DRNRR_SO_LOGICA`, quadros 2100-2400, A/B v3u × v3w com a v3v): 13,651 ms nas duas, os quadros de pico iguais (média acumulada 12,7 → 13,7 ms nas duas). A v3v não ganhou no EE (no PC eram -3% de instruções): o custo das sincronizações que ela tirou pesava menos no console do que a conta do callgrind sugeria.
- **Port na corrida** (A/B com a v3u, demonstração): passo desenhado 1,4 a 3,0 ms mais barato (pico da linha 52: 26,9 → 24,6 ms; linha 47: 26,8 → 23,8; linha 40: 27,5 → 24,7; trechos leves 15,5 → 14,1 ms); lógica igual dentro do ruído. Pela conta do medidor, o pico da linha 52 vai de ~45 para ~47,6 passos por segundo.
- **v3v desfeita** (regra: mudança sem ganho medido sai): `sc_static_apu.cpp/.h`, `v10_2_apu.cpp/.h` e `quadro_rotinas.inc` voltaram ao da v3u (a v3w não mexe neles). CRCs iguais (2400, 7200, `check.sh`, `RNRR_CONFERIR`). A seção da v3v acima fica como registro do que foi tentado.

## Cores do HUD no PS2 (v3x, 29/11/2026)

O HUD da corrida (BG3, 2 bpp: "LAPS", contadores, moldura do minimapa) saía lilás no console desde o desenho pelo GS (já na v3p): o branco (`cgram[1]`) aparecia como `cgram[33]`. Causa: em `ps2/gs_ps2.c`, a tabela da posição de cada bloco 8x8 numa página PSMCT32 estava errada (`{0,1,4,5,8,9,12,13},...`); a do GS é `{0,1,4,5,16,17,20,21},{2,3,6,7,18,19,22,23},{8,9,12,13,24,25,28,29},{10,11,14,15,26,27,30,31}`. As duas só batem nos blocos 0-7 (paletas de 4 bpp: pista, carros, fundo, que saíam certos); as paletas de 2 bpp (blocos 8-39) e a de 8 bpp (40-43) eram lidas do lugar de outras. O teste do GS no PC (`gs/gs_pc.c`) não pegava: ele tira as cores direto da CGRAM, sem as CLUTs do GS.
Conferido no console (fotos da corrida contra o desenhador de software no PC, mesmo momento): HUD branco/cinza com as bolinhas verdes, como no original.

Tamanho: a imagem esticada na captura (e numa TV 16:9) é o ajuste TELA em 4:3 (a imagem ocupa a largura inteira do sinal e a TV 16:9 estica). Com TELA 16:9 (tela de ajustes, ou L2+R2 segurados + X no jogo) a imagem 4:3 fica no meio com faixas pretas: conferido no console (853 de 1280 pontos de largura na captura, 3/4 da largura de 4:3).

## Ritmo do jogo pelo som (v3y, 29/11/2026) — `ps2/main.c`

Medido no console (log da bancada com o relógio real entre as linhas, `REAL ... PASSOS/S`, e o envio do som, `SOM`): o laço principal arredondava cada volta para quadros inteiros da TV e perdia a fração, e não esperava quando estava adiantado (a troca de tela não para o EE desde a v3i). Na corrida chegava a **71 passos por segundo** (jogo 18% mais rápido que o SNES) e, com o buffer do audsrv cheio, o som do passo era jogado fora; nos trechos pesados faltava som. O envio do som custava só ~0,4 ms por passo.

- O ritmo agora vem do som: o nível (som entregue e ainda não tocado) é estimado no EE (cada amostra soma 1/32000 s, o relógio desconta o que passou) e acertado pelo `audsrv_queued()` uma vez por segundo. Acima de ~3 passos de som o jogo espera (`DelayThread`, sem RPC); abaixo, pula até 2 desenhos por imagem. O som nunca é descartado (sem lugar, `audsrv_wait_audio`). Sem som, o mesmo com 1/60,0988 s por passo.
- Tentativa descartada: consultar o `audsrv_queued()` a cada espera (0,5 ms) deixava o próprio audsrv sem tempo no IOP; o buffer ficava cheio e o jogo, esperando, caía a ~39 passos por segundo. A estimativa no EE vem do driver de som do snes9x-ps2 (MrSlopster), que faz o mesmo.
- Resultado no console (demonstração): nada acima de 60 (trechos leves 59,7-60,3); corrida em geral 50-58 passos por segundo; picos 33-43 (custo do núcleo, assunto à parte). O log da bancada (`RNRR_PERF_LOG`) ganhou `SOM`, `REAL`, `FILA`, `ESPERA` e `PULOS`.

Revisão do v3y (Antigravity + Codex), corrigido:
- (Gemini e Codex, ALTA) `audsrv_wait_audio()` espera sem prazo e travaria o jogo se o audsrv parasse: o envio agora é em pedaços de até 4 KB, espera lugar no máximo 100 ms e conta só os bytes que o `audsrv_play_audio()` aceitou (o ritmo soma o aceito, depois do envio).
- (Codex, MÉDIA) logo depois de faltar som, o leitor do audsrv passa o escritor e o `audsrv_queued()` lê o anel quase cheio (~12.276 bytes): eram as leituras de ~12.000 que faziam o laço esperar justo quando devia produzir. O acerto pelo `audsrv_queued()` saiu; a estimativa do EE fica sozinha (os relógios diferem em poucos bytes por hora).
- (Gemini, MÉDIA) limiares de pulo arredondados (pula 2 com menos de meio passo de som, não só com o buffer vazio); proteção de amostras negativas e de estouro na soma.
Console depois das correções (demonstração): corrida quase toda a 57-60 passos por segundo (antes 42-58, com trechos a 71), trechos leves 59,6-60,1, sem esperas falsas; picos 33-43 (custo do núcleo).

- v3y (2a rodada da revisao, aplicada): envia_som confere o prazo de 100 ms em toda volta, para quando o audsrv aceita menos de 4 bytes, espera 2 ms entre consultas; consumo do audsrv tomado como 31.968,75 amostras/s (9225 ticks por amostra, ps2/audsrv/src/upsamplers.c); depois de 10 passos seguidos sem som aceito o ritmo passa ao relogio do EE. Descartado agora: prazo dentro do RPC sincrono do audsrv (nao da para cortar uma chamada sincrona; o caminho e o envio assincrono como no snes9x-ps2, fica para o futuro) e deriva lenta da estimativa (o erro de 125 bytes/s foi tirado com o 9225; o que sobra e limitado pelo teto de 6 passos). Console: 59,6-60,4 passos/s no leve, corrida 53-60, picos 33-43, FILA nunca transborda.

## v3z — pilha ancorada nos dados globais (cache de dados do EE) — 29/11/2026
- Tentativa: a espera do eco do som (80:FC6F/80:FC9E) numa chamada só (`sc_static_apu_espera_eco`, o SPC700 correndo até escrever numa porta ou completar uma amostra do DSP). CRC de som e imagem iguais (PC e PS2) e 1.054 para 266 sincronizações por quadro no pico, mas **no port não ganhou nada** (picos 33/43 passos por segundo iguais): o custo por sincronização era pequeno sem o perfil. **Desfeita.**
- Achado no caminho: uma mudança de 440 bytes no código deixava a lógica de **13 para 21 ms** por passo no port. Contadores do EE (`-DRNRR_CONTADORES_PORT`, novo, só com `RNRR_PERF_LOG`): faltas de cache de dados de ~11 mil para ~100 mil por passo. Causa: os dados globais vêm logo depois do código e andavam em relação à pilha (topo da memória); em algumas posições caíam nas mesmas linhas do cache de dados (8 KB, 2 vias) que a pilha. Medido (posição do $sp em relação ao `_fbss`, módulo 4 KB): 224, 736, 1760 e 3808 bons; ~350 e 2784 ruins (2784: 62 mil faltas por passo até nos trechos leves).
- Correção (`ps2/main.c`): antes do laço do jogo um `alloca` deixa o $sp sempre a 736 (`RNRR_PILHA_REL`) do `_fbss`. Console: trechos leves 60 passos por segundo com lógica 11-13 ms, igual à v3y.
- Os picos que sobram (lógica 19-22 ms) têm 50 a 110 mil faltas de cache de dados por passo, contra 8-17 mil no resto: o próximo alvo é achar quais dados causam isso.
- Revisão: 1ª rodada — contadores do EE ligados antes de zerar e sem zerar depois (estouro do bit 31 gera exceção no console) → corrigido (zera a cada passo); campos só com o define; `#error` sem `RNRR_PERF_LOG`. Descartados: alinhar `.bss` em 4 KB no linker (futuro; a âncora resolve o caso do código), máscara de 64 bytes (16 já dá a posição exata). 2ª rodada: Codex nada; Gemini — fora do `step_game` (menu de pausa muito longo) o contador poderia estourar: só no build de diagnóstico, anotado; 8 bytes a mais no build de diagnóstico: medido igual ao normal (rel 736).

### v3z, parte 2 (30/11/2026) — de onde vêm as faltas de cache
- Perfil por parte em faltas de cache de dados (novo `-DRNRR_PERFIL_DCACHE`; no port com `-DRNRR_CONTADORES_PORT`): a maior parte das faltas é do corpo das instruções do 65816 (41-48 mil por quadro na corrida, no bench); o som e o DSP somam 5-9 mil.
- Pilha do passo do jogo na scratchpad do EE (16 KB, fora do cache; `ps2/main.c`, `rnrr_na_spr` em assembly; `-DRNRR_PILHA_NORMAL` volta). O núcleo usa ~2,1 KB; a marca no fim de baixo é conferida a cada passo. Console: corrida ~1 ms mais leve, ~20% menos faltas.
- Linkfile do port (`ps2/linkfile_rnrr.ld`, cópia do PS2SDK): dados, `.rodata` e `.bss` em fronteiras de 4 KB. Antes, mesmo com a pilha na scratchpad, mudar o código mexia nas faltas (menus de 15 para 36 mil por passo); agora o código pode mudar de tamanho sem mexer no cache de dados. A seção `.spad` é recusada (a scratchpad é toda da pilha).
- O que sobra: nos picos da corrida (locutor) as faltas de cache de **instruções** dobram (16-17 mil para ~31 mil por passo) e a lógica vai de 11-13 para 17-19 ms; nas transições de tela (título, entrada e saída da corrida) as de **dados** chegam a 80-100 mil (o jogo descomprimindo/copiando dados). Console (80 s): média 53,2 passos/s, trechos leves e a maior parte da corrida a 60.
- Revisão (2 rodadas): asm em escopo de arquivo sem `.pushsection` → corrigido; asm em linha frágil → virou função em assembly; marca da scratchpad com `volatile`, medida do topo, conferida a cada passo fora das medidas; `.spad` e `.spad.*` recusadas no linkfile; unidades do perfil. Descartados: `perf_step` só no log (não é: roda sempre); `total` sem `RNRR_CONTADORES` (o `perfil.h` já recusa); cópia do linkfile defasar do PS2SDK (anotado no `ps2/LEIA-ME.md`).

## v4a — o som do SNES nas vozes de hardware do SPU2 (30/11/2026)
Decisão do Guilherme: o EE fica com o jogo, o GS com a imagem e o SPU2 com o som. Desenho em `.equipe/propostas/som_spu2_decisao.md` (fora do git), revisado pela equipe antes.
- Medido antes (`-DRNRR_DIAG_SOM`, temporário): o driver do SPC700 só lê de volta do DSP o que ele mesmo escreveu, nunca ENVX/OUTX/ENDX; nunca usa eco, ruído nem PMON (demonstração). Locutor: anel BRR em 0x3900-0x3BFF reescrito enquanto toca.
- `nucleo/v10_2_audio/spu2/` (novo): `spu2_som.c` (eventos KON/KOFF/volume/pitch com tempo; cache das amostras; a amostra escrita há menos de ~2 quadros fica no EE) e `brr_adpcm.c` (BRR → ADPCM do SPU2, laço desenrolado em blocos de 28; código próprio, delegado à API e conferido: `testes/teste_brr_adpcm.c`, SNR 34-99 dB).
- `dsp_rapido.c` com `-DRNRR_SOM_SPU2`: as vozes no SPU2 só têm o envelope no EE (caminho curto no lote, sem BRR, gaussiana nem mistura); vozes mudas também pulam. Ruído/PMON/eco ligados ficam no EE.
- IOP: `ps2/audsrv/src/snes.c` dentro do nosso audsrv (único dono do libsd): vozes 16-23 do core 1, eventos aplicados por uma thread de 1 ms pela posição do fluxo PCM do audsrv (o mesmo relógio do ritmo do jogo). `ps2/som_spu2.c`: um RPC por passo. Volume do SPU2: 0x3fff = metade da amplitude (medido): ganho do SNES × 0x8000.
- Conferência: imagem igual (CRC 43755A65 em 7200 quadros, modo quadro). Som no PC (`testes/spu2_sim.c`, delegado, + `testes/compara_som.py`): energia por segundo dentro de 1 dB, diferença média 0,25 dB, correlação 0,81 (interpolação e tempo diferentes). Console: música do título no mesmo volume de antes (gravação da captura).
- Console (demonstração, 80 s): corrida com lógica 7-11 ms (era 11-13), picos da corrida 47-52 passos/s (eram 42-45), transições de tela 36-41 (eram 33-37). Média 54,7 passos/s.
- Revisão em 2 rodadas: corrigidos voz 0 no caminho curto (pos0), concorrência no IOP, KOFF+KON da mesma voz na mesma rajada, RAM do SPU2 cheia (a amostra nova fica no EE), NON/PMON/eco no EE, validação dos RPCs, vozes só depois do IOP confirmar (falha volta ao EE), parada na tela de erro. Descartados: ENVX diferente (o driver não lê), eventos das amostras não aceitas tocando logo (é o que se quer), anel cheio com writepos == readpos (o ritmo nunca enche o anel).
- `SOM_EXATO=1` no `compilar_port_ps2.sh` volta ao DSP inteiro no EE.

## v4b — voz do locutor sem a troca byte a byte (30/11/2026)
Estudo do Mega Man X Collection / Anniversary (PS2, Capcom; `PS2/Playstation 2/_ESTUDO/`): a Capcom não emula o processador de som; troca a rotina de som do jogo (gancho na rotina, não nas portas). Aplicado aqui no que mais pesava, medido antes.
- **Medida nova** (`nucleo/medida.h`, `-DRNRR_MEDE_PARTES` no OPT e no PS2_OPT, com `RNRR_PERF_LOG`): Count do EE só na entrada e na saída de cada parte; linhas `RNRR medida` no log. Console, demonstração (v4a): nos picos da corrida a rotina 80:FC4F (88 bytes da fala do locutor por passo, byte a byte com eco) custava **5,6-6,5 ms por passo**, dos quais ~4,5 ms de SPC700 dentro dela; o som inteiro ~3 ms por passo fora dos picos; desenho no EE por imagem: linhas 2,4-3,2 ms (OBJ da linha 1,3-1,65 + cópia 0,4-1,0), tiles 1,1-1,3, fim 1,0-2,1; nas transições de tela os tiles chegam a 9-12 ms (conversão na VRAM) e a carga 80:FA38 a 4-46 ms.
- Protocolo (lido nas listagens `build/mapa`, `build/mapa_som`): 80:FC4F manda `[$D9]` (ROM, ponteiro LoROM) pela porta 1 com contador na porta 0 (1..88); o driver (S_05C8) grava em `[$DB]` no anel 3900-3C17 (amostra BRR da voz 0), e no contador 0 faz a volta do anel, marca o bloco 3C0F e, no primeiro pedaço, toca a voz (S_04D6). 80:FC94 manda 88 zeros.
- `quadro_rotinas.inc` (`q_locutor`, cabeças 80:FC59 e 80:FC9B): o 1º byte vai pelo protocolo (o driver entra na recepção e fica parado na espera 05DA/05DC, sem ler o temporizador 2, como no SNES); do 2º ao 87º, com o driver conferido nessa espera, o C lê a ROM, anda o ponteiro do 65816 e põe o byte numa fila com o instante em que chegaria; o 88º vai pelo protocolo (o driver faz o fim). Cada volta custa 670 ciclos do relógio mestre (medido no PC: 58.868-63.283 por envio). Volta que cruzaria um evento espera por ele e o tempo esperado vale para a volta seguinte. `-DRNRR_LOCUTOR_PROTOCOLO` volta ao de antes.
- `sc_static_apu.cpp`: `sync_impl` aplica a fila: o SPC700 e o DSP andam até o instante de cada byte antes da escrita (o DSP é atrasado e lê o anel enquanto ele é escrito; aplicando tudo de uma vez ele lia bytes antes da hora).
- Tentativas descartadas no caminho (PC, medidas): (1) gravar os 87 bytes com o driver fora da recepção (diferente do SNES, onde ele fica na recepção sem ler o temporizador): o som diferia muito nos segundos com o locutor (correlação 0,27-0,38 por segundo); (2) gravar direto, sem a fila: a fala diferia (correlação < 0,9 em 26% das janelas de 100 ms).
- Conferência no PC (modo quadro, 7200 quadros): imagem **igual** (43755A65, também com o SPU2); notas da música com a mesma sequência e diferença média de 25 ciclos do SPC700 (< 1 amostra; uma nota em 1.070 adiantou um tique, 2,8 ms); som por janela de 100 ms: correlação >= 0,90 em 99,9% e >= 0,95 em 96,4% (com folga de ±12 ms). CRC de som do modo quadro: A3403867 → BA50956D (SPU2: 87E9D1F8). `check.sh` (núcleo exato) igual.
- Console (demonstração, A/B com a v4a): FC4F nos picos 5,6-6,5 → **1,7-1,9 ms por passo**; lógica nos picos 13,4-17,5 → 8,5-12,8 ms; passos por segundo nos picos 44-47 → **56-60**.
- Revisão do v4b (Gemini + Codex), corrigido: (ALTA) estado do atalho sobrevivia a reset/carga do retrato → "sessão" no lado do som (aberta na conferência, fechada no reset, na carga e em toda escrita do 65816 nas portas 0 e 1; sem sessão o byte não entra); (ALTA/MÉDIA) o adiantamento de 400 ciclos ficava aplicado quando a conferência falhava → tirado: o driver em 05D6/05D8 (gravação e INCW do byte anterior, sem desvio) já é aceito, com o ponteiro + 1; conferências alinhadas (Y = 0, último byte do anel, área de código); (MÉDIA) carga do retrato apagava a fila antes de validar → depois; retrato não é gravado com fila pendente (o port não usa retratos hoje); (BAIXA) guarda X + Y = 89, nome `MED_FIM_QUADRO`, medida que contava fora do núcleo e os eventos no subtotal das rotinas. Mesmos CRCs depois das correções (modo quadro BA50956D/43755A65; SPU2 87E9D1F8; CONFERIR D1C6861A; `check.sh` igual); console: picos 57-60 passos por segundo. Descartado (Codex, BAIXA): A e barramento aberto diferentes na saída do lote — a última volta sempre roda pelas instruções originais e o `LDA [$D9]` (ou o `STX`/`CPX $2140` no envio de zeros) sobrescreve os dois antes de qualquer leitura.
- 2ª rodada da revisão do v4b, corrigido: (Gemini, MÉDIA) estado do atalho zerado no começo de cada envio e sessão do som conferida antes de esperar um evento; (Gemini, MÉDIA) o primeiro byte da fila só depois de 05D6/05D8 terminarem (mínimo de 320 ciclos do relógio mestre, contra 670 de hoje); (Codex, MÉDIA) o INCW de 05D8 já terminado (`opcode_cycle` 0) não soma 1 ao ponteiro; (Gemini, BAIXA) ponteiro conferido antes de somar 1. Mesmos CRCs (BA50956D/43755A65, SPU2 87E9D1F8, `check.sh` igual); console igual (picos 57-60 passos por segundo).

## v4c — TESTE: jogo sem o processador de som (modelo Mega Man, 30/11/2026)
Pedido do Guilherme: testar o modelo das coletâneas do Mega Man (a Capcom não emula o processador de som). `-DRNRR_TESTE_SEM_SPC` (`nucleo/teste_sem_spc.inc`): as 5 rotinas do 65816 que tocam $2140-$2143 (F9F6 comando, FA38 carga, FC4F/FC94 locutor, FCAE) voltam na hora com a WRAM como se o driver tivesse respondido; o SPC700 e o DSP não rodam. **O jogo fica mudo**: só para medida, não é o port.
- PC (7200 quadros): roda inteiro, corridas normais (a posição dos carros na demonstração muda: o jogo não gasta mais o tempo das esperas do som).
- Console (demonstração, 80 s): corrida a **60 imagens por segundo** (passo desenhado 12,4-14 ms; com o som eram 30-55 imagens); passo só de lógica na corrida 5-8 ms. Sobram quedas só nas trocas de tela (lógica ~15 ms e desenho até 34 ms: conversão dos tiles).
- Conclusão medida: o que segura a corrida abaixo de 60 imagens é o som como está hoje: o SPC700 com o driver e os envelopes do DSP **mais** as esperas do 65816 pelas respostas dele (as duas coisas somem juntas neste teste e não foram separadas). O resto do 65816 e o desenho cabem nos 16,7 ms.
- Revisão (Gemini + Codex): corrigidos `#error` com `RNRR_CONFERIR`, X/Y de 8 bits no retorno da FC4F, pilha conferida até S+2 e a conclusão acima. Descartado: FA38 da primeira carga (fim $FFC0) reiniciando a fila de comandos, que nessa hora está vazia. Anotado como limite do teste: guarda recusada deixaria o jogo esperando o driver (não aconteceu).

## v4d — medida do som por parte; driver de som traduzido instrução por instrução: DESCARTADO (30/11/2026)
- Medida nova (`RNRR_MEDE_PARTES`, linha `RNRR medida som`): por passo, na corrida, o SPC700 (programa de som do jogo) custa 1,6-1,8 ms e o DSP 1,3-1,5 ms; nos picos com o locutor 2,3-2,5 ms cada; a entrega das amostras ~0,1 ms. O teste mudo (v4c) tira os dois e chega a 60 imagens/s.
- Perfil do SPC700 no PC (quadros 2100-2400): ~3.600 instruções interpretadas por quadro, quase todas da música (S_11DA, S_099B, S_0914, S_0CA6, S_1219, S_0B71); o laço de espera já é quase todo feito pelo `ocioso.cpp`.
- **Tentativa descartada:** gerador (`testes/gerar_som_c.py`, removido) que transformava as 1.597 instruções do driver em C, cada uma no seu endereço, com os operandos como constantes e o mesmo corpo do interpretador. Resultado **idêntico** (CRCs iguais em todos os testes; teste instrução por instrução: 6.388 casos, 0 diferentes; as instruções em fases C5/E5 precisaram seguir as fases do interpretador). Mas no console o SPC700 ficou em 1,8-2,5 ms por passo (antes 1,6-2,5) — e 3,4 ms antes de o laço ocioso voltar a funcionar com ele —, com 575 KB a mais de código (cache de instruções). **Sem ganho: desfeito.** Conclusão: o custo do SPC700 não está no despacho do interpretador; repete o que já se viu com os corpos por endereço da base (`RNRR_SMP_POR_PC`, mais lentos no EE).

## v4e — som atrasado e picotado: o anel do audsrv e o ritmo (30/11/2026) — `ps2/audsrv/src/audsrv.c`, `ps2/main.c`
Queixa do Guilherme (corrida jogada): som atrasado e lento, travadas. Medido no console com uma corrida jogada pela bancada (`rodar_port_ps2.sh` com a sequência de botões do menu até a largada):
- O `audsrv` original começava com o leitor meio anel à frente (~53 ms de silêncio na fila, fora da conta do ritmo) e o leitor nunca parava: quando faltava som (tela de carga), ele passava o escritor e tocava restos do anel; dali em diante o anel ficava quase cheio (~100 ms de atraso) e o jogo esperava lugar (entrega do som 2-3,8 ms por passo, imagens 45-58/s). Dependia de uma falta anterior: às vezes ruim, às vezes não (duas corridas iguais deram 2-3,8 ms e 0,45 ms).
- **Correção:** o anel começa vazio e, sem um bloco inteiro de som, o bloco sai em silêncio e o leitor espera (flag `vazio` para o caso writepos == readpos). O nível estimado pelo EE passa a ser o real; alvo do ritmo de 3 para 2 passos (~33 ms). Contagem de faltas no IOP (`audsrv_snes_faltas`, devolvida no RPC dos eventos; linha `RNRR faltas de som` no log da bancada).
- Resultado (duas corridas seguidas): entrega do som 0,44 ms estável, corrida quase toda a 60 imagens, jogo a 60 passos esperando o som, fila de 22-39 ms (antes até ~100 ms).
- As faltas que sobravam eram das telas que desenham devagar (abertura e título, desenhador de software: até 45 ms por imagem): 33-40 passos/s e 46-74 blocos em silêncio por segundo. **Ritmo:** com menos de 1 passo de som no anel, cada desenho seguido pula um a mais (até 6). Nessas telas: 47-59 passos/s e 3-24 faltas por segundo; a imagem delas fica com 8-9 quadros por segundo (o certo é desenhá-las pelo GS: próxima etapa). Menus: 30 → 37 imagens/s.
- Revisão do v4e (Gemini + Codex), corrigido: (ALTA) a flag `vazio` agora é limpa dentro do laço de cópia, a cada avanço do escritor (antes, com o anel cheio de uma vez, writepos == readpos lia como vazio); (MÉDIA) o leitor exige o bloco exato do SPU2 (`bloco_bytes` = tamanho do bloco) e não um mínimo fixo; (MÉDIA) o relógio de posição do SPU2 fica parado nos blocos em silêncio (`snes_bloco_comecou(..., tem_pcm)`), para as vozes do SPU2 não andarem sem o som do jogo; (MÉDIA) o ritmo do EE é reancorado no nível real do anel que vem no RPC dos eventos (`ritmo_acerta`), em vez de só estimar; (BAIXA) os pulos nas telas lentas crescem e decrescem aos poucos (contador `seguidos`, 1 a 6). Console (demonstração): corrida 59-60 passos/s, faltas quase sempre 0, entrega do som 0,4 ms; abertura e trocas de tela ainda com 8-54 faltas por segundo (desenho lento: próxima etapa).
- 2ª rodada da revisão do v4e, corrigido: (Gemini + Codex, ALTA) corrida entre o escritor e a thread de tocar: `writepos` e `vazio` agora são publicados juntos com as interrupções suspensas (a thread de tocar podia ler tudo entre os dois e o anel vazio virar "cheio"); (Gemini, MÉDIA) `audsrv_available` lê `writepos`/`readpos`/`vazio` juntos, e `audsrv_queued` usa o mesmo cálculo; (BAIXA) `tocando_pcm` começa em 0; o aviso de nível novo do anel é consumido mesmo com o som desligado; descendo das telas lentas, só pula enquanto falta som para o alvo. Descartados: (Codex, MÉDIA) vozes do SPU2 continuarem tocando numa falta de som — os eventos e o PCM vêm juntos do EE, então a posição parada só segura os eventos até o som voltar; calar as vozes abriria buracos maiores; (Codex, MÉDIA) `bloco_bytes` errado para outros formatos — o port só usa 32 kHz, 16 bits, estéreo (1.364 bytes por bloco). Console (demonstração, 95 s): corrida 59-60 passos/s, faltas quase sempre 0, entrega do som 0,43 ms; trocas de tela ainda com 7-55 faltas por segundo.

## v4f — varredura e telas de transição (01/12/2026) — `gs/desenho_gs.c`
Pedido do Guilherme: verificar tudo, varrer erros com as ferramentas novas e deixar o jogo o mais fluido possível.
- Varredura: bench do PC com ASan + UBSan (7.200 quadros da demonstração e 12.000 com uma corrida jogada por roteiro): nenhum erro de memória nem comportamento indefinido (fora o deslocamento de número negativo, que o gcc define). `gcc -fanalyzer` + avisos no núcleo, na camada do PS2 (gcc do EE) e no módulo do IOP: só estilo da base (uma linha com vários `if`), um falso positivo (`pos0` sempre escrito, m ≥ 1) e uma mensagem de erro que podia ser cortada (`msg` de `main.c` aumentado).
- Medida no console por tela (`RNRR_MEDE_PARTES`): na abertura, no título e nas trocas de tela a conversão de tiles custava 10-13 ms por imagem. Causa (PC, `-DRNRR_GS_PC -DRNRR_MOTIVO_SOFT`): o jogo escreve a VRAM com a tela apagada entre as linhas e cada byte fechava um lote (até ~180 por quadro: 11 mil por segundo), e cada lote convertia e subia de novo as linhas de tiles sujas. **Correção:** faixas de tela apagada não leem VRAM nem CGRAM; com só elas pendentes a escrita não fecha o lote. PC: 9,3 → 1,0 lote por quadro, imagem do GS igual à do software em 7.200 e 12.000 quadros (0 diferentes), CRCs iguais. Console: TILES 10-13 → 0,1-0,4 ms nessas telas.
- O que sobra nessas telas é a lógica do 65816 (~16 ms por passo no título, contra ~11 na corrida): 13-14 mil instruções por quadro (5,9 mil na corrida), quase todas no descompressor 80:83D9 (escreve direto na VRAM), num laço de espera 81:F614 (CMP $127E / BEQ, esperando a interrupção) e num laço de atraso 80:A3B9 (DEX / BNE, 256 × 32 voltas nos efeitos de brilho). Próximo passo.
- Revisão completa da varredura (Antigravity + Codex, arquivos inteiros: som, núcleo e vídeo; relatórios em `.equipe/revisoes/20261201_10*`), corrigido: (ALTA, os dois) ritmo depois das telas lentas: a descida dos pulos podia pular 4-6 desenhos com o som já no alvo — agora no máximo o que falta (0-2) e o laço de pulos para assim que o som chega ao alvo; (ALTA) fila de eventos do SPU2 no IOP sem barreira do compilador entre o evento e o índice (e na leitura do ticker); `snes_liga` para o ticker antes de zerar a fila; (ALTA, os dois) evento depois do fim aceito (anel cheio) ia para o começo da fila (subtração sem sinal): vai para o fim do que entrou; (MÉDIA) o "bloco com PCM" do relógio do SPU2 decidido no ramo que gera o bloco; (MÉDIA, os dois) `spu2_som.h` incluído com qualquer DSP; (ALTA) canal do GIF parado: nada mais é enviado e o `gsKit_setactive` não espera sem prazo; som desligado por falha agora para o anel e as vozes; (MÉDIA) `q_locutor` só com DBR nos bancos do sistema e estado inteiro zerado quando a sessão cai; (BAIXA) A = $80 quando a última volta do locutor vira o banco; `q_espera` só com E0 e DBR na WRAM. Descartados: retratos (o port não usa), falhas de hardware sem saída (RPC/DMA/VSINT parados: só com o console quebrado), formatos do audsrv que o port não usa, init/quit do audsrv, `calloc` de 256 KB uma vez por banco nos primeiros quadros, HDMA/IRQ/open bus do modo quadro (CRC igual ao núcleo exato em 7.200 quadros e ao de antes numa corrida de 12.000; mudar sem caso real arrisca a imagem), API de cópia do framebuffer (sem chamador com esses valores), reset (o port não tem).

## v4g — transições e OBJ pelo GS (01/12/2026) — `nucleo/quadro_descomp.inc`, `gs/desenho_gs.c`, `ps2/gs_ps2.c`, `nucleo/v10_2_renderer.c`
- **Lógica do 65816 nas transições** (`quadro_descomp.inc`): o descompressor 80:8429-84F6 (escreve direto na VRAM), a espera 81:F614 (CMP $127E / BEQ) e o atraso 80:A3B9 (DEX / BNE) rodam em C com a mesma conta do modo quadro (custo do plano por instrução, mesmos acessos ao barramento e na mesma ordem dos corpos, escritas na VRAM no vclock do começo da instrução; uma instrução só roda ali se terminar antes do evento). Conferência `-DRNRR_CONFERE_ROTINAS` (PC, 7.200 quadros): 729.950 trechos iguais às instruções originais, 0 diferentes, contando também as escritas de hardware com o vclock. Instruções interpretadas por quadro: título 13.963 → 2.147; trocas de tela 12.916 → 1.651. CRCs iguais (imagem 43755A65 / 22B6FE88, som 87E9D1F8).
- **OBJ como sprites do GS** (`-DRNRR_OBJ_LINHA` volta ao linha a linha): `js_v10_2_ppu_obj_quadro` monta os OBJ do quadro na ordem de desenho (o de menor número na linha por último) e marca as linhas que não passam dos limites do desenhador (até 32 objetos e 33 tiles: sem range_over nem time_over). Nessas linhas, com o mesmo plano e as mesmas prioridades desde a primeira, os OBJ saem como células 8x8 desenhadas pelo GS na camada de OBJ (MODULATE: cor da CLUT nova das paletas 128-255, alfa = Z), no fim de cada lote (VRAM e CGRAM das linhas dele); o resto continua linha a linha. PC (`RNRR_GS_PC`, com o rasterizador de teste fazendo o mesmo): 7.200 e 12.000 quadros com **0 pontos diferentes** do desenhador de software; 93% e 99,8% das linhas com OBJ pelos sprites. Console: OBJ da linha 1,6 ms + cópia 1,0 → sprites ~1,0 ms (com a ordenação dos tiles da faixa, que saiu do fim); fim 1,0 → 0,44 ms. Fotos da corrida conferidas (carros e cores certos).
- Console (demonstração): título 8-10 → **60 imagens/s** (passo desenhado 5,9 ms); trocas de tela 20-33 → 50-57; corrida 44-54 imagens/s a 60 passos (o passo desenhado ainda é 15-18 ms: lógica ~7, som 3-5, desenho ~4). Próximos: a lista de ~2.400 tiles por imagem (montagem e ordenação no EE), o som (SPC700 + DSP 3-5 ms) e o 65816.
- Revisão do v4g (Codex + Antigravity), corrigido: (MÉDIA, os dois) linha pelos sprites agora zera `range_over`/`time_over` como o `obj_linha_x` (o $213E não fica com a sobra da linha anterior); (MÉDIA, os dois) células: buffer do tamanho máximo (128 OBJ de 64x64, duas vezes) e só as linhas de tiles que cobrem alguma linha pelos sprites (antes podia truncar e cortar os OBJ da frente); (BAIXA) Z usados só os das células emitidas; (BAIXA) conferência das escritas de hardware também por resumo (todas, não só as 512 primeiras). PC: 0 pontos diferentes em 7.200 e 12.000 quadros; conferência 729.950 iguais, 0 diferentes; CRCs iguais. Console (demonstração, 96 s): título e menus 60 imagens/s; corrida de 1 jogador 40-60 (maioria 52-58) a 60 passos; corrida de 2 jogadores 34-58; faltas de som quase sempre 0 (4-26 por segundo nas trocas de tela).

## v4h — som mais leve no EE (01/12/2026) — `nucleo/v10_2_audio/dsp/dsp_rapido.c`, `smp/core.cpp`, `spu2/spu2_som.*`
Pedido do Guilherme: "pode fazer o som". Medida no console por parte do DSP (`RNRR_MEDE_PARTES`, linha `RNRR medida som` com VOZES SPU2/MUDAS, INTEIRAS e ECO):
- **Envelope das vozes no SPU2 só quando muda:** o caminho curto chamava o envelope em toda amostra de toda voz (8 x 533 por passo). A conta foi separada da aplicação (`envelope_conta`, pura; o `processa_envelope` continua igual): com o estado parado ele salta até a próxima amostra em que o contador dispara a taxa (conta fechada: o período divide 0x7800) ou até a próxima amostra múltipla de 16 (eventos do SPU2); no release (−8 por amostra) salta direto até o envelope chegar a 0. Chamadas no PC: 6,9 milhões → 438 mil. Resultado igual (CRC e resumo dos eventos do SPU2, `spu2_stats.hash`, iguais ao de antes com `-DRNRR_DSP_LOTE_MIN2`).
- **Amostra sozinha também pelo lote:** quando o SPC700 mexe num registrador do DSP, o DSP anda de 1 em 1 amostra, e esse caminho calculava as 8 vozes inteiras (~10% das amostras). Agora o lote aceita 1 amostra (`-DRNRR_DSP_LOTE_MIN2` volta ao de antes). Muda o som num detalhe: os eventos do SPU2 da voz 0 nessas amostras saem na mesma cadência de 16 amostras das outras vozes (antes iam 1 amostra depois e com isso pulavam para o bloco de 16 seguinte): 517 de 36.899 eventos em 7.200 quadros mudam de instante (até 16 amostras = 0,5 ms) ou de valor no mesmo arredondamento de volume; o PCM do EE é igual até 91 s e depois 48 dB de relação sinal/ruído (`testes/compara_pcm.py`). Inaudível, e o mesmo que o lote já fazia em todas as outras amostras. CRCs novos do modo quadro com SPU2: 2F25EC2E (7.200, demonstração) e F0AC15BC (12.000, corrida por roteiro); imagem igual.
- **Eco sem FIR:** com EVOL L/R e EFB em 0 e a escrita do eco desligada (o caso do jogo), a mistura do lote não lê o buffer do eco em toda amostra (só nas 8 últimas, o histórico que o FIR usaria). Igual.
- **SPC700:** acessos à memória em linha (`op_read`/`op_write`/`tick`) e a função de rastreio da escrita na ARAM só quando faz algo (barreira no código do driver ou rastreio ligado; `sc_codigo_bitmap`, `sc_rastreio_aram`); `spu2_som_aram_escrita` em linha. Igual (CRCs e `check.sh`).
- Console (demonstração, por passo na corrida): DSP 1,8-3,1 → **0,7-2,3 ms** (vozes curtas 1,0-1,4 → 0,19-0,6; eco 0,30 → 0,12); SPC700 1,4-2,4 → 1,3-2,3 ms. Som inteiro fora dos picos ~3,3 → ~2,2 ms. Corrida de 1 jogador: maioria 55-58 imagens/s (antes 52-58).
- Medida que ficou: o SPC700 interpretado custa ~150 ciclos do EE por instrução (~1.900 instruções por quadro fora do laço ocioso, que já é em C); um teste sem a conferência `aot_val` desligou o laço ocioso e dobrou o custo (2,8 ms): confirma o laço ocioso e que o custo está na interpretação. Próximo passo do som: as rotinas da música (S_05C8, S_099B, S_1219, S_11DA, S_0B71, S_0CA6) em C com conferência contra o interpretador.
- Revisão do v4h (Antigravity + Codex), corrigido: `RNRR_CONTA_DSP` compila sem o SPU2; a última amostra do lote não tenta saltar (sem a conta e a divisão à toa); atribuições repetidas do eco tiradas; o diagnóstico `RNRR_EV` avisa quando não abre ou não grava. Mesmos CRCs. Descartados: (MÉDIA) tirar o `alwaysinline` dos acessos do SPC700 pelo cache de instruções — medido no console na mesma cena, o SPC700 ficou igual ou mais rápido (1,40 → 1,32 ms), sem sinal de perda; (MÉDIA) ENVX publicado com o envelope depois da atualização no lote de 1 amostra — o caminho curto do lote sempre fez assim desde a v4a, e o driver nunca lê ENVX/OUTX/ENDX (só o resultado audível conta).

## v4i — SPC700 em laço com o estado local (01/12/2026) — `nucleo/v10_2_audio/smp/laco.cpp`, `testes/gerar_smp_por_opcode.py`
Pedido do Guilherme: "pode" (passar a música do SPC700 para C, conferindo contra o interpretador). Em vez de traduzir 6-8 rotinas à mão, o ganho veio de tirar o custo da interpretação de todas as instruções:
- **Laço do SPC700 (`SMP::rnrr_laco`):** os mesmos corpos de cada opcode (gerados da base) rodam num laço com registradores, flags, rd/wr/dp/sp/ya/bit, `opcode_cycle` e ciclos em variáveis locais; os ciclos voltam ao objeto (clock/ciclos) antes de todo acesso que olha o tempo ou pode parar o som ($F0-$FF: DSP, portas, temporizadores; barreira de escrita no código). Mesma conferência do opcode por endereço (`aot_val`; sem ela o `op_step` prepara), mesma parada do `enter` (instrução ou passo só começa com clock < 0; o laço ocioso em 0457 volta ao `enter`, que tenta o `rnrr_ocioso`), rastreio ligado não entra.
- **Opcodes de vários passos em seguida:** o gerador escreve também `build/gerado/smp_laco.inc`, com os passos dos 25 opcodes de vários passos em sequência; entre um passo e outro `RL_PASSO(n)` faz a parada do `enter` (fim da sincronização ou 0457) e o `op_step` termina o opcode na sincronização seguinte, como antes.
- **Só com tempo:** com menos de 16 ciclos do SPC700 até o fim da sincronização (a troca de bytes com o 65816, uma porta por vez) vai pelo `op_step` (`RL_MINIMO`; 16 e 32 medidos iguais no console).
- Igual: CRCs do modo quadro com SPU2 (2F25EC2E/77EB4D72 em 7.200; F0AC15BC/6E813EDA em 12.000 pela corrida), `check.sh` e o bench no PS2 (CA970171/876DBE66). No PC: ~95% das instruções pelo laço, 261 mil paradas no meio de um opcode exercitadas sem diferença (`-DRNRR_CONTA_LACO` imprime as contas). `-DRNRR_SEM_SMP_LACO` desliga.
- Medido: bench no PS2 (quadros 2400-2440), SPC700 1,95 → **1,37 ms**; instruções do EE 397 mil → 264 mil por quadro. Console (demonstração, `RNRR_MEDE_PARTES`): SPC700 na corrida 1,60 → **1,27 ms** por passo, picos 2,2-2,4 → 1,9-2,0 ms; o carregamento inicial (antes da corrida, upload do driver) varia 9-12 ms entre builds, sem relação com o laço (quase não passa por ele).
- Tentado e medido: `alwaysinline` dos acessos (v4h) mantido — sem ele o SPC700 ficou 5% mais lento no console (1,68 contra 1,60 ms na mesma cena).
- Revisão do v4i (Antigravity + Codex), corrigido: o gerador grava os dois includes em temporários e só troca os dois no fim (o `fontes_nucleo.sh` refaz se o `smp_laco.inc` for mais velho); `RL_PASSO` também para com `sc_aot_failed_value` (antes dependia do `sc_aot_fail` zerar o clock); um corpo novo da base que chame `op_read`/`op_write`/`tick` direto não compila no laço; o `<cstdio>` das contas vem do `smp.cpp`; `-DRNRR_SMP_POR_PC` desliga o laço — e volta a compilar (estava quebrado desde o v4h pelo `alwaysinline` dos acessos, que os corpos por endereço chamam de outros arquivos); com ele, só o interpretador, o CRC é o mesmo (2F25EC2E/77EB4D72). Descartados: (MÉDIA) `mark_aram_known` e `spu2_som_aram_escrita` diferentes entre a escrita comum e a da pilha — é o mesmo que `op_write`/`op_writestack` fazem; (MÉDIA) estado do objeto atrasado na chamada da barreira — a função lê só `sc_pc_atual` e `sc_programa_iniciado` (em dia) e o `sc_aot_fail` recebe tudo por argumento; (BAIXA) `#undef` das macros que sobravam do `core.cpp` — nenhum arquivo depois usa.

## v4j — DSP mais leve (01/12/2026) — `dsp/dsp_rapido.c`, `sc_static_apu.cpp`, `spu2/spu2_som.c`
Pedido do Guilherme: "pode" (o DSP, depois do SPC700). Medida nova no console (`RNRR_MEDE_PARTES`, linha `RNRR medida dsp`: chamadas do DSP, lotes e o estado global por passo). Antes, na corrida da demonstração: ~111 chamadas e ~46 lotes por passo (60% de 1 amostra), DSP 0,87 ms, sendo 0,16 do estado global e ~0,2 de custo por lote.
- **DSP deixado para depois:** o driver lê só registradores que o DSP não muda (volume, pitch, SRCN, GAIN, MVOL, KOF — medido: nunca ENVX/OUTX/ENDX) e 90% das escritas repetem o valor. Essas leituras e escritas não fazem mais o DSP andar quando as amostras que faltam rodam igual em qualquer momento (`dspr_pode_atrasar`: todas as vozes no SPU2 ou mudas, sem KOFF, sem key-on pendente, sem o reset do FLG, eco sem escrita e sem som); só o relógio do SPU2 vai para onde iria (as escritas do SPC700 na ARAM ficam com a mesma marca de página). Com uma voz tocando no EE (o locutor) o DSP anda como antes. `-DRNRR_DSP_SEM_ATRASO` volta ao de antes.
- **Estado global do lote sem divisão:** os registradores não mudam dentro do lote; o disparo da taxa do ruído vem de uma contagem regressiva (o período divide 0x7800) e a máscara de KON/KOFF sai junto (o teste do caminho curto por voz era um laço por amostra). `-DRNRR_DSP_CTX_ANTIGO` volta.
- **Caminho curto (vozes no SPU2):** a conta do envelope e a distância até o disparo ficam guardadas enquanto o estado da voz não muda; a amostra de evento sem disparo não refaz a conta.
- **Resumo dos eventos do SPU2 (PC) na ordem de saída da fila:** antes era na ordem em que o lote por voz os punha na fila, que muda com o tamanho dos lotes sem mudar o que sai (conferido com a lista dos eventos ordenada por tempo: iguais). Valores novos do resumo: 6D247EC6 (7.200, demonstração) e 827847DE (12.000, corrida por roteiro).
- Igual: PCM e imagem (2F25EC2E/43755A65 e F0AC15BC/22B6FE88), resumo dos eventos igual ao do fluxo antigo inteiro (`-DRNRR_DSP_SEM_ATRASO -DRNRR_DSP_CTX_ANTIGO -DRNRR_DSP_ENVELOPE_TODA_AMOSTRA` dá os mesmos 6D247EC6/827847DE), `-DRNRR_DSP_LOTE_MIN2` ainda reproduz 87E9D1F8, `check.sh` igual.
- Console (demonstração, por passo na corrida): DSP 0,87 → **0,46 ms**; chamadas do DSP 111 → ~15, lotes 46 → ~15; o SPC700 também caiu um pouco (1,31 → 1,25 ms, sem as chamadas). Nos picos com o locutor (voz no EE) o DSP fica em ~2,0 ms, como antes: lá o DSP precisa andar a cada acesso, porque a voz do EE lê a amostra que o SPC700 está escrevendo.
- Revisão do v4j (Antigravity + Codex), corrigido: o KOFF voltou para as condições do atraso (uma voz com KOFF vai pelo caminho inteiro, que lê o cabeçalho BRR e muda o ENDX; eu tinha tirado no teste); a guarda do atraso fica fora de `RNRR_CONFERIR`/`RNRR_DSP_EXATO`; `kmask` só existe sem `RNRR_DSP_CTX_ANTIGO`; comentário cruzado entre `avanca_global` e a cópia do lote; texto da linha da medida. Mesmos CRCs e resumos. Ficou documentado (MÉDIA, não muda nada no jogo): o histórico do eco (8 amostras, lido da ARAM no fim do lote) pode ser de outro instante se EVOL/EFB forem ligados logo depois de um atraso — o jogo nunca liga o eco (medido), e o eco já era lido em outro instante desde o DSP atrasado da v3. Descartado: (ALTA) `dspr_le` sem máscara no endereço — o `dspr_le` já mascara (`reg & 0x7f`) e a escrita no $F3 com o bit 7 do endereço nem chega ao DSP (o `mmio_write` para antes).

## v4j (2) — a voz do locutor no EE mais leve (01/12/2026) — `dsp/dsp_rapido.c`
Pedido do Guilherme: "sim" (o caminho 1 para os picos do locutor: só o cálculo da voz no EE, sem mudar o resultado).
- **Voz do EE estável (`voz_ee_lote`):** num lote sem key-on (pendente ou no lote), sem o reset do FLG, fora do SPU2, sem ruído e sem modulação de pitch, a voz que toca no EE roda num laço próprio: o `calcula_voz` sem esses ramos, KOFF tratado no laço, ENVX/OUTX/ENDX escritos no fim do lote (ninguém lê no meio) e o envelope como no caminho curto (com o estado parado, o `processa_envelope` só roda na amostra em que o contador dispara a taxa). No PC, 768 mil das vozes-amostra da corrida por roteiro vão por ele. `-DRNRR_DSP_VOZ_EE_ANTIGA` volta.
- **Distância até o disparo sem divisão por variável:** x mod (2^k·m) = ((x >> k) mod m) << k | (x mod 2^k), com m = 1, 3 ou 5 (conferido para todas as taxas e contadores).
- Igual: PCM, imagem e resumo dos eventos (2F25EC2E/43755A65/6D247EC6 e F0AC15BC/22B6FE88/827847DE).
- Console (demonstração, picos com o locutor): DSP 2,0-2,2 → **1,8-2,0 ms** (voz no EE 0,60-0,79 → 0,50-0,69; caminho curto 0,58-0,66 → 0,50-0,62). Fora dos picos igual (~0,46-0,50). Menos que o estimado (0,2-0,3 ms): o que sobra na voz do EE é a interpolação gaussiana e o BRR, que já eram enxutos; nos picos o resto é o custo por lote das outras vozes (~130 lotes por passo, o DSP anda a cada acesso do SPC700 com a voz no EE).
- Revisão do v4j (2) (Antigravity + Codex), só BAIXA, corrigido: `konmask` só existe com a voz do EE ligada (sem aviso nos outros builds); os contadores do `RNRR_CONTA_DSP` também no `voz_ee_lote` — com isso o relatório sai igual com e sem `-DRNRR_DSP_VOZ_EE_ANTIGA` (mais uma conferência de que os dois caminhos fazem o mesmo); comentário cruzado no `calcula_voz`. Descartado: tirar o `always_inline` do `voz_ee_lote` pelo cache de instruções — é um lugar só de chamada e fora dos picos o DSP mediu igual (0,46-0,50 ms antes e depois).

## v4k — o 65816 em laço, com a CPU em variáveis locais (01/12/2026) — `nucleo/quadro_cpu.inc`, `testes/gerar_cpu65816.py`
Pedido do Guilherme: "Pode ir pra lógica do jogo".
- **Laço do 65816 (`q_cpu_laco`):** antes, cada instrução do 65816 voltava ao laço dos eventos, buscava o plano e chamava o corpo genérico da base, com os registradores na memória (~160 instruções do EE por instrução do 65816). Agora, sem interrupção pendente, o modo quadro roda as instruções do modo nativo num laço com a CPU numa cópia local até o próximo evento: lê o opcode e os operandos direto da ROM, acessa WRAM/ROM por ponteiro e tem um `switch` só pelo opcode. Os casos de memória (grupo da ALU, LDX/LDY/STX/STY/STZ/CPX/CPY/BIT e RMW, em todos os modos de endereço) saem do `testes/gerar_cpu65816.py` (gera `build/gerado/cpu65816.inc`; o `fontes_nucleo.sh` refaz quando o gerador muda). Desvios, saltos, pilha, flags e transferências estão escritos à mão no `.inc`. Mesmas convenções dos corpos da base: 16 bits no mesmo banco (menos os modos longos), RMW de 16 bits escreve o byte alto primeiro, barramento aberto com o último byte lido ou escrito, JMP (abs,X) lê a tabela pelo barramento e JSR (abs,X) lê a tabela antes de empilhar. Os ciclos são os mesmos da tabela direta (QEnt) com o MEMSEL de agora.
- **O que fica no corpo da base:** qualquer acesso fora da WRAM e da ROM (I/O, PPU, portas do SPC700, DMA, multiplicação), o modo emulação, o modo decimal no ADC/SBC, opcodes raros (BRK, COP, WAI, STP, XCE, MVN/MVP, TSB/TRB, WDM, JMP (abs), JML [abs]), os PCs dos laços em C e a espera do quadro. Cada caso confere todos os endereços antes de mudar algo. Na corrida sobram ~174 instruções por quadro pelo corpo, quase todas esperas nas portas $2140-$2143 e leituras de $4212/$4210.
- **Conferência:** `-DRNRR_CONFERE_CPU` (PC) roda cada instrução no laço, desfaz, roda o corpo da base e compara a CPU inteira, o barramento aberto e as escritas (endereço, valor e ordem). Resultado: 0 diferenças em 40,1 milhões de instruções (demonstração, 7.200 quadros) e em 64,1 milhões (corrida por roteiro, 12.000). Erros que ela achou durante o trabalho: BIT # (0x89) caía no ramo do STA; o barramento aberto do JMP (abs,X) e do JSR (abs,X). `-DRNRR_SEM_CPU_LACO` desliga o laço.
- Igual: PCM, imagem e resumo dos eventos (2F25EC2E/43755A65/6D247EC6 e F0AC15BC/22B6FE88/827847DE), `check.sh` (5D420C16/3F79536D e D53C3CC4/24E29C18) e o bench no PS2 (CA970171/CE1CD43B só a lógica).
- Bancada (corrida, quadros 2400-2440, só a lógica): 11,20 → **8,45 ms por quadro**; ciclos do EE 3,30 → 2,49 milhões; instruções 2,60 → 1,99 milhões. No perfil, o laço do 65816 fica em 2,56 ms por quadro para ~5.800 instruções.
- **Contadores do EE no bench:** a `contadores_liga` ligava a contagem antes de zerar os contadores. Um contador com valor velho perto de 0x7FFFFFFF passava do bit 31 nesse intervalo, e o bench travava às vezes no quadro em que liga (2399). Isso aconteceu duas vezes em 2440 quadros. Agora ela para, zera e só depois liga, com as interrupções desligadas no meio. É só ferramenta de medida: o ELF do jogo não usa os contadores.
- Revisão do v4k (Antigravity + Codex), tudo corrigido:
  - (ALTA) RMW com endereço na ROM lia o byte do lixo das escritas descartadas, não o da ROM. Agora vai pelo corpo da base; o jogo não faz isso, e a conferência não acusou.
  - (ALTA/MÉDIA) Os operandos (até `code[3]`) eram lidos antes de saber o tamanho da instrução. Em $FFFD-$FFFF do último banco isso passava do fim da ROM, e nos outros bancos lia o banco seguinte. Agora os 3 últimos bytes de cada banco ficam com a base.
  - (MÉDIA) O JSR (abs,X) calculava o destino depois de empilhar. Se a tabela estivesse na pilha, saltava para os bytes recém-escritos. Agora o destino é calculado antes.
  - (MÉDIA) Os PCs onde o laço para eram uma lista copiada. Agora o bitmap sai das mesmas funções que decidem: o `q_rotina_tipo` (o switch dos laços em C, separado do `q_rotina_c`), o `Q_PC_ESPERA` e, com `RNRR_MEDE_PARTES`, o `q_med_entrada`/`q_med_saida`.
  - (BAIXA) O `RNRR_CONFERE_CPU` agora compara também os ciclos.
  - (BAIXA) O `RNRR_PERFIL_MODELO` agora conta também as instruções do laço.
  - (BAIXA) O gerador usa um temporário com o PID no nome.
  - Depois disso: 0 diferenças, com os ciclos, nos 40,1 M + 64,1 M; mesmos CRCs e resumos; `RNRR_PERFIL_MODELO` (PC) e `RNRR_MEDE_PARTES` (PS2) compilam.
- 2ª rodada da revisão do v4k, corrigido:
  - (MÉDIA) `-DRNRR_SEM_ROTINAS_C` não compilava, porque o bitmap chamava `q_rotina_tipo`. Agora só chama com `Q_ROTINAS_C`. Nesse modo, a conferência dá 0 diferenças em 84,1 M instruções (o descompressor passa pelo laço), e o som (659829D8) é o mesmo com e sem `-DRNRR_SEM_CPU_LACO`.
  - (BAIXA) `q_med_saida(-1, pc)` aceita a saída de qualquer rotina, e o `q_med_ponto` usa isso, sem enumerar as rotinas.
  - (BAIXA) O enum dos laços em C ganhou o prefixo `QR_`.
  - (BAIXA) Com `RNRR_CONFERE_CPU`, o `RNRR_PERFIL_MODELO` não conta duas vezes.
  - Mesmos CRCs e resumos; `check.sh` igual.
- Console (jogo de verdade, `RNRR_PERF_LOG`, corrida em Chem VI):
  - 1P acelerando: TELA 60 o tempo todo, 0 pulos, 8,4-11,4 ms por quadro desenhado. No v4j eram TELA 53-59, 11,6-15,1 ms e 1-7 pulos por segundo.
  - 2P (tela dividida, os dois acelerando): TELA 60 em quase todos os segundos, com 10,7-12,5 ms. Em 2 segundos deu TELA 58 (14,0-14,7 ms, 2 pulos). No v4j eram TELA 44-58, 12,8-16,6 ms e até 16 pulos.
  - Som sem faltas e 60 passos por segundo nos dois.
  - O caminho para o 2P no console é: título → START → NEW GAME → **DOWN + X no menu 1/2 PLAYER** (aparece logo depois do NEW GAME e some sozinho) → dificuldade → X nas lojas dos dois controles → START RACE nos dois.
- Som exato com o v4k (`SOM_EXATO=1`, DSP do SNES inteiro no EE, sem o SPU2), console, corrida em Chem VI, os jogadores acelerando:
  - 1P: TELA 60 em quase todos os segundos, com 11,0-14,4 ms. Um segundo com 1 pulo.
  - 2P: TELA 60 em ~80% dos segundos, com 12,4-15,7 ms. No resto 55-59 (até 5 pulos), nunca abaixo de 55.
  - A fila do som nunca esvaziou.
  - Comparado com o SPU2 (v4k): +2-3 ms por passo. Bem acima do v4j com SPU2 no 2P (44-58).
  - Decisão do Guilherme ("vamos deixar o 1"): **o som exato é o padrão do port**. O `compilar_port_ps2.sh` só põe `-DRNRR_SOM_SPU2` com `SOM_SPU2=1`; o nome antigo `SOM_EXATO=0/1` ainda vale.

## v4l — som exato mais leve, 2P mais leve, saída a 48 kHz com filtro e comparação com o Mesen (01/12/2026) — `dsp/dsp_rapido.c`, `gs/desenho_gs.c`, `ps2/gs_ps2.c`, `ps2/main.c`, `ps2/reamostra.c`, `ps2/abertura/intro.c`
Pedido do Guilherme: "vamos fazer tudo" (DSP, SPC700, desenho, 65816 e comparar o som com o Mesen).
- **DSP no som exato:** o laço da voz estável do EE (`voz_ee_lote`, v4j) passa a valer também sem o SPU2, com posição, envelope, fim/deslocamento do BRR e modo em variáveis locais, e o release copiado no laço. O atalho das vozes mudas do caminho curto continua só no modo SPU2: no modo exato ele mudava o PCM (o histórico do filtro BRR anda mesmo com a voz muda). Mesmos CRCs dos dois modos.
- **Tentativas sem ganho, retiradas:** o SPC700 com `-Os` e o espelho do buffer da interpolação gaussiana (mediram igual).
- **Desenho do 2P:** quando o plano dos OBJ muda no meio do quadro (tela dividida), os pendentes são desenhados e o plano novo é adotado, em vez de mandar os OBJ do 2º plano pela CPU (`-DRNRR_OBJ_PLANO_UNICO` volta). O envio ao GS ficou assíncrono: dois pacotes alternados, `envia()` não espera o DMA e só troca de pacote se o envio começou; `gs_ps2_devolve()` espera antes do `gsKit` voltar a usar o canal. A espera do GIF caiu de 0,40 para 0,02 ms por imagem (item "ESPERA DO GIF" na medida). Revisão em 2 rodadas: falha de envio não reusa o pacote em voo; `gs_ps2_prepara` devolve falso se o envio anterior não termina.
- **Roteiro de 2 jogadores no bench:** `testes/roteiro_2p.txt` (a corrida começa perto do quadro 3150); o roteiro aceita `q:b1/b2` para o controle 2.
- **Console, 2P com som exato:** 11,8-13,1 ms por quadro, picos de 14,7-15,2 ms, quase sempre TELA 60 (no v4k eram 12,4-15,7 ms e TELA 60 em ~80% dos segundos).
- **Comparação com o Mesen** (Mesen gravando em Xvfb com uma configuração temporária: taxa fixa, sem baixar o som em segundo plano, SPC sem ajuste de clock):
  - Música do título: correlação 0,96-0,99 com atraso constante e nível a ±0,01 dB. Igual ao SNES.
  - Demonstração da corrida: diverge, como já se sabia desde o v3e (o tempo do modo quadro é aproximado, então o som da corrida não anda junto quadro a quadro).
  - Achado: o audsrv convertia 32 → 48 kHz repetindo amostras. Relação sinal/ruído de 22,5 dB contra uma reamostragem boa, e de 12 a 16 kHz o erro ficava 16 dB acima do próprio som (chiado agudo que o SNES e o Mesen não têm).
- **Saída a 48 kHz com filtro (`ps2/reamostra.c`):** FIR polifásico de 3 fases e 8 coeficientes (janela de Blackman, corte em 14 kHz, Q14), no EE, antes do audsrv, que agora recebe 48 kHz e toca sem converter. 50,5 dB no PC (16 coeficientes davam 61 dB pelo dobro da conta); no console, a faixa de 12-16 kHz caiu para -50 dB. Custo no console: SOM 0,65-0,70 ms por passo (0,40 sem filtro; 1,05 com 16 coeficientes), TELA 60. O ritmo conta a 48 kHz (6.144 ticks por amostra): o jogo anda a 60,03 passos/s (mais perto do SNES) e a TV a 59,94, então o laço pula um desenho a cada ~15 s. `testes/teste_reamostra.c` confere que em pedaços sai igual a tudo de uma vez. Só no som exato; `SOM_SPU2=1` continua a 32 kHz.
- Revisão do 48 kHz: (MÉDIA, Codex, corrigido) a vinheta da abertura era sintetizada a 32 kHz e ia direto ao audsrv, agora a 48 kHz: tocaria 50% mais aguda. Agora sai na taxa do audsrv; o bip dos menus fica a 32 kHz porque vai pelo reamostrador. Também: `_Static_assert` dos 8 coeficientes desenrolados, comentários e as checagens do teste. Descartado: tirar o buffer de trabalho do `ream_converte` (Gemini, MÉDIA): a cópia é de ~2 KB por passo, nada perto do custo medido, e a função só tem um usuário.

## v4m — tradução PT-BR, AJUSTES novos e trapaças (01/12/2026) — `nucleo/ptbr.c`, `ptbr/textos_ptbr.py`, `ps2/trapacas.c`, `ps2/ajustes/formato.c`, `ps2/main.c`
Pedidos do Guilherme: "uma tradução pra português brasil igual do mario bem brasileiro mesmo"; "colocar R$"; "no início colocar somente 240p e 480p, sem suavização, sem scanline, e colocar o menu de trapaças também".
- **Textos:** os 229 textos pequenos passam por uma tabela só ($01:DFB6, lida por $01:DE80, que põe cada byte numa fila em $7E:DB00; byte − $20 = tile da fonte da BG3). Com o Idioma em português (padrão), o `ptbr_rom` remonta o bloco $01:E180-F453 na **cópia da ROM em memória** (o .sfc do jogador não muda) com as frases de `ptbr/textos_ptbr.py` e aponta a tabela para elas; em inglês volta os bytes originais. O `.py` confere as larguras (campo com preenchimento = mesma largura; exceções de largura conferida na tela em `LARGURA_FIXA`) e gera `build/gerado/ptbr_dados.h`.
- **Acentos e R$:** a fonte (comprimida na ROM) só tem ASCII $20-$5F. A cada quadro, onde a fonte estiver na VRAM (reconhecida pelo CRC32 do "A"), os glifos de símbolos que nenhum texto usa viram as 12 maiúsculas acentuadas, o "$" vira um "R$" estreito, a vírgula (separador de milhar da rotina de números, $01:DD39) vira ponto e as aspas recebem a vírgula dos textos. Cada símbolo é conferido por si (o descompressor escreve a fonte em vários quadros). O "LAPS" da corrida (mapa comprimido, fora da tabela) vira "VOLTAS" no mapa da BG3.
- **Conferido na tela** (bench, lado a lado com o original, e console): senha, menu antes da corrida, opções, loja e falas, resultado, última volta. Achados e corrigidos: valor das opções na coluna 6 (VOZ, " SIM"/" NÃO"), SENHA na coluna 8 depois da dificuldade (NOVATO / CASCUDO / FERA, escolha dele), prêmio do 2º lugar na coluna 6 ("PRÊMIO"), título acima de META com 5 colunas ("PTS"), letras acentuadas alinhadas pela base. Não alcançados pelo roteiro: final da temporada e créditos.
- **Limitação antiga achada (não é do port):** a demonstração do título para perto do quadro 14.400 (~4 min sem apertar nada) também no núcleo exato e no runtime original da base (BASE=1). Pendente.
- **AJUSTES:** Vídeo (240p/480p), Tela, Idioma, Trapaças, JOGAR. Saíram o 480i (um 480i salvo abre como 240p e passa pelo teste da imagem), a suavização e as scanlines (vinham ligadas no 480p), e os atalhos L2+R2+Quadrado/Círculo.
- **Trapaças:** `ps2/trapacas.c/h` do Mario (v0.14); a linha com algum código recusado fica inválida inteira. TRAPACAS.TXT ao lado do save (pendrive, Memory Card, CD), ligadas no TRAPACAS.LIG; linha Trapaças nos AJUSTES e L2+R2+SELECT no jogo (o laço pausa: flip assíncrono e envio ao GS terminam antes; o ritmo recomeça do zero). Os códigos escrevem na WRAM no começo de cada quadro (`rnrr_jogo_antes_quadro`). No Memory Card o arquivo é lido até 4 KB (limite do `card_read`; a lista do port tem ~1,2 KB).
- **pacote/TRAPACAS.TXT:** 5 trapaças conferidas no bench (`RNRR_TRAPACAS`), para os dois pilotos: grana máxima (R$999.900, $7E0E07/0B, BCD em centenas), meta zerada ($7E02AA/AB; o Braddock deixa subir), tiros/turbo/armadilhas sempre 7 ($7E0E3F-41 e $7E0E42-44). Os "PAR" da internet com banco $80/$81 mudam a ROM e não servem. Pontos (TEM) e blindagem: sem código confiável ainda.
- Revisões: corrigidos campo fixo de largura, custo da troca de glifos, limite do bloco igual no C e no .py, EXATO=1, BASE=1, vírgula de texto que fica em inglês, leitura do Memory Card acima de 4 KB recusada, 480i antigo sem confirmação, lista vazia ao voltar no primeiro quadro, trapaça ligada pela metade. Inglês: mesmos CRCs em todo commit (check.sh e demonstração 7200).
