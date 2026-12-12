# The WhiteGate package for RenkuOS: whitegate-VERSION-1-x86_64.hpkg in
# ../../../build. Installed in the system (its paths are /boot/system/...).
#
# "make" gathers the files in ../../../build/hpkg; "make hpkg" makes the
# package on a RenkuOS machine (VM=ssh host), where mimeset gives the files
# their types and the package tool is the system's own.
VERSION := $(shell sed -n "s/^  version: '\(.*\)',/\1/p" ../../meson.build)
BUILD = ../../../build
STAGE = $(BUILD)/hpkg
# The package's revision: a new build of the same version.
REV ?= 2
NAME = whitegate-$(VERSION)-$(REV)-x86_64.hpkg
VM ?= renkuvm
SSH_CONFIG ?= ../../../vm/ssh_config

all: stage

programs:
	$(MAKE) -C ../daemon
	$(MAKE) -C ../cli
	$(MAKE) -C ../ui

stage: programs
	rm -rf $(STAGE)
	mkdir -p $(STAGE)/apps $(STAGE)/bin $(STAGE)/data/launch $(STAGE)/data/user_launch \
		$(STAGE)/data/whitegate/defaults.d $(STAGE)/data/deskbar/menu/Applications
	cp $(BUILD)/WhiteGate $(STAGE)/apps/
	cp $(BUILD)/whitegated $(BUILD)/whitegatectl $(STAGE)/bin/
	cp ../data/launch/whitegated $(STAGE)/data/launch/
	cp ../data/user_launch/whitegate $(STAGE)/data/user_launch/
	cp ../data/defaults/*.json $(STAGE)/data/whitegate/defaults.d/
	ln -s ../../../../apps/WhiteGate $(STAGE)/data/deskbar/menu/Applications/WhiteGate
	sed -e "s/@VERSION@/$(VERSION)/g" -e "s/@REV@/$(REV)/g" PackageInfo.in > $(STAGE)/.PackageInfo

hpkg: stage
	tar -C $(STAGE) -cf - . | ssh -F $(SSH_CONFIG) $(VM) 'rm -rf /tmp/wg-hpkg && mkdir /tmp/wg-hpkg && tar -C /tmp/wg-hpkg -xf -'
	ssh -F $(SSH_CONFIG) $(VM) 'cd /tmp/wg-hpkg && mimeset -f apps/WhiteGate bin/whitegated bin/whitegatectl \
		&& rm -f /tmp/$(NAME) && package create -q /tmp/$(NAME) && package list /tmp/$(NAME)'
	scp -F $(SSH_CONFIG) -q $(VM):/tmp/$(NAME) $(BUILD)/$(NAME)
	@echo "made $(BUILD)/$(NAME)"

clean:
	rm -rf $(STAGE) $(BUILD)/$(NAME)

.PHONY: all programs stage hpkg clean
