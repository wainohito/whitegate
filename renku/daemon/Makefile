# whitegated for RenkuOS (cross-built). The shared parts come from
# ../../daemon (rules, records, DNS names, ad blocking, sites).
include ../cross.mk
BUILD ?= ../../../build
VERSION := $(shell sed -n "s/^  version: '\(.*\)',/\1/p" ../../meson.build)
DEPS = glib-2.0 gio-2.0 gio-unix-2.0 json-glib-1.0 libpsl
DEPS_CFLAGS := $(call pkg_cflags,$(DEPS))
DEPS_LIBS := $(call pkg_libs,$(DEPS))

# whitegate-fetch: with libsoup as on Linux; on 32-bit with libcurl, which
# the system has already.
ifeq ($(ARCH),x86_64)
FETCH_SRC = ../../daemon/fetch.c
FETCH_DEPS = libsoup-3.0
else
FETCH_SRC = fetch-curl.c
FETCH_DEPS = libcurl
endif

DEFS = -DWG_VERSION='"$(VERSION)"' \
	-DWG_FETCH='"/boot/system/lib/whitegate/whitegate-fetch"' \
	-DWG_DEFAULTS_DIR='"/boot/system/data/whitegate/defaults.d"' \
	-DWG_LOCAL_DEFAULTS_DIR='"/boot/system/settings/whitegate/defaults.d"'
WARN = -Wall -Wextra -Wno-unused-parameter
CFLAGS = -std=gnu11 -O2 -g $(WARN) $(DEFS) -I. -I../../daemon $(DEPS_CFLAGS) $(HAIKU_INC)
CXXFLAGS = -std=c++17 -O2 -g $(WARN) $(DEFS) -I. -I../../daemon $(DEPS_CFLAGS) $(HAIKU_INC)

SHARED = addr dns store rules site adblock
OWN_C = whitegated policy ipc sockets
OBJ = $(SHARED:%=$(BUILD)/daemon/%.o) $(OWN_C:%=$(BUILD)/daemon/%.o) $(BUILD)/daemon/team.o

all: $(BUILD)/whitegated $(BUILD)/whitegate-fetch

$(BUILD)/whitegate-fetch: $(FETCH_SRC)
	@mkdir -p $(dir $@)
	$(CROSS_CC) $(CFLAGS) $(call pkg_cflags,$(FETCH_DEPS)) $< $(HAIKU_LDFLAGS) \
		$(DEPS_LDFLAGS) $(call pkg_libs,$(FETCH_DEPS)) -lgcc_s -o $@

$(BUILD)/whitegated: $(OBJ)
	$(CROSS_CXX) $^ $(HAIKU_LDFLAGS) $(DEPS_LDFLAGS) \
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
	rm -rf $(BUILD)/daemon $(BUILD)/whitegated $(BUILD)/whitegate-fetch
.PHONY: all clean
