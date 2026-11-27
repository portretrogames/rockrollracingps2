# Mapa das funções do 65816

`gerar_mapa.py` lê a análise da base (`referencia/rnrr-recomp/generated/current/v10_2/`,
JSON `V10.2-RESET-SCPU-REDISCOVERY` e `V10.2-VECTOR-SCPU-REDISCOVERY`, unidos por contexto)
e monta o mapa das funções do jogo. Só biblioteca padrão do Python 3; roda em segundos.

```
python3 testes/mapa/gerar_mapa.py [--saida build/mapa] [--perfil arquivo.csv]
```

Saída em `build/mapa/` (derivada da ROM: **nunca vai para o git**):

- `funcoes.csv`: uma linha por função (alvos de JSR/JSL e vetores), por endereço.
  Colunas de hardware: `W[...]` = escrita, `R[...]` = leitura (faixas agrupadas).
- `funcoes/F_BBAAAA.txt`: cabeçalho + listagem (bytes, mnemônico, modo, flags dos
  contextos, rótulos `L_BBAAAA:`, destinos `->` de desvio, `=>` de chamadas, acessos a hardware).
- `hardware.csv`: por registrador, instruções que leem/escrevem (no programa todo) e funções que o tocam.
- `resumo.txt`: totais, cobertura, 30 maiores funções, árvore de chamadas de NMI e IRQ
  (profundidade 4) e funções que escrevem nas portas do APU ($2140-$2143).
- Com `--perfil` (CSV `endereco,execucoes`, `BB:AAAA`): `perfil_funcoes.csv` e o top 30 no resumo.

Regras: a função alcança as instruções seguindo `fallthrough`/`branch*`/`jump` sem entrar
em chamadas (pula para a continuação) e parando em RTS/RTL/RTI. Instrução compartilhada
conta, no perfil, na primeira função em ordem de endereço. No perfil, endereço não achado
tenta o espelho LoROM (bit 7 do banco); o que sobra vai em "(fora de funcoes)".

Limites: a cobertura é 100% por construção (toda instrução da análise foi alcançada a
partir de alguma entrada); `00:81BB` (COP/BRK/ABORT) não tem código analisado.

# Mapa do programa de som (SPC700)

`gerar_mapa_som.py` lê `V10.2-SMP-DIRECT-REDISCOVERY.json` e grava em `build/mapa_som/`
(fora do git): `rotinas.csv`, `rotinas/S_AAAA.txt` (listagem) e `resumo.txt` (árvore a partir
de 0400, tabelas de despacho, rotinas que usam as portas $F4-$F7 e o DSP $F2/$F3).

```
python3 testes/mapa/gerar_mapa_som.py [--saida build/mapa_som]
```

# Perfil por endereço

`OPT="-O2 -DRNRR_PERFIL_PC" bash testes/compilar_bench_pc.sh` e
`build/bench_pc/bench ROM 2400 build/perfil_corrida - 2100` gravam
`build/perfil_corrida/perfil_pc.csv` (só os quadros desde o 2100). Recompile sem o define depois.
