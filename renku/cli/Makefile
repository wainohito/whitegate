# whitegatectl for RenkuOS (cross-built).
include ../cross.mk
BUILD ?= ../../../build
DEPS_CFLAGS := $(call pkg_cflags,json-glib-1.0)
DEPS_LIBS := $(call pkg_libs,json-glib-1.0)
CFLAGS = -std=gnu11 -O2 -g -Wall -Wextra -Wno-unused-parameter $(DEPS_CFLAGS) $(HAIKU_INC)

$(BUILD)/whitegatectl: whitegatectl.c ../common/wgclient.c ../common/wgclient.h ../common/wgipc.h
	@mkdir -p $(BUILD)
	$(CROSS_CC) $(CFLAGS) whitegatectl.c ../common/wgclient.c $(HAIKU_LDFLAGS) \
		$(DEPS_LDFLAGS) $(DEPS_LIBS) -lgcc_s -o $@
