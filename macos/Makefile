# WhiteGate for macOS, the light version.
#
#   make                  build (as yourself)
#   make test             run the tests
#   sudo make install     install and start whitegated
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

.PHONY: all build test install uninstall

all: build

build:
	swift build -c release
	codesign --force --sign - $(BUILD)/whitegated $(BUILD)/whitegatectl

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
	launchctl bootstrap system $(PLIST)
	@sleep 1
	@$(BIN)/whitegatectl status

uninstall:
	@[ "$$(id -u)" = 0 ] || { echo "run: sudo make uninstall"; exit 1; }
	-launchctl bootout system/$(LABEL) 2>/dev/null
	rm -f $(PLIST) $(LIBEXEC)/whitegated $(BIN)/whitegatectl /var/run/whitegate.sock
	-rmdir $(LIBEXEC) 2>/dev/null
	rm -rf "$(STATE)"
	rm -f /var/log/whitegated.log
