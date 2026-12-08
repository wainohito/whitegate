# WhiteGate Lite, the light version for macOS.
#
#   make                  build (as yourself): the tools and "WhiteGate Lite.app"
#   make test             run the tests
#   make run              open the window from here, without installing it
#   sudo make install     install and start whitegated, put WhiteGate Lite in /Applications
#   sudo make uninstall   stop it and take it all away (the log too)
#   make pkg              the installer, for Intel and Apple silicon:
#                         .build/pkg/WhiteGate-Lite-VERSION.pkg
#   make daemon-pkg       whitegated's own package, for the installers that
#                         bring it (Olaireky's too): .build/pkg/whitegated.pkg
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
SWIFTFLAGS :=
VERSION  := $(shell /usr/libexec/PlistBuddy -c 'Print CFBundleShortVersionString' data/WhiteGate-Info.plist)
UBUILD   := .build/apple/Products/Release
PKGDIR   := .build/pkg
PKGROOT  := $(PKGDIR)/root
APPNAME  := WhiteGate Lite.app
APP      := $(BUILD)/$(APPNAME)
APPS     := /Applications

.PHONY: all build app test run install uninstall pkg daemon-pkg universal

all: build

build:
	swift build -c release $(SWIFTFLAGS)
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
	@# bootout returns before the job is gone; bootstrap fails (5) until it is.
	@for i in 1 2 3 4 5 6 7 8 9 10; do launchctl print system/$(LABEL) >/dev/null 2>&1 || break; sleep 0.5; done
	install -d -m 755 $(LIBEXEC) $(BIN)
	install -m 755 $(BUILD)/whitegated $(LIBEXEC)/whitegated
	install -m 755 $(BUILD)/whitegatectl $(BIN)/whitegatectl
	install -m 755 data/uninstall.sh $(LIBEXEC)/uninstall
	sed 's/@VERSION@/$(VERSION)/' pkg/version.plist.in > $(LIBEXEC)/version.plist
	chmod 644 $(LIBEXEC)/version.plist
	install -m 644 -o root -g wheel data/$(LABEL).plist $(PLIST)
	rm -rf "$(APPS)/$(APPNAME)" $(APPS)/WhiteGate.app
	cp -R "$(APP)" "$(APPS)/$(APPNAME)"
	launchctl enable system/$(LABEL)
	launchctl bootstrap system $(PLIST) || launchctl kickstart -k system/$(LABEL)
	@sleep 1
	@$(BIN)/whitegatectl status

uninstall:
	@[ "$$(id -u)" = 0 ] || { echo "run: sudo make uninstall"; exit 1; }
	-launchctl bootout system/$(LABEL) 2>/dev/null
	rm -f $(PLIST) $(LIBEXEC)/whitegated $(LIBEXEC)/uninstall $(LIBEXEC)/version.plist $(BIN)/whitegatectl /var/run/whitegate.sock
	rm -rf "$(APPS)/$(APPNAME)" $(APPS)/WhiteGate.app
	-rmdir $(LIBEXEC) 2>/dev/null
	rm -rf "$(STATE)"
	rm -f /var/log/whitegated.log

# The installers: built for both kinds of Mac, laid out as installed. Two
# packages: whitegated (the service, which Olaireky's installer brings too)
# and the app; the installer puts whitegated in only if the one there is
# older (pkg/whitegated-choice.js). Signed ad hoc, as above: not by a
# Developer ID, so macOS asks once to allow it (README).
universal:
	$(MAKE) build BUILD=$(UBUILD) SWIFTFLAGS="--arch arm64 --arch x86_64"

daemon-pkg: universal
	rm -rf $(PKGDIR)/daemon-root $(PKGDIR)/whitegated.pkg
	mkdir -p $(PKGDIR)/daemon-root/usr/local/libexec/whitegate $(PKGDIR)/daemon-root/usr/local/bin \
		$(PKGDIR)/daemon-root/Library/LaunchDaemons
	install -m 755 $(UBUILD)/whitegated $(PKGDIR)/daemon-root/usr/local/libexec/whitegate/whitegated
	install -m 755 data/uninstall.sh $(PKGDIR)/daemon-root/usr/local/libexec/whitegate/uninstall
	sed 's/@VERSION@/$(VERSION)/' pkg/version.plist.in > $(PKGDIR)/daemon-root/usr/local/libexec/whitegate/version.plist
	install -m 755 $(UBUILD)/whitegatectl $(PKGDIR)/daemon-root/usr/local/bin/whitegatectl
	install -m 644 data/$(LABEL).plist $(PKGDIR)/daemon-root/Library/LaunchDaemons/$(LABEL).plist
	pkgbuild --root $(PKGDIR)/daemon-root --scripts pkg/daemon-scripts \
		--identifier org.whitegate.whitegated.pkg --version $(VERSION) --install-location / \
		--ownership recommended $(PKGDIR)/whitegated.pkg
	@echo "$(PKGDIR)/whitegated.pkg ($(VERSION))"

pkg: daemon-pkg
	rm -rf $(PKGDIR)/app-root $(PKGDIR)/app.pkg $(PKGDIR)/resources
	mkdir -p $(PKGDIR)/app-root/Applications $(PKGDIR)/resources
	ditto --norsrc --noextattr "$(UBUILD)/$(APPNAME)" "$(PKGDIR)/app-root/Applications/$(APPNAME)"
	pkgbuild --root $(PKGDIR)/app-root --component-plist pkg/component.plist --scripts pkg/app-scripts \
		--identifier org.whitegate.WhiteGateLite.pkg --version $(VERSION) --install-location / \
		--ownership recommended $(PKGDIR)/app.pkg
	cp pkg/resources/welcome.txt $(PKGDIR)/resources/
	cp LICENSE $(PKGDIR)/resources/LICENSE.txt
	sed 's/@WGVERSION@/$(VERSION)/' pkg/whitegated-choice.js > $(PKGDIR)/choice.js
	sed -e 's/@VERSION@/$(VERSION)/' -e '/@CHOICE_JS@/{' -e 'r $(PKGDIR)/choice.js' -e 'd' -e '}' \
		pkg/distribution.xml > $(PKGDIR)/distribution.xml
	productbuild --distribution $(PKGDIR)/distribution.xml --resources $(PKGDIR)/resources \
		--package-path $(PKGDIR) "$(PKGDIR)/WhiteGate-Lite-$(VERSION).pkg"
	@echo "$(PKGDIR)/WhiteGate-Lite-$(VERSION).pkg"
