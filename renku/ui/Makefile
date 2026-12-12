# WhiteGate's window, questions and Deskbar icon for RenkuOS (cross-built).
include ../cross.mk
BUILD ?= ../../../build
SYSROOT ?= $(HOME)/renkuapp/whitegate/sysroot
TOOLS = $(GEN)/objects/linux/x86_64/release/tools
PKGCONFIG = PKG_CONFIG_SYSROOT_DIR=$(SYSROOT)/sys PKG_CONFIG_LIBDIR=$(SYSROOT)/root/develop/lib/pkgconfig pkg-config
DEPS_CFLAGS := $(shell $(PKGCONFIG) --cflags json-glib-1.0)
DEPS_LIBS := $(shell $(PKGCONFIG) --libs json-glib-1.0)
PRIVATE = $(HDR)/private
CXXFLAGS = -std=gnu++17 -O2 -g -Wall -Wextra -Wno-unused-parameter $(DEPS_CFLAGS) $(HAIKU_INC) \
	-idirafter $(PRIVATE)/interface -idirafter $(PRIVATE)/shared -I$(OBJ)
CFLAGS = -std=gnu11 -O2 -g -Wall $(HAIKU_INC)
OBJ = $(BUILD)/ui
SRCS = App.cpp MainWindow.cpp Pages.cpp QuestionWindow.cpp Widgets.cpp Strings.cpp Json.cpp Icons.cpp Names.cpp DeskbarView.cpp Dialogs.cpp
OBJS = $(SRCS:%.cpp=$(OBJ)/%.o) $(OBJ)/wgclient.o

$(BUILD)/WhiteGate: $(OBJS) $(OBJ)/WhiteGate.rsrc
	$(CROSS_CXX) $(OBJS) $(HAIKU_LDFLAGS) -L$(DEVEL)/lib -L$(SYSROOT)/root/develop/lib \
		-Wl,-rpath-link,$(SYSROOT)/root/develop/lib $(DEPS_LIBS) \
		-lcolumnlistview -lbe -lnetwork -lgcc_s -Wl,--export-dynamic -o $@
	$(TOOLS)/xres -o $@ $(OBJ)/WhiteGate.rsrc

# The Japanese of the Debian version's window, shared.
$(OBJ)/ja.inc: ../../ui/words.cpp
	@mkdir -p $(OBJ)
	sed -n '/QHash<QString, QString> ja = {/,/^\t};/p' $< | sed '1d;$$d' > $@

$(OBJ)/Strings.o: $(OBJ)/ja.inc ja-renku.inc

$(OBJ)/%.o: %.cpp *.h ../common/wgclient.h
	@mkdir -p $(OBJ)
	$(CROSS_CXX) $(CXXFLAGS) -c $< -o $@

$(OBJ)/wgclient.o: ../common/wgclient.c ../common/wgclient.h ../common/wgipc.h
	@mkdir -p $(OBJ)
	$(CROSS_CC) $(CFLAGS) -c $< -o $@

VERSION := $(shell sed -n "s/^  version: '\(.*\)',/\1/p" ../../meson.build)
V = $(subst ., ,$(VERSION))

$(OBJ)/icon.rdef: make-icon.py
	@mkdir -p $(OBJ)
	python3 make-icon.py > $@

# The version from meson.build, the icon from make-icon.py.
$(OBJ)/WhiteGate.rdef: WhiteGate.rdef $(OBJ)/icon.rdef ../../meson.build
	sed -e 's/@MAJOR@/$(word 1,$(V))/' -e 's/@MIDDLE@/$(word 2,$(V))/' -e 's/@MINOR@/$(word 3,$(V))/' \
		-e '/@ICON@/{r $(OBJ)/icon.rdef' -e 'd}' $< > $@

$(OBJ)/WhiteGate.rsrc: $(OBJ)/WhiteGate.rdef
	$(TOOLS)/rc/rc -I $(HDR)/os -I $(HDR)/os/app -I $(HDR)/os/storage -o $@ $<

# Words the windows use that have no Japanese yet.
check-words: $(OBJ)/ja.inc
	@grep -ohE 'T\("([^"\\]|\\.)*"\)' *.cpp | sed 's/^T(//; s/)$$//' | sort -u | while read -r k; do \
		grep -qF "{ $$k," $(OBJ)/ja.inc ja-renku.inc || echo "$$k"; done
.PHONY: check-words
