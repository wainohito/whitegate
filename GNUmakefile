# WhiteGate for Gershwin, everything with one gmake (Build.app runs it so):
#   gmake && sudo -E gmake install
# On NextBSD: whitegated (bsd/, a LaunchDaemon; its records stay in
# /Local/Library/WhiteGate/State), and WhiteGate.app and its menu bar item
# (gnustep/, in the SYSTEM domain). Elsewhere only the window and the menu
# bar item: whitegated comes from that system's package (on Debian,
# sudo apt install whitegate). Linux builds WhiteGate with meson (README.md).
# Installing does not turn on pf: choose Manage... in WhiteGate's
# Waiting for connections tab.

# The windows; Build.app takes the application's name from the first.
SUBPROJECTS = gnustep gnustep/menuextra

# Where GNUstep's makefiles are, also in a shell without GNUstep.sh.
ifeq ($(GNUSTEP_MAKEFILES),)
GNUSTEP_MAKEFILES := $(shell gnustep-config --variable=GNUSTEP_MAKEFILES 2>/dev/null)
endif
ifeq ($(GNUSTEP_MAKEFILES),)
GNUSTEP_MAKEFILES := $(firstword $(wildcard /System/Library/Makefiles /usr/GNUstep/System/Library/Makefiles /usr/share/GNUstep/Makefiles))
endif
ifeq ($(GNUSTEP_MAKEFILES),)
$(error GNUstep's makefiles were not found: run . GNUstep.sh first)
endif
# GNUstep's tools (plmerge and the like) are on the PATH only after GNUstep.sh.
GS = . $(GNUSTEP_MAKEFILES)/GNUstep.sh &&
DOMAIN = GNUSTEP_INSTALLATION_DOMAIN=SYSTEM

ifeq ($(shell uname -s),NextBSD)
DAEMON = bsd
endif

all:
ifeq ($(DAEMON),)
	@echo "whitegated is built here only on NextBSD; the windows need it from this system's package."
else
	$(MAKE) -C bsd all
endif
	$(GS) for d in $(SUBPROJECTS); do $(MAKE) -C $$d all || exit 1; done

install:
ifneq ($(DAEMON),)
	@if pkg info -e whitegate 2>/dev/null; then \
	  echo "WhiteGate is installed from its package (whitegate-*-gershwin.pkg)."; \
	  echo "Remove it first (sudo pkg delete whitegate), or install the new package instead."; \
	  exit 1; fi
	$(MAKE) -C bsd install
endif
	$(GS) for d in $(SUBPROJECTS); do $(MAKE) -C $$d install $(DOMAIN) || exit 1; done

uninstall:
	$(GS) for d in $(SUBPROJECTS); do $(MAKE) -C $$d uninstall $(DOMAIN) || exit 1; done
ifneq ($(DAEMON),)
	$(MAKE) -C bsd uninstall
endif

clean:
	$(GS) for d in $(SUBPROJECTS); do $(MAKE) -C $$d clean || exit 1; done
ifneq ($(DAEMON),)
	$(MAKE) -C bsd clean
endif

.PHONY: all install uninstall clean
