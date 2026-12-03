/* irx_lista.h - os modulos do IOP que vao embutidos no ELF (bin2c), num lugar so
 * (desembaracar D, 03/12/2026). Antes a lista estava no testes/compilar_port_ps2.sh (o laco do
 * bin2c) e no ps2/main.c (DECLARE_DRIVER), sem nada ligando as duas.
 *   - o main.c declara <nome>_irx e size_<nome>_irx de cada um;
 *   - o compilar_port_ps2.sh le as linhas X(...) daqui (na ordem: ela e a ordem de ligacao).
 * Origem: o do PS2SDK (iop/irx/<nome>.irx), menos o audsrv, que sai de ps2/audsrv.
 * Mudar a ordem muda o lugar dos dados no ELF (o .irx fica no .data).
 * desembaracar C (kit 0.9.3): sairam sio2man, padman, mcman e mcserv (reserva para BIOS sem os modulos X;
 * o controle e o cartao agora vem do kit, que cai nos rom0:SIO2MAN/PADMAN/MCMAN/MCSERV). */
#ifndef RNRR_IRX_LISTA_H
#define RNRR_IRX_LISTA_H

#define RNRR_IRX_LISTA(X) \
    X(bdm)                \
    X(bdmfs_fatfs)        \
    X(usbd)               \
    X(usbmass_bd)         \
    X(freesd)             \
    X(audsrv)

#endif
