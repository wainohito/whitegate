# WhiteGate Lite, the light version for macOS.
#
#   make                  build (as yourself): the tools and "WhiteGate Lite.app"
#   make test             run the tests
#   make run              open the window from here, without installing it
#   sudo make install     install and start whitegated, put WhiteGate Lite in /Applications
#   sudo make uninstall   stop it and take it all away (the log too)
#
# Built here, it is signed ad hoc: nothing comes from the Internet, so
# Gatekeeper has nothing to say about it.

PREFIX   ?= /usr/local
LIBEXEC  := $(PREFIX)/libexec/whitegate
BIN      := $(PREFIX)/bin
LABEL    := org.whitegate.whitegated
PLIST    := /Library/LaunchDaemons/$(LABEL).plist
STATE    := /Library/Application Support/WhiteGate
BUILD    := .build/release
APPNAME  := WhiteGate Lite.app
APP      := $(BUILD)/$(APPNAME)
APPS     := /Applications

.PHONY: all build app test run install uninstall

all: build

build:
	swift build -c release
	codesign --force --sign - $(BUILD)/whitegated $(BUILD)/whitegatectl
	$(MAKE) app

app:
	rm -rf "$(APP)"
	mkdir -p "$(APP)/Contents/MacOS" "$(APP)/Contents/Resources"
	cp $(BUILD)/WhiteGate "$(APP)/Contents/MacOS/WhiteGate"
	cp icon/WhiteGate.icns "$(APP)/Contents/Resources/WhiteGate.icns"
	cp data/WhiteGate-Info.plist "$(APP)/Contents/Info.plist"
	codesign --force --sign - "$(APP)"

run: build
	open "$(APP)"

test:
	swift test

install:
	@[ "$$(id -u)" = 0 ] || { echo "run: sudo make install"; exit 1; }
	@[ -x $(BUILD)/whitegated ] || { echo "run 'make' first (as yourself, not with sudo)"; exit 1; }
	-launchctl bootout system/$(LABEL) 2>/dev/null
	install -d -m 755 $(LIBEXEC) $(BIN)
	install -m 755 $(BUILD)/whitegated $(LIBEXEC)/whitegated
	install -m 755 $(BUILD)/whitegatectl $(BIN)/whitegatectl
	install -m 644 -o root -g wheel data/$(LABEL).plist $(PLIST)
	rm -rf "$(APPS)/$(APPNAME)" $(APPS)/WhiteGate.app
	cp -R "$(APP)" "$(APPS)/$(APPNAME)"
	launchctl enable system/$(LABEL)
	launchctl bootstrap system $(PLIST)
	@sleep 1
	@$(BIN)/whitegatectl status

uninstall:
	@[ "$$(id -u)" = 0 ] || { echo "run: sudo make uninstall"; exit 1; }
	-launchctl bootout system/$(LABEL) 2>/dev/null
	rm -f $(PLIST) $(LIBEXEC)/whitegated $(BIN)/whitegatectl /var/run/whitegate.sock
	rm -rf "$(APPS)/$(APPNAME)" $(APPS)/WhiteGate.app
	-rmdir $(LIBEXEC) 2>/dev/null
	rm -rf "$(STATE)"
	rm -f /var/log/whitegated.log
