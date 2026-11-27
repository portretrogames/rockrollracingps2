# Rock n' Roll Racing PS2 — Retrogames

Port nativo do **Rock n' Roll Racing** (SNES, USA) para o PlayStation 2, sem emulador de
CPU: o código do jogo já traduzido para C pela recompilação estática de Junior-Jones
(`Rock-N-Roll-Racing-SNES-Static-Recomp`, licença zlib) é compilado para o EE do PS2.

Projeto gratuito, feito por fãs, pela Retrogames Patos de Minas. **O jogo não vem junto:**
é preciso a sua cópia da ROM (USA, sem cabeçalho, 1.048.576 bytes, SHA-256
`9d721753301278325c851f1843d669a697aed757dcf6495a31fc31ddf664b182`).

## Situação

Fase v0 (estudo de viabilidade, 27/11/2026): o núcleo roda no PC e no PS2 real com
resultado idêntico (mesmo CRC de imagem e som), mas no PS2 ainda está ~73× mais lento que o
necessário (1.213 ms por quadro). Próximo passo: versão leve do núcleo para o
PS2. Detalhes para quem for mexer no código: `INSTRUÇÕES IA/LEIA-PRIMEIRO.md` (fora do
repositório, na pasta do projeto).

## Pastas

- `testes/bench_pc.c` — roda o núcleo sem tela (PC ou PS2), mede o tempo por quadro, CRC
  da imagem e do som, grava PPM.
- `testes/compilar_bench_ps2.sh` — compila o bench para o PS2 (ps2dev).
- `testes/abrir_ps2link_mc0.sh` — abre o PS2LINK do Memory Card no PS2 da bancada.
- `referencia/` — a base (terceiros), fora do git.

## Créditos

- Junior-Jones — recompilação estática do Rock n' Roll Racing (zlib).
- Snes9x/byuu — referência do gerador do SPC700 (veja `SNES9X-LICENSE.txt` da base).
- PS2SDK, gsKit e ps2dev.
- Rock n' Roll Racing © 1993 Interplay Productions / Silicon & Synapse (hoje Blizzard).
