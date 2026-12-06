# ps2/ — camada do PS2 do port Rock n' Roll Racing (RNRR)

> **02/12/2026:** `abertura/`, `ajustes/`, `arquivos/files.*`, `compat/`, `trapacas.*` e
> `reamostra.*` foram para a camada SNES do kit (`kit/snes/`, ps2-port-kit 0.6.0), com os
> nomes `rnrr_*` → `ksnes_*` e o que é do jogo em `jogo_snes.h`. A tabela abaixo conta a
> origem deles; mudanças agora se fazem na base (`kit/snes/README.md`).

Cópias tiradas da `Biblioteca` do port do Super Mario World (`SNES/Super Mario World/Codigo/Biblioteca`),
que por sua vez vem do **port do Mario v0.13.3**, e adaptadas ao RNRR em 27/11/2026.
A Biblioteca continua como original: quando mudar lá, compare com cá.
Prefixos trocados: `smw_` / `SMW_` / `Smw` → `rnrr_` / `RNRR_` / `Rnrr`.

Copiado e adaptado pelo Copilot (27/11/2026); `jogo.c`/`jogo.h` (a ponte com o `nucleo/`) e o
script de compilação são do Claude; todos conferidos pelo Claude.
Compilar: `bash testes/compilar_port_ps2.sh` (saída em `../ELF OU ISO TESTE/APPS/RNRR/`: sempre as
duas versões, `RNRR.ELF` sem log — a do pacote — e `RNRR_LOG.ELF` com log, medidor L2+R2+Triângulo
e troca GS/EE L2+R2+L1, usada pela bancada; veja `log.h`. Mensagem nova: `LOG(...)`, nunca `printf`;
`VERSAO=...` muda o texto da versão).

## O que tem aqui

| Pasta | De onde veio | O que faz | O que mudou em relação ao Mario |
|---|---|---|---|
| `main.c` | `main.c` do Mario v0.13.3 (no git do Mario, commit `d4f4890`) | Partida: drivers do IOP, vídeo (240p/480p com 1280 colunas, compat 512/640; o 480i só no teste da bancada; modo fixo nos testes por `-DKIT_TESTE_VIDEO`, kit 0.17), som (audsrv a 48 kHz, reamostrado no EE; 32 kHz só no `SOM_SPU2=1`), controles, tela AJUSTES, trapaças, abertura e o laço do jogo (ritmo pelo som: espera quando adiantado, pula desenhos quando atrasado). | O jogo vem de `jogo.h`; sem save de jogo, sem tela larga do motor (16:9 = imagem 4:3 nos 3/4 do meio), som do tamanho que o núcleo entrega, a ROM não é liberada (o núcleo lê dela), ajustes trocados no jogo gravados por `rnrr_options_flush` no máximo a cada 300 quadros. |
| `jogo.c`, `jogo.h` | novo (papel do `game.c`/`game.h` do Mario) | Liga o `nucleo/` à camada: liga o SNES, roda até o quadro pronto, converte o quadro BGR555 para 32 bits, junta o som e passa os controles. | — Conferido no PC com `testes/teste_jogo_pc.c`: mesmos CRCs de imagem e som do bench (2400 e 7200 quadros). |
| `tema_rnrr.c`, `tema_rnrr.h` | novo (kit 0.21, 06/12/2026) | As telas antes do jogo com a cara do jogo (`kit/tema.h`): roda o jogo do jogador escondido 741 quadros e guarda a tela-título (fundo), a fonte pequena dos menus (letras; acentuadas da tradução, `nucleo/ptbr.c`) e a caveira do cursor do menu (ícone). | Nada do jogo no repositório: tudo sai da ROM na hora. O jogo continua do menu depois da abertura (decisão do Guilherme: religar do zero custaria de novo os ~12 s da captura no PS2). |
| `compat/ints.h` | `Biblioteca/ps2/compat/ints.h` | Tipos inteiros usados pelos módulos. | Só a guarda do cabeçalho (`RNRR_MINIZIP_INTS_H`). |
| `audsrv/` | `Biblioteca/ps2/audsrv/` | Módulo de som do IOP (audsrv do PS2SDK b12f8af, volume do PCM corrigido). Veja `LEIA-ME.txt`. | Código do IOP igual. `Makefile.audsrv` virou `Makefile`; o `LEIA-ME.txt` cita o RNRR. |
| `abertura/` | `Biblioteca/ps2/abertura/` (`intro.c`, `intro.h`, `intro_qr.h`) | Abertura da Retrogames, tela "Apoie o projeto" (QR do Pix), bip e som dos menus, desenho com suavização. | Prefixo `rnrr_`. Título "Rock n' Roll / Racing". O endereço na tela "Apoie" passou a `portretrogames.github.io` (o repositório do RNRR ainda não existe). QR e abertura iguais. |
| `ajustes/` | `Biblioteca/ps2/ajustes/` (`formato.c`, `formato.h`) | Telas AJUSTES (vídeo, tela, suavização, idioma), "Carregando" e "A IMAGEM APARECEU?". | Prefixo e título "ROCK N' ROLL RACING". Tela igual. |
| `arquivos/` | `Biblioteca/ps2/arquivos/` (`files.c`, `files.h`, `smw_icon.h`) | Pendrive e Memory Card: pasta do ELF, ROM `RNRR.SFC` (também em zip) conferida por tamanho (1.048.576) e CRC32 `7D06F473`, ajustes `RNRR.CFG` (Gravador) e `RNRR.OPT` (port), ícone do cartão, arquivos ilegíveis viram `.BAD`. | Sem o save de SRAM (o jogo não tem SRAM; progresso é por senha). `files.h` não depende mais de `game.h`. ROM só sem cabeçalho (o Mario aceitava +512 bytes). O `RNRR.OPT` agora é gravado em etapas (`RNRR.TMP` conferido → `RNRR.OPT` conferido → apaga o TMP; se o TMP é a única cópia boa, grava o OPT primeiro) e tem a linha `crc=` obrigatória (8 dígitos; o `RNRR.CFG` do Gravador não precisa dela). Um TMP quebrado é sobrescrito, não vira `.BAD`. Grava `saida=1280` também. Pasta do cartão `RNRRPS2`. Sem `rnrr_save_error_text` (códigos de erro eram do save). Nova `rnrr_options_flush`. |
| `ferramentas/` | `Biblioteca/ferramentas/` | `gerar_iso.py` (ISO para o OPL, ID `RNRR_000.01`) e `gerar_icone.py` (ícone 3D do Memory Card). | Nomes (`RNRR.ELF`, `RNRR.ZIP`, `RNRR_000.01`). `gerar_icone.py`: rótulo novo (faixa quadriculada, "RNRR", "RACING", "PS2", chamas; letras R, N, A, C, I, G na fonte), marca de versão no `icon.sys`, e grava em `ps2/arquivos/rnrr_icon.h`. Lógica igual. Novo `gerar_art.py`: imagens do OPL na pasta `ART` (COV, ICO, LGO, SCR, BG com os prefixos `RNRR.ELF_`, `RNRR_000.01_` e `ROCK_N_ROLL_RACING_`), arte própria desenhada pelo script (fonte Lato do sistema), sem capa, logotipo nem telas do jogo. |
| `linkfile_rnrr.ld` | `ee/startup/linkfile` do PS2SDK (AFL 2.0) | Linkfile do port (o `compilar_port_ps2.sh` usa este). | v3z: `.ctors` (início dos dados), `.rodata` e `.sbss` em fronteiras de 4 KB, para uma mudança no tamanho do código não mudar a posição dos dados no cache de dados do EE. O resto igual. |
| `licencas/` | `Biblioteca/licencas/` | ps2sdk, gsKit, audsrv (LGPL-2), newlib, zlib, MiniZip, FatFs. | Sem `snesrev` e sem `SMW-PS2-blashy101` (são do motor do Mario). O RNRR precisa dos avisos da base e do Snes9x/byuu (ver `CLAUDE.md`, regra 3). |

## Provisório

- Revisão de 27/11 (Codex + Antigravity), descartados por enquanto (iguais no Mario, que roda no
  console): `card_state` olhar também o `format` do `mcGetInfo` (mudar sem testar um cartão sem
  formatação no console pode deixar todo cartão "sem formatação"); esperas sem limite do
  `SifIopReset`/`SifIopSync` (padrão do PS2SDK, sem como continuar sem o IOP); a meta de fila do
  `som_menu` medida com a primeira leitura do `audsrv_available` (6.820 bytes; testado no Mario,
  catálogo N2); preferir o ajuste mais novo entre pendrive e Memory Card quando o pendrive falha
  ao gravar mas continua legível (precisa de geração no arquivo; caso raro).

- **Ícone do Memory Card** (`arquivos/rnrr_icon.h`, `rnrrps2.icn`): arte própria do port
  (cartucho cinza, rótulo roxo com faixa quadriculada, "RNRR" laranja, "RACING", "PS2" e
  chamas), feita pelo `ferramentas/gerar_icone.py` — não usa a capa nem o logotipo oficiais.
  O jogo regrava o ícone quando o `icon.sys` do cartão é de outra versão (marca `RNRRICO5`)
  e apaga o `smwps2.icn` deixado pelas versões antigas.
- Repositório citado na tela "Apoie o projeto": conferir quando o do RNRR existir.
- Testado no PCSX2 e no console: na bancada pelo PS2LINK (`host:`; aberto assim o `main.c` não
  reinicia o IOP, para o PS2LINK continuar servindo a ROM) e pelo OPL com pendrive (Guilherme).
  O estado de cada versão e as medidas ficam no `INSTRUÇÕES IA/LEIA-PRIMEIRO.md`.
- No PCSX2 o texto da abertura que passa da coluna 256 aparece repetido na esquerda (título e
  linha da versão). As capturas do Mario v0.13.3 no PCSX2 mostram o mesmo; no console o Mario
  sai certo. Conferir no console.
