#!/bin/bash
# So por compatibilidade (desembaracar E, 03/12/2026): o script oficial e o do kit,
# kit/ferramentas/bancada/abrir_ps2link_mc0.sh, que le o IP do PS2 e a posicao do PS2LINK do
# ~/.config/retrogames/bancada.conf. Antes este tinha o IP e a posicao fixos (a mesma copia que
# foi para o kit). Os scripts do port (rodar_port_ps2.sh, medir_ps2.sh) ja chamam o do kit.
exec bash "$(cd "$(dirname "$0")/.." && pwd)/kit/ferramentas/bancada/abrir_ps2link_mc0.sh" "$@"
