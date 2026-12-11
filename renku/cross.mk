# Cross-build settings for RenkuOS (x86_64), shared by renku/ Makefiles.
# RENKU: a configured build tree with cross tools and haiku_devel
# (~/renku is the user's; it is only read). RENKU_SRC: the latest sources,
# for private headers such as net_policy.h.
RENKU ?= $(HOME)/renku
RENKU_SRC ?= $(HOME)/renkuapp/whitegate/renku-source
GEN = $(RENKU)/generated
CROSS_CC = $(GEN)/cross-tools-x86_64/bin/x86_64-unknown-haiku-gcc
CROSS_CXX = $(GEN)/cross-tools-x86_64/bin/x86_64-unknown-haiku-g++
PKGS = $(GEN)/objects/haiku/x86_64/packaging/packages_build/regular
DEVEL = $(PKGS)/hpkg_-haiku_devel.hpkg/contents/develop
HAIKU_LIB = $(PKGS)/hpkg_-haiku.hpkg/contents/lib
HDR = $(DEVEL)/headers
GCCLIB = $(wildcard $(GEN)/build_packages/gcc_syslibs-*-x86_64/lib)

HAIKU_INC = -idirafter $(HDR) -idirafter $(HDR)/posix -idirafter $(HDR)/bsd \
	-idirafter $(HDR)/gnu -idirafter $(HDR)/os \
	$(foreach d,$(wildcard $(HDR)/os/*/ $(HDR)/os/add-ons/*/),-idirafter $(d)) \
	-idirafter $(RENKU_SRC)/headers/private/net \
	-idirafter $(RENKU_SRC)/headers/private/system \
	-idirafter $(RENKU_SRC)/headers/private/system/arch/x86_64
HAIKU_LDFLAGS = -B$(DEVEL)/lib -L$(HAIKU_LIB) -L$(GCCLIB)
