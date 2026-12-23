# Midnight Club: L.A. Remix native, built on the AntStation Toolkit's PSP layer, pinned as the submodule third_party/antstation
# (v0.13.0). Midnight Club's own parts: game/ (hooks, its renderer passes, settings rows, test aids, MC3 features) and config/
# (translator patches and hooks). Moving to a newer toolkit is moving the pin, then running the checks again. The ELF is the
# player's own copy (never in git).
BIN   = mclr
ELF  ?= $(HOME)/.local/share/mclr-native/elf/EBOOT.elf
SHARE = $(HOME)/.local/share/mclr-native
NAME  = Midnight Club: L.A. Remix
ANTSTATION ?= third_party/antstation
PSP_THIRD  ?= $(CURDIR)/third_party
# MC3's city light colours (20 MB, values only: see DESIGN.md), copied into the build folder
CITYLIGHT ?= game/citylight.bin
O ?= build
GAME_CFLAGS = -include game/mclr.h -DCITYLIGHT_BIN='"$(O)/citylight.bin"'
include $(ANTSTATION)/psp/psp.mk
$(O)/citylight.bin: $(CITYLIGHT)
	@mkdir -p $(O)
	cp $< $@
$(O)/game/citylight.o: $(O)/citylight.bin

# the objects the download's libruntime.a holds (tools/release/linux.sh): the toolkit's runtime with its shared and AntTools
# parts, and game/; the player's computer links them with the game it translates
shipped-objs:
	@echo $(RT_OBJ) $(GAME_OBJ)
