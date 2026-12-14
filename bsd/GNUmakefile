# WhiteGate Lite for NextBSD: whitegated and whitegatectl.
#   gmake            build
#   sudo gmake install   install into /Local and start the service

VERSION != sed -n "s/^  version: '\(.*\)',/\1/p" ../meson.build
PREFIX ?= /Local
LIBEXEC = $(PREFIX)/Library/WhiteGate
DEFAULTS = $(LIBEXEC)/defaults.d
# The records: in /Local, which every boot environment shares (the
# package's whitegated, in /usr/local, keeps them there too).
STATE = /Local/Library/WhiteGate/State
DAEMONS = $(PREFIX)/Library/LaunchDaemons
DBUSCONF = /usr/local/etc/dbus-1/system.d

CC = clang
PKGS = glib-2.0 gio-2.0 gio-unix-2.0 json-glib-1.0 libpsl sqlite3
CFLAGS += -std=gnu11 -O2 -g -Wall -Wextra -Wno-unused-parameter -Werror \
	-I. -I../daemon -DWG_VERSION='"$(VERSION)"' -DWG_DEFAULTS_DIR='"$(DEFAULTS)"' -DWG_STATE_DIR='"$(STATE)"' \
	$(shell pkg-config --cflags $(PKGS))
LIBS = $(shell pkg-config --libs $(PKGS)) -lpcap

SHARED = addr.c dns.c store.c rules.c site.c attrib.c traffic.c dbus.c notes.c
OWN = sock.c proc.c appinfo.c flows.c pf.c stubs.c main.c
OBJS = $(SHARED:%.c=obj/shared-%.o) $(OWN:%.c=obj/%.o)

all: whitegated whitegatectl

obj:
	mkdir -p obj

obj/shared-%.o: ../daemon/%.c ../daemon/wg.h bsd.h | obj
	$(CC) $(CFLAGS) -c -o $@ $<

obj/%.o: %.c ../daemon/wg.h bsd.h | obj
	$(CC) $(CFLAGS) -c -o $@ $<

whitegated: $(OBJS)
	$(CC) -o $@ $(OBJS) $(LIBS)

whitegatectl: ../cli/whitegatectl.c
	$(CC) $(CFLAGS) -o $@ $< $(shell pkg-config --libs glib-2.0 gio-2.0 json-glib-1.0)

install: all
	install -d $(LIBEXEC) $(DEFAULTS) $(DAEMONS) $(PREFIX)/bin $(DBUSCONF)
	install -m 755 whitegated $(LIBEXEC)/whitegated.new
	mv -f $(LIBEXEC)/whitegated.new $(LIBEXEC)/whitegated
	install -m 755 whitegatectl $(PREFIX)/bin/whitegatectl
	install -m 644 ../data/org.whitegate.Daemon1.conf $(DBUSCONF)/org.whitegate.Daemon1.conf
	sed "s|@LIBEXEC@|$(LIBEXEC)|g" org.whitegate.daemon.plist.in > $(DAEMONS)/org.whitegate.daemon.plist
	chmod 644 $(DAEMONS)/org.whitegate.daemon.plist
	# The system bus reads the new policy (who may call whitegated).
	-pkill -HUP -f 'dbus-daemon --system'
	-launchctl unload $(DAEMONS)/org.whitegate.daemon.plist 2>/dev/null
	launchctl load $(DAEMONS)/org.whitegate.daemon.plist

uninstall:
	-launchctl unload $(DAEMONS)/org.whitegate.daemon.plist
	rm -f $(DAEMONS)/org.whitegate.daemon.plist $(LIBEXEC)/whitegated $(PREFIX)/bin/whitegatectl \
		$(DBUSCONF)/org.whitegate.Daemon1.conf
	@echo "The records stay in $(STATE)."

clean:
	rm -rf obj whitegated whitegatectl t_sock

.PHONY: all install uninstall clean

# Checks that need this computer's sockets: sudo ./t_sock
t_sock: tests/t_sock.c obj/sock.o obj/proc.o obj/appinfo.o obj/shared-addr.o
	$(CC) $(CFLAGS) -o $@ $^ $(LIBS)
