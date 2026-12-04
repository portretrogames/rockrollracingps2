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
