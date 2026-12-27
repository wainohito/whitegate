# The WhiteGate package for RenkuOS: whitegate-VERSION-REV-ARCH.hpkg in
# ../../../build. Installed in the system (its paths are /boot/system/...).
# ARCH=x86_gcc2 (see ../cross.mk) makes the 32-bit one, on this machine
# alone ("make hpkg-here"): the types are set with addattr.
#
# "make" gathers the files in ../../../build/hpkg; "make hpkg" makes the
# package on a RenkuOS machine (VM=ssh host), where mimeset gives the files
# their types and the package tool is the system's own.
include ../cross.mk
VERSION := $(shell sed -n "s/^  version: '\(.*\)',/\1/p" ../../meson.build)
BUILD ?= ../../../build
STAGE = $(BUILD)/hpkg
# The package's revision: a new build of the same version.
REV ?= 1
NAME = whitegate-$(VERSION)-$(REV)-$(ARCH).hpkg
VM ?= renkuvm
SSH_CONFIG ?= ../../../vm/ssh_config

ifeq ($(ARCH),x86_64)
REQUIRES = 	glib2\n	glib_networking\n	json_glib\n	libsoup3\n	libpsl
ICON =
else
REQUIRES = 	haiku_x86\n	lib:libstdc++_x86\n	lib:libglib_2.0_x86\n	lib:libgio_2.0_x86\n	lib:libgobject_2.0_x86\n	lib:libjson_glib_1.0_x86\n	lib:libcurl_x86\n	lib:libpsl_x86\n	ca_root_certificates
ICON = $(BUILD)/WhiteGate-Deskbar
endif

all: stage

programs:
	$(MAKE) -C ../daemon all
	$(MAKE) -C ../cli
	$(MAKE) -C ../ui
ifneq ($(ICON),)
	$(MAKE) -C ../deskbar
endif

stage: programs
	rm -rf $(STAGE)
	mkdir -p $(STAGE)/apps $(STAGE)/bin $(STAGE)/data/launch $(STAGE)/data/user_launch \
		$(STAGE)/data/whitegate/defaults.d $(STAGE)/data/deskbar/menu/Applications \
		$(STAGE)/lib/whitegate
	cp $(BUILD)/WhiteGate $(STAGE)/apps/
	cp $(BUILD)/whitegated $(BUILD)/whitegatectl $(STAGE)/bin/
	cp $(BUILD)/whitegate-fetch $(ICON) $(STAGE)/lib/whitegate/
	cp ../data/launch/whitegated $(STAGE)/data/launch/
	cp ../data/user_launch/whitegate $(STAGE)/data/user_launch/
	cp ../data/defaults/*.json $(STAGE)/data/whitegate/defaults.d/
	ln -s ../../../../apps/WhiteGate $(STAGE)/data/deskbar/menu/Applications/WhiteGate
	sed -e "s/@VERSION@/$(VERSION)/g" -e "s/@REV@/$(REV)/g" \
		-e "s/@ARCH@/$(ARCH)/" -e "s/@REQUIRES@/$(REQUIRES)/" PackageInfo.in > $(STAGE)/.PackageInfo

hpkg: stage
	tar -C $(STAGE) -cf - . | ssh -F $(SSH_CONFIG) $(VM) 'rm -rf /tmp/wg-hpkg && mkdir /tmp/wg-hpkg && tar -C /tmp/wg-hpkg -xf -'
	ssh -F $(SSH_CONFIG) $(VM) 'cd /tmp/wg-hpkg && mimeset -f apps/WhiteGate bin/whitegated bin/whitegatectl lib/whitegate/* \
		&& rm -f /tmp/$(NAME) && package create -q /tmp/$(NAME) && package list /tmp/$(NAME)'
	scp -F $(SSH_CONFIG) -q $(VM):/tmp/$(NAME) $(BUILD)/$(NAME)
	@echo "made $(BUILD)/$(NAME)"

# What mimeset and strip would do on RenkuOS.
ADDATTR = env LD_LIBRARY_PATH=$(HOST_LIBS) $(HOST_TOOLS)/addattr/addattr
PACKAGE = env LD_LIBRARY_PATH=$(HOST_LIBS) $(HOST_TOOLS)/package/package
hpkg-here: stage
	cd $(STAGE) && $(CROSS)strip apps/WhiteGate bin/whitegated bin/whitegatectl lib/whitegate/whitegate-fetch
	$(HOST_TOOLS)/xres -o $(STAGE)/apps/WhiteGate $(BUILD)/ui/WhiteGate.rsrc
	env LD_LIBRARY_PATH=$(HOST_LIBS) $(HOST_TOOLS)/resattr/resattr -O -o $(STAGE)/apps/WhiteGate $(BUILD)/ui/WhiteGate.rsrc
	for f in apps/WhiteGate bin/whitegated bin/whitegatectl lib/whitegate/whitegate-fetch lib/whitegate/$(notdir $(ICON)); do \
		$(ADDATTR) -t mime BEOS:TYPE application/x-vnd.Be-elfexecutable $(STAGE)/$$f || exit 1; done
	$(ADDATTR) -t mime BEOS:APP_SIG application/x-vnd.WhiteGate $(STAGE)/apps/WhiteGate
	$(ADDATTR) -t mime BEOS:APP_SIG application/x-vnd.WhiteGate-Deskbar $(STAGE)/lib/whitegate/WhiteGate-Deskbar
	rm -f $(BUILD)/$(NAME)
	$(PACKAGE) create -q -C $(STAGE) $(BUILD)/$(NAME)
	$(PACKAGE) list -a $(BUILD)/$(NAME)

clean:
	rm -rf $(STAGE) $(BUILD)/$(NAME)

.PHONY: all programs stage hpkg hpkg-here clean
