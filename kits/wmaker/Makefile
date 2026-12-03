# whitegate-wmaker: WhiteGate for Window Maker (Dock icon, NeXT look, login).
#   make; make install DESTDIR=...
# Needs gnustep-make, libgnustep-gui-dev, gobjc, libglib2.0-dev, qt6-base-dev.
GNUSTEP_MAKEFILES ?= $(shell gnustep-config --variable=GNUSTEP_MAKEFILES)
APP = $(shell gnustep-config --variable=GNUSTEP_SYSTEM_APPS)/WhiteGate.app/WhiteGate
GSMAKE = $(MAKE) -C dock GNUSTEP_MAKEFILES=$(GNUSTEP_MAKEFILES) messages=yes

all:
	$(MAKE) -C qt-style
	$(GSMAKE)

install: all
	$(MAKE) -C qt-style install DESTDIR=$(DESTDIR)
	$(GSMAKE) install GNUSTEP_INSTALLATION_DOMAIN=SYSTEM DESTDIR=$(DESTDIR)
	# Not a command of its own (WhiteGate is whitegate), nor a build stamp.
	rm -f $(DESTDIR)/usr/bin/WhiteGate $(DESTDIR)$(dir $(APP))stamp.make
	-rmdir $(DESTDIR)/usr/bin 2>/dev/null
	install -d $(DESTDIR)/usr/share/whitegate/wmaker $(DESTDIR)/etc/whitegate/trusted-programs.d
	sed 's|@APP@|$(APP)|' whitegate-autostart.in > $(DESTDIR)/usr/share/whitegate/wmaker/whitegate-autostart
	chmod 755 $(DESTDIR)/usr/share/whitegate/wmaker/whitegate-autostart
	# The Dock icon may change WhiteGate's mode like WhiteGate's own window.
	echo '$(APP)' > $(DESTDIR)/etc/whitegate/trusted-programs.d/whitegate-wmaker

clean:
	$(MAKE) -C qt-style clean
	-$(GSMAKE) clean
	rm -rf dock/obj dock/WhiteGate.app

.PHONY: all install clean
