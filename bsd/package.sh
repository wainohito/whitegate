#!/bin/sh
# Builds the NextBSD (Gershwin) package of WhiteGate Lite:
# whitegate-VERSION-gershwin.pkg, with whitegated, whitegatectl, WhiteGate.app and
# its menu bar item.
#
#   sh bsd/package.sh [output directory]      (on NextBSD, from the repository)
#
# NextBSD's pkg installs a package file that is not NextBSD's own only under
# /usr/local and /var, so the files are in /usr/local:
#   /usr/local/libexec/whitegate/whitegated
#   /usr/local/bin/whitegatectl
#   /usr/local/share/whitegate/WhiteGate.app, WhiteGate.gsmenuextra and
#     org.whitegate.daemon.plist
#   /usr/local/etc/dbus-1/system.d/org.whitegate.Daemon1.conf
# and its scripts link WhiteGate.app into /Local/Applications and the menu
# item into /Local/Library/MenuExtras, and copy the plist into
# /Local/Library/LaunchDaemons (launchd starts it at boot). The records stay
# in /Local/Library/WhiteGate/State, shared by every boot environment.
#
# The first installation manages who may connect from outside (pf): the
# programs waiting for connections then are reachable from the LAN only,
# and new ones from no one until chosen in WhiteGate. Removing the package
# stops managing it and leaves pf as it was before; installing it again
# manages it again, with the choices made before.
set -e
cd "$(dirname "$0")/.."
TOP=$(pwd)
OUT=${1:-$TOP}
VERSION=$(sed -n "s/^  version: '\(.*\)',/\1/p" meson.build)
LIBEXEC=/usr/local/libexec/whitegate
SHARE=/usr/local/share/whitegate
WORK=$(mktemp -d /tmp/whitegate-pkg.XXXXXX)
STAGE=$WORK/stage
trap 'rm -rf "$WORK"' EXIT

# whitegated and whitegatectl, for /usr/local.
(cd bsd && gmake clean >/dev/null && gmake LIBEXEC=$LIBEXEC DEFAULTS=$SHARE/defaults.d)
# The window and the menu bar item.
. /System/Library/Makefiles/GNUstep.sh
(cd gnustep && gmake clean >/dev/null && gmake)
(cd gnustep/menuextra && gmake clean >/dev/null && gmake)

install -d $STAGE$LIBEXEC $STAGE/usr/local/bin $STAGE$SHARE $STAGE/usr/local/etc/dbus-1/system.d
install -m 755 bsd/whitegated $STAGE$LIBEXEC/whitegated
install -m 755 bsd/whitegatectl $STAGE/usr/local/bin/whitegatectl
install -m 644 data/org.whitegate.Daemon1.conf $STAGE/usr/local/etc/dbus-1/system.d/
sed "s|@LIBEXEC@|$LIBEXEC|g" bsd/org.whitegate.daemon.plist.in > $STAGE$SHARE/org.whitegate.daemon.plist
cp -R gnustep/WhiteGate.app gnustep/menuextra/WhiteGate.gsmenuextra $STAGE$SHARE/

# What pkg needs: the files (owned by root) and where their dependencies are.
(cd $STAGE/usr/local && find . -type f -o -type l | sed 's|^\./||' | sort) > $WORK/plist
dep() { echo "  $1: { origin: \"$(pkg query %o $1)\", version: \"$(pkg query %v $1)\" },"; }

cat > $WORK/+MANIFEST <<EOF
name: whitegate
version: "$VERSION"
origin: local/whitegate
comment: "WhiteGate Lite: what programs connect to, and who may connect from outside"
desc: <<EOD
WhiteGate Lite for NextBSD (Gershwin): what this computer's programs connect
to and how much they send and receive, and who may connect to it from outside
(pf). The window is WhiteGate in /Local/Applications; WhiteGate is also in the
menu bar.
EOD
maintainer: "wainohito@users.noreply.github.com"
www: "https://github.com/wainohito/whitegate"
prefix: /usr/local
abi: "$(pkg config abi)"
licenselogic: "single"
licenses: [ "MIT" ]
deps: {
$(dep glib)
$(dep json-glib)
$(dep libpsl)
$(dep sqlite3)
}
EOF
cat >> $WORK/+MANIFEST <<'EOF'
scripts: {
  post-install: <<EOD
L=/Local
S=/usr/local/share/whitegate
P=$L/Library/LaunchDaemons/org.whitegate.daemon.plist
call() { /usr/local/bin/gdbus call --system -d org.whitegate.Daemon1 -o /org/whitegate/Daemon1 -m org.whitegate.Daemon1.$1 "$@" >/dev/null 2>&1; }
mkdir -p $L/Applications $L/Library/MenuExtras $L/Library/LaunchDaemons $L/Library/WhiteGate/State
# One built and installed by hand before: the package takes its place.
[ -e $P ] && launchctl unload $P 2>/dev/null || true
rm -f $L/Library/WhiteGate/whitegated $L/bin/whitegatectl
for f in Applications/WhiteGate.app Library/MenuExtras/WhiteGate.gsmenuextra; do
  rm -rf $L/$f
  ln -s $S/$(basename $f) $L/$f
done
cp $S/org.whitegate.daemon.plist $P
chmod 644 $P
# The system bus reads the new policy (who may call whitegated).
pkill -HUP -f 'dbus-daemon --system' 2>/dev/null || true
launchctl load $P || true
# The first time, and when the package was removed while managing it:
# manage who may connect from outside (pf). The choices made stay.
M=$L/Library/WhiteGate/State/manage-again
if [ ! -e $L/Library/WhiteGate/State/inbound.json ] || [ -e $M ]; then
  rm -f $M
  i=0
  until call GetStatus || [ $i -ge 30 ]; do sleep 1; i=$((i+1)); done
  if /usr/local/bin/gdbus call --system -d org.whitegate.Daemon1 -o /org/whitegate/Daemon1 \
       -m org.whitegate.Daemon1.SetInbound true >/dev/null 2>&1; then
    echo "WhiteGate now manages who may connect from outside (pf)."
  else
    echo "WhiteGate could not turn on pf: choose Manage... in WhiteGate's Waiting for connections tab."
  fi
fi
EOD
  pre-deinstall: <<EOD
L=/Local
P=$L/Library/LaunchDaemons/org.whitegate.daemon.plist
# Stop managing pf: whitegated takes its rules away, and turns pf off if it
# turned it on. If it was managing it, installing the package again will.
I=$L/Library/WhiteGate/State/inbound.json
[ -e $I ] && grep -q '"on":true' $I && touch $L/Library/WhiteGate/State/manage-again || true
/usr/local/bin/gdbus call --system -d org.whitegate.Daemon1 -o /org/whitegate/Daemon1 \
  -m org.whitegate.Daemon1.SetInbound false >/dev/null 2>&1 || true
[ -e $P ] && launchctl unload $P 2>/dev/null || true
rm -f $P
for f in Applications/WhiteGate.app Library/MenuExtras/WhiteGate.gsmenuextra; do
  [ -L $L/$f ] && rm -f $L/$f || true
done
exit 0
EOD
}
EOF
cat >> $WORK/+MANIFEST <<'EOF'
messages: [
  { message: <<EOD
WhiteGate is in /Local/Applications. Its menu bar item shows after you log
in again. Its records are in /Local/Library/WhiteGate/State.
WhiteGate は /Local/Applications にあります。メニューバーの WhiteGate は、
ログインし直すと出ます。記録は /Local/Library/WhiteGate/State にあります。
EOD
  , type: install },
  { message: <<EOD
WhiteGate's records stay in /Local/Library/WhiteGate/State; remove the folder
if you no longer need them.
WhiteGate の記録は /Local/Library/WhiteGate/State に残っています。要らなければ
フォルダーを削除してください。
EOD
  , type: remove }
]
EOF

mkdir -p "$OUT"
# The GNUstep libraries are the system's (/System/Library/Libraries), not a
# package's: pkg is not to look for them.
pkg -o SHLIB_REQUIRE_IGNORE_GLOB='libgnustep-*,libobjc.so*,libBlocksRuntime.so*' \
  create -M $WORK/+MANIFEST -r $STAGE -p $WORK/plist -o "$OUT"
mv "$OUT/whitegate-$VERSION.pkg" "$OUT/whitegate-$VERSION-gershwin.pkg"
echo "$OUT/whitegate-$VERSION-gershwin.pkg"
