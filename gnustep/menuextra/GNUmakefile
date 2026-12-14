# WhiteGate.gsmenuextra: WhiteGate in Gershwin's menu bar.
#   . /System/Library/Makefiles/GNUstep.sh
#   gmake && sudo gmake install    (into /Local/Library/MenuExtras; the
#   top GNUmakefile installs it with GNUSTEP_INSTALLATION_DOMAIN=SYSTEM)
GNUSTEP_INSTALLATION_DOMAIN ?= LOCAL
include $(GNUSTEP_MAKEFILES)/common.make

BUNDLE_NAME = WhiteGate
BUNDLE_EXTENSION = .gsmenuextra
WhiteGate_PRINCIPAL_CLASS = WGMenuExtra
WhiteGate_OBJC_FILES = WGMenuExtra.m ../Daemon.m
BUNDLE_INSTALL_DIR = $(GNUSTEP_LIBRARY)/MenuExtras
WhiteGate_BUNDLE_LIBS = -lgnustep-gui -lgnustep-base $(shell pkg-config --libs gio-2.0)
ADDITIONAL_OBJCFLAGS += -I.. -fobjc-arc -Wall -Wno-unused-parameter $(shell pkg-config --cflags gio-2.0)

include $(GNUSTEP_MAKEFILES)/bundle.make
