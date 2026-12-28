# Banc de simulation du module noyau (hôte x86_64). Ne charge aucun module.
#   make simtest      depuis la racine du projet
#   make V=1 test     ici, journal affiché au lieu d'être écrit dans build/journal.txt
ROOT   := ../..
CC     := gcc
B      := build
SAN    := -fsanitize=address -fsanitize-recover=address
# Options proches de celles du noyau arm64 ; les accès aux champs de bits volatils font 32 bits.
MODFLAGS := -std=gnu11 -O2 -g -Iinclude -fno-strict-aliasing -funsigned-char -fno-builtin \
            -fstrict-volatile-bitfields $(SAN) \
            -Wall -Wno-unused-variable
SIMFLAGS := -std=gnu11 -O1 -g -Wall -Wextra
MODSRC := piSMI gpio smi dma
OBJ    := $(MODSRC:%=$(B)/mod_%.o) $(B)/noyau.o $(B)/test_module.o $(B)/materiel.o

test: $(B)/test_module
	@$(if $(V),./$<,./$< 2>$(B)/journal.txt; r=$$?; echo "Journal : outils/simu/$(B)/journal.txt"; exit $$r)

$(B)/test_module: $(OBJ)
	$(CC) $(SAN) $^ -o $@
$(B)/mod_%.o: $(ROOT)/src/%.c $(wildcard $(ROOT)/inc/*.h) include/sim_noyau.h Makefile | $(B)
	$(CC) $(MODFLAGS) -c $< -o $@
$(B)/noyau.o $(B)/test_module.o: $(B)/%.o: %.c sim.h include/sim_noyau.h $(wildcard $(ROOT)/inc/*.h) Makefile | $(B)
	$(CC) $(SIMFLAGS) -Iinclude -c $< -o $@
$(B)/materiel.o: materiel.c sim.h Makefile | $(B)
	$(CC) $(SIMFLAGS) -c $< -o $@
$(B):
	mkdir -p $@
clean:
	rm -rf $(B)
.PHONY: test clean
