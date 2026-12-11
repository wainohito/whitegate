# whitegatectl for RenkuOS (cross-built).
include ../cross.mk
BUILD ?= ../../../build
SYSROOT ?= $(HOME)/renkuapp/whitegate/sysroot
PKGCONFIG = PKG_CONFIG_SYSROOT_DIR=$(SYSROOT)/sys PKG_CONFIG_LIBDIR=$(SYSROOT)/root/develop/lib/pkgconfig pkg-config
DEPS_CFLAGS := $(shell $(PKGCONFIG) --cflags json-glib-1.0)
DEPS_LIBS := $(shell $(PKGCONFIG) --libs json-glib-1.0)
CFLAGS = -std=gnu11 -O2 -g -Wall -Wextra -Wno-unused-parameter $(DEPS_CFLAGS) $(HAIKU_INC)

$(BUILD)/whitegatectl: whitegatectl.c ../common/wgclient.c ../common/wgclient.h ../common/wgipc.h
	@mkdir -p $(BUILD)
	$(CROSS_CC) $(CFLAGS) whitegatectl.c ../common/wgclient.c $(HAIKU_LDFLAGS) \
		-L$(SYSROOT)/root/develop/lib -Wl,-rpath-link,$(SYSROOT)/root/develop/lib $(DEPS_LIBS) -o $@
