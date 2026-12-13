# WhiteGate Lite for NextBSD (Gershwin)

What this computer's programs connect to, how much they send and receive,
and who waits for connections from outside: the Linux version's whitegated
with the ways of finding them written for BSD. It records; it does not
stop connections (NextBSD's kernel has nothing like Linux's NFQUEUE), and
managing who may connect from outside (pf) is still to come.

- `bsd/`: whitegated and whitegatectl. Sockets from `net.inet.{tcp,udp}.pcblist`,
  their processes from `kern.file`, connections and DNS answers through bpf
  (libpcap). A launchd LaunchDaemon; the records in /Local/Library/WhiteGate/State.
- `gnustep/`: WhiteGate.app (the window) and `gnustep/menuextra`, the menu extra
  for Gershwin's menu bar.
- Olaireky's GNUstep window builds as it is and reads the same record.

## Building and installing

Needs clang, gmake, pkg-config, glib, json-glib, libpsl and sqlite3
(`pkg install glib json-glib libpsl sqlite3 gmake pkgconf`); libpcap is in the
base system.

    cd bsd && gmake && sudo gmake install          # whitegated, as a LaunchDaemon
    . /System/Library/Makefiles/GNUstep.sh
    cd ../gnustep && gmake && sudo -E gmake install GNUSTEP_INSTALLATION_DOMAIN=LOCAL
    cd menuextra && gmake && sudo -E gmake install  # /Local/Library/MenuExtras

`gmake install` also puts the D-Bus policy in /usr/local/etc/dbus-1/system.d;
the system bus reads it on its next start (or `kill -HUP` it).

Checks: `sudo ./t_sock` (in bsd/) lists the TCP sockets with their programs;
`gnustep/menuextra/test` loads the menu extra outside Menu.
