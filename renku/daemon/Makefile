# whitegated for RenkuOS (cross-built). The shared parts come from
# ../../daemon (rules, records, DNS names, ad blocking, sites).
include ../cross.mk
BUILD ?= ../../../build
VERSION := $(shell sed -n "s/^  version: '\(.*\)',/\1/p" ../../meson.build)
SYSROOT ?= $(HOME)/renkuapp/whitegate/sysroot
PKGCONFIG = PKG_CONFIG_SYSROOT_DIR=$(SYSROOT)/sys PKG_CONFIG_LIBDIR=$(SYSROOT)/root/develop/lib/pkgconfig pkg-config
DEPS = glib-2.0 gio-2.0 gio-unix-2.0 json-glib-1.0 libpsl libsoup-3.0
DEPS_CFLAGS := $(shell $(PKGCONFIG) --cflags $(DEPS))
DEPS_LIBS := $(shell $(PKGCONFIG) --libs $(DEPS))

DEFS = -DWG_VERSION='"$(VERSION)"' \
	-DWG_DEFAULTS_DIR='"/boot/system/data/whitegate/defaults.d"' \
	-DWG_LOCAL_DEFAULTS_DIR='"/boot/system/settings/whitegate/defaults.d"'
WARN = -Wall -Wextra -Wno-unused-parameter
CFLAGS = -std=gnu11 -O2 -g $(WARN) $(DEFS) -I. -I../../daemon $(DEPS_CFLAGS) $(HAIKU_INC)
CXXFLAGS = -std=c++17 -O2 -g $(WARN) $(DEFS) -I. -I../../daemon $(DEPS_CFLAGS) $(HAIKU_INC)

SHARED = addr dns store rules site adblock
OWN_C = whitegated policy ipc sockets
OBJ = $(SHARED:%=$(BUILD)/daemon/%.o) $(OWN_C:%=$(BUILD)/daemon/%.o) $(BUILD)/daemon/team.o

$(BUILD)/whitegated: $(OBJ)
	$(CROSS_CXX) $^ $(HAIKU_LDFLAGS) -L$(SYSROOT)/root/develop/lib -Wl,-rpath-link,$(SYSROOT)/root/develop/lib \
		$(DEPS_LIBS) -lbe -llocalestub -lnetwork -lgcc_s -o $@

$(BUILD)/daemon/%.o: ../../daemon/%.c ../../daemon/wg.h haiku.h
	@mkdir -p $(dir $@)
	$(CROSS_CC) $(CFLAGS) -c $< -o $@
$(BUILD)/daemon/%.o: %.c ../../daemon/wg.h haiku.h ../common/wgipc.h
	@mkdir -p $(dir $@)
	$(CROSS_CC) $(CFLAGS) -c $< -o $@
$(BUILD)/daemon/team.o: team.cpp ../../daemon/wg.h haiku.h
	@mkdir -p $(dir $@)
	$(CROSS_CXX) $(CXXFLAGS) -c $< -o $@

clean:
	rm -rf $(BUILD)/daemon $(BUILD)/whitegated
.PHONY: clean
