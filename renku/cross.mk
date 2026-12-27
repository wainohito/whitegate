# Cross-build settings for RenkuOS, shared by renku/ Makefiles.
#
# ARCH=x86_64 (the default):
#   RENKU: a configured build tree with cross tools and haiku_devel
#   (~/renku is the user's; it is only read). RENKU_SRC: the latest sources,
#   for private headers such as net_policy.h.
#
# ARCH=x86_gcc2 (32-bit): programs for the secondary architecture x86, and
# the Deskbar icon, which the Deskbar loads, with gcc 2 like the Deskbar.
#   GEN: a build tree configured for x86_gcc2 and x86 with an image built;
#   CROSS_X86, CROSS_GCC2: prefixes of its two cross compilers;
#   SYSROOT: the *_x86 packages of package/Makefile's list, unpacked.
ARCH ?= x86_64
RENKU_SRC ?= $(HOME)/renkuapp/whitegate/renku-source

ifeq ($(ARCH),x86_64)
RENKU ?= $(HOME)/renku
GEN = $(RENKU)/generated
CROSS = $(GEN)/cross-tools-x86_64/bin/x86_64-unknown-haiku-
PKGS = $(GEN)/objects/haiku/x86_64/packaging/packages_build/regular
DEVEL = $(PKGS)/hpkg_-haiku_devel.hpkg/contents/develop
DEVEL_LIB = $(DEVEL)/lib
HAIKU_LIB = $(PKGS)/hpkg_-haiku.hpkg/contents/lib
GCCLIB = $(wildcard $(GEN)/build_packages/gcc_syslibs-*-x86_64/lib)
SYSROOT ?= $(HOME)/renkuapp/whitegate/sysroot
SYSLIB = $(SYSROOT)/root/develop/lib
PKG_CONFIG_ROOT = $(SYSROOT)/sys
ARCH_PRIVATE = x86_64
else ifeq ($(ARCH),x86_gcc2)
PKGS ?= $(GEN)/objects/haiku/x86_gcc2/packaging/packages_build/regular
DEVEL ?= $(PKGS)/hpkg_-haiku_devel.hpkg/contents/develop
DEVEL_LIB ?= $(PKGS)/hpkg_-haiku_x86_devel.hpkg/contents/develop/lib/x86
HAIKU_LIB ?= $(PKGS)/hpkg_-haiku_x86.hpkg/contents/lib/x86
HAIKU_LIB_GCC2 ?= $(PKGS)/hpkg_-haiku.hpkg/contents/lib
GCCLIB ?= $(wildcard $(GEN)/build_packages/gcc_x86_syslibs-*-x86_gcc2/lib/x86)
CROSS_X86 ?= $(GEN)/cross-tools-x86/bin/i586-pc-haiku-
CROSS_GCC2 ?= $(GEN)/cross-tools-x86_gcc2/bin/i586-pc-haiku-
CROSS = $(CROSS_X86)
SYSLIB = $(SYSROOT)/develop/lib/x86
PKG_CONFIG_ROOT =
ARCH_PRIVATE = x86
else
$(error ARCH must be x86_64 or x86_gcc2)
endif

CROSS_CC = $(CROSS)gcc
CROSS_CXX = $(CROSS)g++
HDR = $(DEVEL)/headers
HOST_TOOLS ?= $(GEN)/objects/linux/x86_64/release/tools
HOST_LIBS ?= $(GEN)/objects/linux/lib

ifeq ($(ARCH),x86_64)
PKGCONFIG = PKG_CONFIG_SYSROOT_DIR=$(PKG_CONFIG_ROOT) PKG_CONFIG_LIBDIR=$(SYSLIB)/pkgconfig pkg-config
else
# Without pkg-config: it would ask for the *_devel packages of everything
# these libraries use themselves.
GLIB_HDR = $(SYSROOT)/develop/headers/x86
PKG_CFLAGS = -I$(GLIB_HDR)/glib-2.0 -I$(SYSLIB)/glib-2.0/include -I$(GLIB_HDR)/gio-unix-2.0 \
	-I$(GLIB_HDR)/json-glib-1.0 -I$(GLIB_HDR)
PKG_LIBS_json-glib-1.0 = -ljson-glib-1.0 -lgobject-2.0 -lglib-2.0
PKG_LIBS_gio-2.0 = -lgio-2.0
PKG_LIBS_libpsl = -lpsl
PKG_LIBS_libcurl = -lcurl -lglib-2.0
endif

HAIKU_INC = -idirafter $(HDR) -idirafter $(HDR)/posix -idirafter $(HDR)/bsd \
	-idirafter $(HDR)/gnu -idirafter $(HDR)/os \
	$(foreach d,$(wildcard $(HDR)/os/*/ $(HDR)/os/add-ons/*/),-idirafter $(d)) \
	-idirafter $(RENKU_SRC)/headers/private/net \
	-idirafter $(RENKU_SRC)/headers/private/system \
	-idirafter $(RENKU_SRC)/headers/private/system/arch/$(ARCH_PRIVATE)
HAIKU_LDFLAGS = -B$(DEVEL_LIB) -L$(DEVEL_LIB) -L$(HAIKU_LIB) -L$(GCCLIB)
DEPS_LDFLAGS = -L$(SYSLIB) -Wl,-rpath-link,$(SYSLIB)

# $(call pkg_cflags,PACKAGES), $(call pkg_libs,PACKAGES)
ifeq ($(ARCH),x86_64)
pkg_cflags = $(shell $(PKGCONFIG) --cflags $(1))
pkg_libs = $(shell $(PKGCONFIG) --libs $(1))
else
pkg_cflags = $(PKG_CFLAGS)
pkg_libs = $(foreach p,$(1),$(PKG_LIBS_$(p)))
endif
