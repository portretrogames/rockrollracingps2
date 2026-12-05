# Pendências dos estudos de SNES — Rock n' Roll Racing (04/12/2026)

Origem: estudos e testes de 04/12. O que serve a todos foi para o kit (0.15.0 e 0.16.0).
Relatórios: `Playstation 2/_ESTUDO/estudos/teste-melhorias-snes-2026-12-04.md`, `teste-som-snes-2026-12-04.md` e
`teste-zelda3-no-rnrr-2026-12-04.md`.
**Quem faz: o agente do RnRR**, um item por vez, com teste na bancada.

## Já feito

- **Stick esquerdo como direcional:** `kit_controle_stick_8dir` (kit 0.15.0), commit `0be3d67`.
- **Save relido antes de apagar a outra cópia:** `kit_cartao`, kit 0.15.0.
- **Fila do som:** o audsrv do RnRR usa a regra do `kit/fila_som.h` desde `2b90739` (04/12; sai a marca `vazio`;
  som igual no PS2).
- **Item 1 (avisos na área segura):** feito em 04/12 à tarde — `AVISO_X = 16`, `AVISO_Y = RNRR_ALTURA - 24` no
  `draw_notice`. Falta só conferir numa TV que corta a borda (a captura mostra a imagem inteira).
- **Item 2 (VRAM no build):** feito em 04/12 à tarde — `ps2/vram_declaracao.py` (com o 240p 1280 medido, 0x39C000) e
  a etapa "2c" do `check.sh`.
- **kit 0.16.0:** o `testes/compilar_port_ps2.sh` deixa `kit/snes/testes` (só PC) fora da camada do port (`5f88897`).

## 1. Avisos fora da borda da TV (`ps2/main.c`, `draw_notice`)

Hoje os avisos ("AJUSTES SALVOS", "16:9 SO NO 480P") saem em `draw_text(8, RNRR_ALTURA - 16, ...)`. Numa TV que
corta a borda (overscan) eles podem sumir.

Proposta: `x = 16` e `y = RNRR_ALTURA - 24`, dentro da área segura. Mudança só de números. A captura da bancada
mostra a imagem inteira, então conferir a posição numa TV de tubo ou numa TV que corte.

## 2. VRAM conferida no build (`kit/ferramentas/vram_orcamento.py`, kit 0.16.0)

1. Copiar `kit/ferramentas/vram_exemplo_rnrr.py` para `ps2/vram_declaracao.py`. Ele já é o RnRR de 04/12: os 4
   modos medidos batem byte a byte.
2. Manter a declaração em dia quando mudar textura, cache do GS ou modo de vídeo.
3. Pôr no `check.sh`:
   ```sh
   python3 kit/ferramentas/vram_orcamento.py ps2/vram_declaracao.py
   ```
   Ele sai com 1 se um modo não couber, ou se o medido na bancada for diferente do modelo.

O 480p 1280 CT16 tem só 80 KB livres: qualquer textura nova nesse modo precisa passar por aqui.

## 3. Som: nada a corrigir

O DSP do RnRR (`nucleo/v10_2_audio/dsp/project_static_dsp.c`) já zera a posição de interpolação no KON, com o
atraso do hardware. O bug achado no `dsp.c` do Mario não existe aqui.

Se quiser medir: os cenários de `kit/snes/testes/som/dsp_sintetico.c` foram escritos para a API do `dsp.c` do
Mario. Para usar no RnRR, é preciso uma ponte pequena (`dsp_write` → escrita de registrador do DSP dele;
`dsp_cycle` → uma amostra).

## 4. Não fazer

- **480p 704×480 pelo `gsKit_hires`:** libera 1,2 MB de VRAM, mas trava com o desenho pelo GS e cai a 14
  quadros/s com o do EE (teste de 04/12).
- **"Sem limpar a tela":** sem ganho medido (59,6 quadros/s nos dois).

## Ferramentas de teste (kit 0.16.0)

`kit/snes/testes/README.md`: ROMs de teste contra o Mesen e som contra o hardware. A suíte usa o `snes/` do
Mario, não o núcleo do RnRR. Para o RnRR serve de referência (Mesen) e para medir o DSP com a ponte do item 3.

## Pesquisa de SNES de 04/12/2026 (relatório: `Playstation 2/_ESTUDO/estudos/pesquisa-snes-dev-2026-12-04.md`)

Cópias no PC, só leitura: `~/estudos/iaddis_SNESticle`, `~/estudos/RetroPortingToolKit_snesrecomp`,
`~/estudos/fulalas_RNRR`. O agente deste port decide o que vale; antes de copiar código, ver a licença.

- **SNESticle** (MIT, emulador de SNES feito para o PS2, 2004): em `SNESticle/Source/ps2/` está como o autor
  fez a **mistura de cores do SNES no GS** (`snppublend_gs.cpp`), a mesma mistura com as instruções de 128 bits
  do EE (`snppublend_mm.cpp`), as janelas com 128 bits (`snmask128.cpp`) e uma conversão de formato no **VU1**
  (`convert_vu1.dsm`). É a única referência pronta de PPU do SNES no hardware do PS2; MIT deixa reaproveitar
  código com o aviso de copyright.
- **Outra recompilação do RnRR** (fulalas/RockNRollRacingSNESRecomp, em cima do snesrecomp; PolyForm
  Noncommercial): a nossa vem da de Junior-Jones (zlib; sem novidade no repositório dela, continua no `84fe9a7`).
  Para comparar com o nosso port:
  1. **16:9 nas corridas** com o placar preso nas bordas e menus/título em 4:3 (`src/rnrr_display.c`,
     1.143 linhas) e o controle do que aparece nas margens (`src/rnrr_ws_cull.h`; em 32:9 carros "aparecem do
     nada" nas pontas). Conferir se o nosso 16:9 tem os mesmos problemas de borda.
  2. **Lógica da corrida a 30 por segundo** em vez de 20 (`src/rnrr_fps30_patch.h`: 17 trocas de bytes na ROM,
     ligado por padrão, com "overclock" de 150%). No nosso port o código já é C gerado: só servem as trocas que
     caem em dados; o resto teria de ser refeito no C. Medir antes o custo no EE (a corrida já é a parte pesada).
  3. **Interpolação de movimento** (fundo e sprites entre os passos da lógica; custa 1 quadro de atraso).
  4. **MSU-1** (`src/rnrr_msu.c`): música em qualidade de CD trazida pelo jogador; no PS2 seria tocar um arquivo
     do pendrive no lugar da música do SPC (opcional).
