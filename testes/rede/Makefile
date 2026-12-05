# Teste de rede do online (etapa 1): build/rede/teste_rede.elf
# Compilar: rgforge compilar testes/rede     (ou: make -C testes/rede, com o ambiente do ps2dev)
EE_BIN = ../../build/rede/teste_rede.elf
EE_OBJS = teste_rede.o ws.o rede.o DEV9_irx.o NETMAN_irx.o SMAP_irx.o
EE_LIBS = -lnetman -lps2ip -ldebug -lpatches
EE_CFLAGS += -std=gnu11 -Wall -Wextra -O2

all: $(EE_BIN)

$(EE_BIN): | dirbuild
dirbuild:
	mkdir -p ../../build/rede

ws.o: ../../ps2/rede/ws.c ../../ps2/rede/ws.h
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -c $< -o $@

rede.o: ../../ps2/rede/rede.c ../../ps2/rede/rede.h
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -c $< -o $@

DEV9_irx.c: $(PS2SDK)/iop/irx/ps2dev9.irx
	bin2c $< $@ DEV9_irx
NETMAN_irx.c: $(PS2SDK)/iop/irx/netman.irx
	bin2c $< $@ NETMAN_irx
SMAP_irx.c: $(PS2SDK)/iop/irx/smap.irx
	bin2c $< $@ SMAP_irx

clean:
	rm -f $(EE_BIN) $(EE_OBJS) DEV9_irx.c NETMAN_irx.c SMAP_irx.c

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
