# WhiteGate's Deskbar icon for 32-bit RenkuOS (ARCH=x86_gcc2 only): the
# Deskbar there is built with gcc 2 and can't load it from WhiteGate, which
# is not. The gcc 2 driver doesn't find Haiku's glue code by itself: linked
# as the Haiku build links gcc 2 add-ons.
include ../cross.mk
BUILD ?= ../../../build
OBJ = $(BUILD)/deskbar
GCC2_LIB = $(wildcard $(dir $(CROSS_GCC2))../lib/gcc-lib/i586-pc-haiku/*)
GLUE_BEGIN = $(DEVEL)/lib/crti.o $(GCC2_LIB)/crtbeginS.o $(DEVEL)/lib/init_term_dyn.o
GLUE_END = $(GCC2_LIB)/crtendS.o $(DEVEL)/lib/crtn.o
CXXFLAGS = -O2 -fPIC -Wall -Wno-multichar -DWG_DESKBAR_ADDON $(HAIKU_INC) -I$(BUILD)/ui

$(BUILD)/WhiteGate-Deskbar: $(OBJ)/DeskbarView.o $(OBJ)/Words.o $(OBJ)/Client.o $(OBJ)/icon.rsrc
	$(CROSS_GCC2)g++ -nostdlib -shared -Xlinker --no-undefined -Xlinker -soname=WhiteGate-Deskbar \
		$(GLUE_BEGIN) $(filter %.o,$^) -L$(HAIKU_LIB_GCC2) -lbe -lroot $(GCC2_LIB)/libgcc.a \
		$(GLUE_END) -o $@
	$(CROSS)strip $@
	$(HOST_TOOLS)/xres -o $@ $(OBJ)/icon.rsrc

$(OBJ)/%.o: ../ui/%.cpp ../ui/DeskbarView.h ../common/wgclient.h
	@mkdir -p $(OBJ)
	$(CROSS_GCC2)g++ $(CXXFLAGS) -c $< -o $@
$(OBJ)/Words.o: Words.cpp ../ui/ja-renku.inc $(BUILD)/ui/ja.inc
	@mkdir -p $(OBJ)
	$(CROSS_GCC2)g++ $(CXXFLAGS) -c $< -o $@
$(OBJ)/Client.o: Client.cpp ../common/wgclient.c ../common/wgclient.h ../common/wgipc.h
	@mkdir -p $(OBJ)
	$(CROSS_GCC2)g++ $(CXXFLAGS) -c $< -o $@
$(OBJ)/icon.rsrc: WhiteGate-Deskbar.rdef
	@mkdir -p $(OBJ)
	$(HOST_TOOLS)/rc/rc -o $@ $<

# Made with the window (the Japanese they share).
$(BUILD)/ui/ja.inc:
	$(MAKE) -C ../ui $@
