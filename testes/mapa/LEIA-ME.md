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
