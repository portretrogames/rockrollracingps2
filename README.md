# Rock n' Roll Racing PS2 — Retrogames

Port nativo do **Rock n' Roll Racing** (SNES, USA) para o PlayStation 2, sem emulador de
CPU: o código do jogo já traduzido para C pela recompilação estática de Junior-Jones
(`Rock-N-Roll-Racing-SNES-Static-Recomp`, licença zlib) é compilado para o EE do PS2.

Projeto gratuito, feito por fãs, pela Retrogames Patos de Minas. **O jogo não vem junto:**
é preciso a sua cópia da ROM (USA, sem cabeçalho, 1.048.576 bytes, SHA-256
`9d721753301278325c851f1843d669a697aed757dcf6495a31fc31ddf664b182`).

## Situação

v0.1 beta (02/12/2026): o jogo roda inteiro no PS2 (240p/480p, 4:3 ou 16:9, som do SNES),
com tradução PT-BR (dinheiro em R$), tela AJUSTES, trapaças (`TRAPACAS.TXT`), ícone do
Memory Card e imagens do OPL próprios. A imagem e o som conferem com a base (CRC). O
histórico das versões do núcleo está em `nucleo/ORIGEM.md`.

Pacote: `bash pacote/montar_pacote.sh v0.1` gera `../PACOTE/RNRR_PS2_v0.1.zip` (ELF,
`title.cfg`, `TRAPACAS.TXT`, pasta `ART`, `LEIA-ME.txt` e licenças; nunca a ROM).

## Site e fotos

Site: <https://portretrogames.github.io/rockrollracingps2/> (pasta `site/`, publicado pelo
`.github/workflows/pages.yml` a cada mudança em `site/` e a cada release).

As fotos da galeria são as imagens da pasta `site/fotos/`: a ordem é a do número da frente
do nome e a legenda é o resto do nome ("03 Escolha do piloto.png"). A primeira vai também no
topo da página. Para trocar as fotos, escolha um dos jeitos:

- **Pelo GitHub (sem instalar nada):** abra a pasta `site/fotos`, *Add file → Upload files*,
  arraste as imagens já com o nome certo e confirme. Para tirar uma, abra o arquivo e apague.
- **Pelo PC:** `bash site/novas_fotos.sh imagem.png "Legenda" --enviar` (ajusta o tamanho,
  numera, faz o commit só das fotos e envia). `--ver` mostra a página no navegador antes.

Em 1 ou 2 minutos o site se atualiza sozinho.

## Pastas

- `nucleo/` — o `runtime/` da base com as mudanças do port (`nucleo/ORIGEM.md`).
- `ps2/` — camada do PS2 (vídeo, som, controle, pendrive/Memory Card, telas); veja
  `ps2/LEIA-ME.md`. `ptbr/` — tradução PT-BR. `pacote/` — arquivos e script do pacote.
- `testes/bench_pc.c` — roda o núcleo sem tela (PC ou PS2), mede o tempo por quadro e por
  parte (`-DRNRR_PERFIL`), CRC da imagem e do som, grava PPM.
- `testes/compilar_bench_pc.sh`, `testes/compilar_bench_ps2.sh` — compilam o bench (`BASE=1`
  usa o runtime original, para comparar).
- `testes/medir_ps2.sh` — mede no PS2 da bancada (liga, abre o PS2LINK, roda, desliga).
- `testes/abrir_ps2link_mc0.sh` — abre o PS2LINK do Memory Card no PS2 da bancada.
- `referencia/` — a base (terceiros), fora do git.

## Créditos

- Port, tradução e arte própria: Retrogames Patos de Minas (zlib, `LICENSE`; terceiros em
  `THIRD-PARTY-NOTICES.txt`). Gratuito: a licença do Snes9x/byuu proíbe vender.
- Junior-Jones — recompilação estática do Rock n' Roll Racing (zlib).
- Snes9x/byuu — referência do gerador do SPC700 (veja `SNES9X-LICENSE.txt` da base).
- PS2SDK, gsKit e ps2dev.
- Rock n' Roll Racing © 1993 Interplay Productions / Silicon & Synapse (hoje Blizzard).
