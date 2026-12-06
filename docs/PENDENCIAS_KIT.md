# Pendências do kit para este port

Cada item é do agente deste port: um por vez, com teste na bancada.

## Situação em 06/12/2026

- **Kit 0.17 (modos de vídeo do teste): feito.** `-DKIT_TESTE_VIDEO` no lugar do `-DRNRR_TESTE_VIDEO=2`
  (`ps2/main.c`, `testes/compilar_port_ps2.sh`, que agora recusa o nome antigo), largura normal forçada
  (`compat = 0`), linha `RNRR: teste de video: <modo>` no log. Matriz:
  `kit/ferramentas/bancada/matriz_video.sh -- bash testes/teste_video_bancada.sh` (compila o ELF de teste
  com o log de desempenho, roda pelo `rodar_port_ps2.sh`, sem fotos no 240p, e falha abaixo de 59 passos/s).
- **Kit 0.22 (modelo do PS2 no log): feito.** `RNRR: PS2: BIOS ...` logo depois dos drivers. Bancada:
  `BIOS 2.30 H C 2008-02-20, IOP provavelmente PowerPC (SCPH-75000+)`.
- **Kit 0.21 (telas com o tema do jogo): feito, menos os sons do jogo nos menus.** `ps2/tema_rnrr.c`:
  - a arte sai da ROM do jogador na hora: o jogo roda escondido 741 quadros (START pula os logos) e o port
    guarda a tela-título (fundo), a fonte pequena dos menus (letras) e a caveira do cursor do menu (ícone,
    com um brilho que corre);
  - no PS2 isso leva ~12 s (os logos da Interplay e da Silicon & Synapse sozinhos ~7 s);
  - **decisão do Guilherme (06/12/2026):** o jogo continua dali. Depois da abertura do port o jogador cai
    direto no menu do jogo (NEW GAME / PASSWORD / VS. MODE), sem os logos e sem a tela-título, em vez de
    religar o jogo do zero e cobrar os 12 s de novo;
  - a fonte do jogo ficou mais estreita nas telas (6 pontos e espaço de 2), senão os textos do kit passavam
    das caixas; as acentuadas são as da tradução do jogo (acento em cima e corpo menor, como no jogo);
  - a tela AJUSTES entra e sai em círculo (`kit_tema_iris`);
  - no PC: `bash testes/compilar_tema_pc.sh && build/tema_pc/tema <rom> <pasta> [msx.bin]` grava as telas
    em PPM; no PS2: `testes/fotos_telas_ps2.sh` grava em vídeo e tira as fotos.
  - **Falta:** os efeitos sonoros do próprio jogo no menu (hoje continua o bip do port). O som do jogo sai
    misturado com a música, então para isso é preciso achar a amostra do cursor na memória do som (ARAM) e
    tocá-la, ou disparar o efeito pelo driver do jogo.

## Testes na bancada: modos de vídeo padrão (kit 0.17.0, 04/12/2026)

**Decisão do Guilherme para todos os ports:** o teste na bancada roda em
- **480p 4:3** e **480p 16:9**, com fotos;
- **240p 4:3**, conferido **só pelo log** (quadros/s, VRAM, erros), porque a captura UGREEN não sincroniza 240p;
- **480i 4:3**, só para **fotografar** o que o 240p desenha (mesmo tempo de quadro).

Não há 240p 16:9: o 16:9 só existe no 480p (kit 0.9.6). O ELF de verdade não muda nada.

**O que fazer neste port** (agente do port, com teste na bancada):
1. ELF de teste compilado com `-DKIT_TESTE_VIDEO=$KIT_TESTE_VIDEO` (vem do ambiente; 0 = 480p 4:3, 1 = 480p 16:9,
   2 = 240p 4:3, 3 = 480i 4:3).
2. No começo, antes de abrir o vídeo: `kit_teste_video(&video, &tela, &entrelacado)` de `kit/teste_video.h`.
   Se devolver 1:
   - usar esse modo;
   - não pedir "a imagem apareceu?";
   - não gravar os ajustes;
   - escrever `kit_teste_video_nome(KIT_TESTE_VIDEO)` no log.
3. Script de bancada: com `KIT_SEM_FOTO=1` (240p) não tirar foto, só guardar o log; usar
   `$KIT_TESTE_VIDEO_NOME` no rótulo da pasta de resultados.
4. Rodar tudo com:
   ```sh
   kit/ferramentas/bancada/matriz_video.sh -- <script de teste do port>
   ```
   Ele roda os 4 modos e mostra a tabela.

**No RnRR:**
- Trocar o `-DRNRR_TESTE_VIDEO=2` (480i fixo) pelo `KIT_TESTE_VIDEO`: `ps2/main.c` perto da linha 1219,
  `testes/compilar_port_ps2.sh` (a lista que separa as opções de teste) e `testes/rodar_port_ps2.sh` (o `VIDEO=n` de
  apertar Direita deixa de ser preciso).
- O 480i já existe (`KSNES_VIDEO_480I`).
- **Largura: decidido pelo Guilherme (04/12/2026, 17h17).** O teste usa a **largura normal (1280)**, igual aos outros
  ports: o padrão e a melhor imagem, desde que não fique lento nem dê erro.
  - Medido em 04/12: 480p 1280 CT16 a 59,5 quadros/s, sem erro e com 80 KB de VRAM livres (`teste-zelda3-no-rnrr`).
  - O cartão da bancada tem `compat=1`. O ELF de teste não pode herdar isso: hoje `ps2/main.c` copia o
    `compat` salvo; com `KIT_TESTE_VIDEO` é preciso forçar `compat = 0`.
  - O modo compatível (512/640) continua só como saída para TV que não mostra 1280, fora da matriz de teste.
  - Se um modo ficar abaixo de 59 quadros/s ou mostrar erro no log, parar e avisar o Guilherme. Não trocar sozinho
    para o compatível.

## Kit 0.21.0 — telas com o tema do jogo (como no Mario)

Pedido do Guilherme: as telas antes do jogo (AJUSTES, teste do vídeo, trapaças, carregando, erro, o título e a
tela de apoio com o QR) com a cara **deste** jogo, como no port do Super Mario World (cena do jogo atrás, caixas no
estilo das mensagens do jogo, a fonte do jogo, a moeda girando ao lado da linha marcada, os sons do jogo no menu).

O kit 0.21.0 traz `kit/tema.h`. Sem chamar `kit_tema()` nada muda (as telas de sempre). Nada muda no build: o
desenho do tema vai no `kit_ajustes.o`.

**O que fazer neste port** (agente do port, conferindo na bancada):
1. Montar um `KitTema` a partir de `kit_tema_padrao()` e chamar `kit_tema(&t)` antes da abertura. Quando a arte
   do jogo ficar pronta (depois de achar e ler o jogo), chamar `kit_tema()` de novo com os ganchos ligados.
2. **Arte só dos arquivos do jogador**, lida na hora (disco/ROM). Nada de imagem do jogo no repositório, no
   pacote ou no site. Antes de achar o jogo, `fundo()` devolve 0 (fica o fundo padrão, ou um desenho do port feito
   por ele, como a paisagem do Mario).
3. Ganchos:
   - `fundo(ctx, px, 320, 224, frame)`: a cena do jogo em 320 x 224 (0x00RRGGBB). Guarde pronta e só copie: é
     chamado a cada quadro. O kit escurece por cima (`escurece`, Mario usa 0 a 140).
   - `letra(ctx, latin1, &g)`: a fonte do jogo (até 16 x 16, bit 15 = coluna da esquerda; altura perto de 8 para
     caber nas linhas das telas). Precisa das acentuadas do português (á à â ã é ê í ó ô õ ú ç); as que o jogo
     não tem, desenhe no estilo da fonte (o Mario faz assim). Letra que faltar sai na do PS2SDK.
   - `icone`: quadros de até 16 x 16 de algo do jogo, girando ao lado da linha marcada.
4. Cores e caixas: `destaque`, `texto`, `caixa`, `borda`... com a paleta do jogo; `caixa_estilo`
   (`KIT_CAIXA_DUPLA` = como as caixas de mensagem), `caixa_opaca` (Mario 215), `sem_moldura = 1` e
   `contorno_texto = 1` quando há a cena atrás.
5. Fica com o port: os **efeitos sonoros do jogo** ao mexer no menu e confirmar, e a **transição** entre as telas
   (`kit_tema_iris(px, 320, 224, raio)`, como no Mario).
6. Conferir na bancada em 480p 4:3, 480p 16:9 e 240p (`matriz_video.sh`) que tudo se lê no cabo AV e que o menu
   não fica lento (o fundo é copiado a cada quadro).
7. `testes/telas_pc.c` do kit mostra como fica um tema no PC (grava as telas em PPM).

**Ideias para o Rock n' Roll Racing** (o agente decide):
- Fundo: a tela de título ou uma pista, tiradas da ROM do jogador (como o `smw_capture_scene` do Mario).
- Fonte e caixas do jogo; ícone: um carrinho virando; sons do menu do próprio jogo.

## Kit 0.22.0 — modelo do PS2 no log + ideias das pesquisas de 04/12/2026

Relatórios: `Playstation 2/_ESTUDO/estudos/pesquisa-ps1-ps2-dev-2026-12-04.md` e `pesquisa-snes-dev-2026-12-04.md`.

**1. Pôr no log qual PS2 está rodando** (`kit/console.h`, só cabeçalho):
```c
#include "kit/console.h"
KitConsole pc; char linha[KIT_CONSOLE_RESUMO_TAM];
kit_console_ler(&pc);                       /* depois de iniciar o acesso a arquivos */
printf("%s\n", kit_console_resumo(&pc, linha, sizeof linha));
```
Sai, por exemplo: `PS2: BIOS 2.20 E C 2006-09-05 (ROMVER 0220EC20060905), IOP provavelmente PowerPC (SCPH-75000+)`.
Motivo: do SCPH-75000 em diante o IOP é um PowerPC imitando o processador do PS1; som, CD e memory card podem ter
tempo diferente. Com essa linha, um erro que só um jogador vê fica fácil de ligar ao modelo dele.

**2. SNES no GS:** ver `docs/PENDENCIAS_ESTUDOS_SNES.md` (SNESticle: mistura de cores no GS e janelas com 128
bits, MIT; RnRR do fulalas: 16:9 com placar nas bordas, lógica a 30 por segundo, MSU-1).
