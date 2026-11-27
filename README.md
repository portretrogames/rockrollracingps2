# Rock n' Roll Racing PS2 — Retrogames

Port nativo do **Rock n' Roll Racing** (SNES, USA) para o PlayStation 2, sem emulador de
CPU: o código do jogo já traduzido para C pela recompilação estática de Junior-Jones
(`Rock-N-Roll-Racing-SNES-Static-Recomp`, licença zlib) é compilado para o EE do PS2.

Projeto gratuito, feito por fãs, pela Retrogames Patos de Minas. **O jogo não vem junto:**
é preciso a sua cópia da ROM (USA, sem cabeçalho, 1.048.576 bytes, SHA-256
`9d721753301278325c851f1843d669a697aed757dcf6495a31fc31ddf664b182`).

## Situação

Fase v1 (27/11/2026): núcleo leve em `nucleo/` — o mesmo jogo, bit a bit (CRC de imagem e
som iguais aos da base), 4-6× mais rápido no PS2 real (264 ms por quadro no começo, 198 ms
no título; era 1.213 ms). Ainda falta ~6× para 30 imagens por segundo, e a camada do PS2
(vídeo, som, controle) ainda não existe: por enquanto só o bench roda no console.

## Pastas

- `nucleo/` — o `runtime/` da base com as mudanças do port (`nucleo/ORIGEM.md`).
- `testes/bench_pc.c` — roda o núcleo sem tela (PC ou PS2), mede o tempo por quadro e por
  parte (`-DRNRR_PERFIL`), CRC da imagem e do som, grava PPM.
- `testes/compilar_bench_pc.sh`, `testes/compilar_bench_ps2.sh` — compilam o bench (`BASE=1`
  usa o runtime original, para comparar).
- `testes/medir_ps2.sh` — mede no PS2 da bancada (liga, abre o PS2LINK, roda, desliga).
- `testes/abrir_ps2link_mc0.sh` — abre o PS2LINK do Memory Card no PS2 da bancada.
- `referencia/` — a base (terceiros), fora do git.

## Créditos

- Junior-Jones — recompilação estática do Rock n' Roll Racing (zlib).
- Snes9x/byuu — referência do gerador do SPC700 (veja `SNES9X-LICENSE.txt` da base).
- PS2SDK, gsKit e ps2dev.
- Rock n' Roll Racing © 1993 Interplay Productions / Silicon & Synapse (hoje Blizzard).
