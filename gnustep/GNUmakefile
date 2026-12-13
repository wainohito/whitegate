# WhiteGate.app: the GNUstep window (Gershwin on NextBSD, NEXTSPACE).
#   . /System/Library/Makefiles/GNUstep.sh
#   gmake && sudo gmake install GNUSTEP_INSTALLATION_DOMAIN=LOCAL
include $(GNUSTEP_MAKEFILES)/common.make

APP_NAME = WhiteGate
VERSION = 0.3.0
WhiteGate_OBJC_FILES = main.m Controller.m Daemon.m ListPane.m Words.m Ask.m Detail.m
WhiteGate_RESOURCE_FILES = WhiteGate.png
WhiteGate_MAIN_MODEL_FILE =
WhiteGate_APPLICATION_ICON = WhiteGate.png
ADDITIONAL_OBJCFLAGS += -fobjc-arc -Wall -Wno-unused-parameter $(shell pkg-config --cflags gio-2.0)
ADDITIONAL_GUI_LIBS += $(shell pkg-config --libs gio-2.0)

include $(GNUSTEP_MAKEFILES)/application.make
