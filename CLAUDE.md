# CLAUDE.md — Rock n' Roll Racing, port SNES → PS2 (ID homebrew do OPL: `RNRR_000.01`, mesmo padrão do `SMWG_000.01` do Mario), Retrogames

Este arquivo tem só o que é estável (arquitetura, regras, comandos, ciclo de trabalho).
O estado do projeto (versão atual, medidas, bugs abertos, o que foi testado onde) fica em
`../INSTRUÇÕES IA/LEIA-PRIMEIRO.md`; os erros já vistos e corrigidos, em
`../INSTRUÇÕES IA/erros/CATALOGO-DE-ERROS.md`. Regras do time (Copilot, revisores,
nunca apagar sem perguntar, bancada): `~/PROJETOS/CLAUDE.md`. A lista das mudanças no
núcleo e a regra do CRC: `nucleo/ORIGEM.md`. Não existe `CHECKLISTS.md` neste port ainda.

## Sobre o projeto
<!-- O revisar.sh manda esta seção (até o próximo "## ") aos revisores: mantenha curta. -->
- **Dono:** Guilherme (Retrogames Patos de Minas). Publicado como Retrogames (`portretrogames`).
- **Base:** recompilação estática de Junior-Jones (`Rock-N-Roll-Racing-SNES-Static-Recomp`,
  v1.0.0, commit `84fe9a7`, licença zlib; clone em `referencia/rnrr-recomp`, fora do git).
  O 65816 e o SPC700 do jogo já vêm traduzidos para C/C++ (`generated/current/v10_2`, lido
  da `referencia/`, nunca copiado nem editado). O hardware do SNES (PPU, DMA/HDMA, S-DSP,
  relógio) é o `runtime/` da base, copiado para `nucleo/` com as mudanças do port, todas
  marcadas `PS2:` no comentário.
- **Estado do backend PS2:** a camada do PS2 (vídeo gsKit, som audsrv, libpad, pendrive/Memory
  Card, telas) está em `Codigo/ps2/`, tirada da `Biblioteca` do port do Mario
  (`SNES/Super Mario World/Codigo/Biblioteca`, v0.13.3; origem de cada arquivo em
  `ps2/LEIA-ME.md`). `ps2/jogo.c` é a ponte com o núcleo. Compila com
  `testes/compilar_port_ps2.sh`; testada no PCSX2, ainda não no console.
- **Laço do 65816: exceção declarada (decisão do Guilherme, 02/12/2026).** Desde a v4k quase toda
  a lógica do jogo passa pelo laço `nucleo/quadro_cpu.inc` (lê a instrução da ROM e executa por
  `switch`: na corrida ~5.800 instruções do 65816 por quadro, ~174 pelo código recompilado). Pela
  regra da casa isso é interpretar o jogo, mas é o que dá 60 imagens/s e foi conferido contra o
  código recompilado (0 diferenças em 104 milhões de instruções). **Fica assim** até aparecer um
  caminho medido como melhor (mesmos 60 imagens/s ou mais, sem interpretar). Não remover nem
  desligar (`-DRNRR_SEM_CPU_LACO`) por padrão. Não levar o laço para o kit
  (`_ESTUDO/ESTUDO_KIT_SNES.md`, seção 5).
- **Camada SNES no kit (02/12/2026):** abertura, AJUSTES, ROM/pendrive/Memory Card (`files.c`),
  trapaças, reamostragem e `compat/ints.h` saíram de `ps2/` para `kit/snes/` (base
  `PORT RETROGAMES/PS2/ps2-port-kit` 0.6.0; `kit/` é **cópia**, origem em `kit/ORIGEM.txt`).
  Nomes `rnrr_*` dessas partes viraram `ksnes_*`; o que é do jogo (pastas, ROM e CRC, títulos,
  ícone) está em `ps2/jogo_snes.h`. Mudança nessas partes: na base, depois
  `../../../ps2-port-kit/ferramentas/sincronizar.sh --sem-ps1 kit` e commit da cópia; editar
  `kit/` direto faz o `check.sh` falhar. Em `ps2/` ficaram `main.c`, `gs_ps2.c`, `jogo.c`,
  `som_spu2.c`, `log.h`, `audsrv/` (com as vozes do SNES), ícone, ferramentas e licenças.
  Na mudança, `RNRR.ELF`, `RNRR_LOG.ELF` e o build `SOM_SPU2=1` saíram idênticos.
- **Duas versões do ELF, sempre** (pedido do Guilherme, 02/12/2026): `RNRR.ELF` sem log (vai no
  pacote) e `RNRR_LOG.ELF` com log e ferramentas de teste (bancada). Na camada `ps2/`, mensagem
  é `LOG(...)` (`ps2/log.h`), nunca `printf`; ferramenta de teste fica em `#ifdef RNRR_COM_LOG`.
- **Pacote:** `bash pacote/montar_pacote.sh vX.Y` → `../PACOTE/RNRR_PS2_vX.Y.zip`. Segue o padrão do Mario: pasta
  `APPS/RNRR/` no pendrive com `RNRR.ELF` + a ROM do usuário `RNRR.SFC` (ou o .zip; 1.048.576
  bytes, sem cabeçalho, LoROM), lida em tempo de execução e conferida pelo tamanho e pelo CRC32
  `7D06F473` antes de rodar (`ps2/arquivos/files.c`, como o Mario; o SHA-256 está no LEIA-PRIMEIRO). A ROM nunca vai no pacote. ISO de teste só no PC do dono, com o ID `RNRR_000.01`.
  A saída de teste fica em `../ELF OU ISO TESTE/APPS/RNRR/` (LEIA-PRIMEIRO).
- **Para os revisores, nesta ordem (só defeito real; sem estilo; categoria sem achado =
  "nenhum"):** núcleo que deixa de ser igual à base (CRC de imagem/som muda sem
  motivo declarado); atalho de tempo/ciclo do 65816, SPC700 ou DSP que perde evento
  (IRQ H/V, NMI, DMA, portas do APU); ponteiro cru ou acesso desalinhado; DMA desalinhado/cache;
  malloc/pilha grande no laço; `double`/divisão de 64 bits novos em caminho quente;
  guarda removida (`RNRR_CONFERIR`, conferências do índice de corpos); espera de hardware
  sem saída. O que o PCSX2 aceita e o console não pesa mais.

## Limites do PS2 (não extrapolar)
- EE R5900 294,912 MHz, FPU só simples e não-IEEE; divisão de 64 bits (`__udivdi3`) e
  divisão por variável são caras. Cache do EE: 16 KB de instruções e 8 KB de dados, contra
  ~2,6 MB de código gerado e tabelas grandes: reduzir trocas entre 65816, SPC700/DSP e
  desenho conta tanto quanto reduzir instruções.
- RAM: o `bench.elf` de hoje tem 4,8 MB de arquivo (`build/bench_ps2/bench.elf`, com símbolos) e
  carrega a ROM de 1 MB com um `malloc` único na partida (`testes/bench_pc.c`); roda no console
  (medida de 27/11, LEIA-PRIMEIRO). Ainda não há medida de bss e folga do heap: ao criar o `ps2/`,
  medir com `mips64r5900el-ps2-elf-size` e registrar no LEIA-PRIMEIRO; a ROM continua sendo o
  único `malloc` grande, feito uma vez, fora do laço do jogo.
- Pendrive: ~250 KB/s, ~160 setores/s no máximo (valor geral da bancada; este port ainda
  não tem música em fluxo).
- Alvo: 60 passos de jogo por segundo; meta de tela hoje: 33 ms por quadro na corrida
  (30 imagens/s). Números medidos ficam no LEIA-PRIMEIRO; o perfil (`RNRR_PERFIL`) custa
  ~10% e o ELF com log distorce o tempo.

## Regras
1. **Leia antes de mexer** no LEIA-PRIMEIRO e no catálogo de erros; ao corrigir um erro
   novo, acrescente uma linha no catálogo.
2. **Nada do jogo no git nem no pacote:** ROM (`.sfc`/`.smc`/`.zip`), `.srm`, `*.elf`,
   `build/`, `.ppm`, logs, `referencia/`, `revisoes/`. Para o bench no PS2 a ROM é copiada
   para `build/bench_ps2/rom.sfc` (fora do git) e apagada depois. `git status` antes de
   cada commit.
3. **Licença:** o núcleo é zlib (`THIRD-PARTY-NOTICES.txt` da base); o gerador do SPC700 usa
   Snes9x/byuu como referência (`nucleo/v10_2_audio/SNES9X-LICENSE.txt`: não comercial; o port
   é gratuito). Conferir de novo antes da primeira release.
   **Decisão:** os arquivos nossos (`testes/`, `ps2/`, scripts) são zlib, igual à base, e o port é
   gratuito (exigência do Snes9x/byuu). `LICENSE` (zlib) e `THIRD-PARTY-NOTICES.txt` (base +
   `SNES9X-LICENSE.txt`) estão na raiz e o `pacote/montar_pacote.sh` os põe no pacote.
4. **Português do Brasil** em tudo: respostas, resumos, tabelas, relatórios, mensagens no meio do trabalho, comentários e mensagens de commit. Nunca em inglês, mesmo depois de ler material em inglês.
5. **Tipos no EE:** `long` e ponteiros têm 64 bits no EE; em structs que espelham dados do
   SNES/da base use `int32_t`/`uint32_t`/`int16_t`.
6. **O PCSX2 perdoa o que o console não perdoa:** acesso desalinhado, endereço fora da RAM,
   RAM não zerada, IRX com tamanho desalinhado, arredondamento de UV no GS. O que for de
   hardware ou de tempo se confirma na bancada.
7. **DMA/GS:** buffers alinhados a 16 bytes e cache escrita antes do envio (quando a camada
   do PS2 existir).
8. **Desempenho:** nada de `malloc` nem pilha grande no laço do jogo; tempo se mede no
   console, nunca só no PC (o PC não representa o EE: catálogo D3).
9. **O jogo tem de ficar igual à base (regra do CRC):** toda mudança no `nucleo/` mantém, no
   `bench_pc` com 7.200 quadros sem botão, imagem `D53C3CC4` e som `6595B005` (iguais a
   `BASE=1`); em 400 quadros, `5D420C16` e `9003AD58` (PC e PS2). Exceção só por decisão do
   Guilherme (ex.: tempo por instrução em vez de por acesso, que muda o CRC), registrada em
   `ORIGEM.md` e no LEIA-PRIMEIRO.
10. **Código de terceiros:** `referencia/` nunca é editada nem publicada. Mudança na base vai
    como mudança marcada `PS2:` no `nucleo/` (com a opção `-DRNRR_...` que volta ao original,
    quando existir). Conferências (`RNRR_CONFERIR`, o "certificado de eventos") não se
    afrouxam para ganhar tempo: os caminhos rápidos ficam desligados sob `RNRR_CONFERIR`.
11. **Flags:** o padrão do bench é `-O3` (`OPT=` muda); não trocar flag para calar aviso. A base
    compila sem avisos (`-w`) e o código nosso (`testes/`) com `-Wall -Wextra`.
12. **Diga onde testou:** PC, PCSX2, rede (`host:`/PS2LINK) ou pendrive real; hoje só há medida
    no PS2 real via PS2LINK.
13. **Não invente API:** confira a assinatura em `$PS2SDK/ee/include` antes de usar.
14. **Flags de diagnóstico** (`RNRR_PERFIL`, `RNRR_PERFIL_INSTR`, `RNRR_CONTADORES`,
    `RNRR_CONFERIR`, `RNRR_CONTA_LENTOS`, `RNRR_CALLGRIND`) nunca no pacote. O script de
    pacote ainda não existe; quando existir, deve compilar sem `OPT`/`PG`/`BASE` do ambiente e sem
    nenhuma dessas flags, e recusar o ELF se alguma estiver ligada. Flag nova entra nesta lista e
    no `check.sh` (que já zera `OPT`, `PG` e `BASE`).
15. **Bancada:** um `ps2ctl` por vez; nunca `pkill -f` com texto que está no próprio comando
    (catálogo B3/B4); contadores do EE em "ciclos" só em poucos quadros (catálogo B6).
16. **Sempre comparar com o jogo num emulador de Super Nintendo** (pedido do Guilherme, 29/11/2026):
    imagem (cores, tamanho, proporção), velocidade e som do port no PS2 se conferem contra o mesmo
    momento do jogo no emulador (o Mesen está em `~/.local/bin/mesen`), não só contra o bench do PC.
    Fotos do Mesen em quadros escolhidos: `bash testes/mesen_fotos.sh <pasta> 2400 2700` (sem janela;
    o Mesen também tem trace logger, visualizador de eventos, memória e profiler para estudar o jogo).
    O teste do GS no PC (`gs/gs_pc.c`) não pega erro das CLUTs do GS (o HUD lilás da v3x passou nele).

## Comandos (dentro de `Codigo/`)
- **Bench no PC:** `bash testes/compilar_bench_pc.sh` → `build/bench_pc/bench` (`PG=1` gprof;
  `BASE=1` runtime original; `OPT="..."`). Rodar:
  `build/bench_pc/bench "../ROM/Rock N' Roll Racing (USA).sfc" 7200 [pasta_ppm|-] [roteiro|-] [medir_desde]`.
- **Bench no PS2:** `bash testes/compilar_bench_ps2.sh` → `build/bench_ps2/bench.elf`
  (`BASE=1`, `OPT`, `JOBS`).
- **Medir no PS2 da bancada:** `bash testes/medir_ps2.sh 400 <rótulo> 300` (liga, abre o PS2LINK,
  mede quadros 300-400, apaga a ROM de `build/` e desliga; `DEIXAR_LIGADO=1` para várias
  medidas). Saída em `../ELF OU ISO TESTE/resultados_video/bench_<data>_<rótulo>.txt`; o bench
  termina com `fim do bench: OK` ou `ERRO`. PS2LINK do Memory Card: `bash testes/abrir_ps2link_mc0.sh`.
- **Perfil:** `OPT="-O3 -DRNRR_PERFIL"` (por parte; no EE conta ciclos do Count);
  `-DRNRR_CONTADORES -DEVENTO0=n -DEVENTO1=n` (PCR0/PCR1); `-DRNRR_PERFIL_INSTR`; callgrind no
  PC com `OPT="-O3 -g -DRNRR_CALLGRIND"` (detalhes no LEIA-PRIMEIRO).
- **Geradores (rodam na compilação do bench):** `testes/gerar_indice_corpos.py`,
  `testes/gerar_smp_por_opcode.py`; lista de fontes em `testes/fontes_nucleo.sh`.
- **Verificação rápida:** `./check.sh` (build do bench PC e PS2 com flags de diagnóstico zeradas +
  CRC da regra 9 em 400 e 7.200 quadros + `git status` com arquivos proibidos); `./check.sh rapido`
  só confere os 400 quadros; `SEM_PS2=1` pula o build do PS2. Sai com código != 0 se algo falhar.
  Não cobre tempo nem CRC no console (`testes/medir_ps2.sh`).
- **PCSX2:** ainda não existe script. Decisão: só entra com a camada `ps2/` (hoje o bench não tem
  vídeo nem som); então copiar o fluxo do Mario (`pcsx2_auto.py`, `testes/video_pcsx2/`) e usar só
  para fluxo, nunca para tempo nem hardware (regra 6).
- **Pacote:** ainda não existe; ver "Pacote" acima. Quando existir, o script de pacote vai em
  `testes/` e deve rodar o `check.sh` antes.
- **Revisão:** `~/PROJETOS/revisar.sh HEAD~1` → `revisoes/<data>-completa.md` (o LEIA-PRIMEIRO
  cita `~/PROJETOS/_BACKUPS/revisar.sh`: conferir qual é o certo). Arquivo novo só entra com
  `git add -N` antes.

## Ciclo de cada tarefa
1. Ler os arquivos envolvidos, `nucleo/ORIGEM.md` e o catálogo de erros.
2. Plano curto (até 5 itens), os 2 maiores riscos e o que está sendo assumido.
3. Mudança pequena e no lugar certo (`nucleo/`, `testes/`, depois `ps2/`), marcada `PS2:`.
4. Compilar PC e PS2, conferir o CRC (regra 9) no PC e no console; medir no console o que
   for de desempenho.
5. Commit (português, com as linhas de coautoria), `revisar.sh HEAD~1`, conferir cada achado
   (descartados com o motivo).
6. Atualizar o LEIA-PRIMEIRO (e o catálogo, se foi erro; versão nova também em `ORIGEM.md`) e
   reportar: o que mudou, onde foi testado (PC ou console) e a medida antes/depois.

## Pendências dos estudos de SNES (04/12/2026)
Ver `docs/PENDENCIAS_ESTUDOS_SNES.md`: avisos dentro da área segura da TV (`draw_notice`), VRAM conferida no `check.sh` (`kit/ferramentas/vram_orcamento.py`), o que não fazer (480p 704). Stick e save relido já feitos (kit 0.15.0). Ferramentas de teste: `kit/snes/testes/` (kit 0.16.0).

## Ferramentas comuns (03/12/2026)
Use o que está em "Ferramentas do time" no `PORT RETROGAMES/CLAUDE.md`: `rgforge` (PCSX2 e console com veredito), monitor do kit (`KIT_MARCA`, `rgmon.py`), PCSX2/DuckStation com MCP e as skills `rg-*`.
- **Monitor aqui:** o port não usa o `kit.mk`: compilar `kit/src/monitor.c` e embutir os IRX de rede + `kit/iop/rgmon` como na seção "Monitor" do `kit/kit.mk`. Primeiro uso sugerido: marcar o laço do 65816 (v4k), PPU→GS e som.
- **Recompilação:** estudo em `_ESTUDO/estudos/criacoes/recomp65816` (skill `rg-snes-recomp`). O laço do interpretador continua sendo o caminho do port (decisão do usuário); recompilar só como acelerador de funções quentes, se a medida pedir.

## Pendências do kit (04/12/2026)
Ver `docs/PENDENCIAS_KIT.md`: testes na bancada nos modos de vídeo padrão (480p 4:3, 480p 16:9, 240p 4:3 pelo log; 480i só para a foto do 240p — kit 0.17.0).
