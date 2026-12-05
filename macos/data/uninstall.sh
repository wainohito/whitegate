#!/bin/sh
# Takes WhiteGate Lite away: sudo /usr/local/libexec/whitegate/uninstall
#   --keep-log   keep the log, the notes and the rules (in
#                /Library/Application Support/WhiteGate)
LABEL=org.whitegate.whitegated
[ "$(id -u)" = 0 ] || { echo "run: sudo $0"; exit 1; }
# Stopping whitegated takes its pf rules away and gives pf back.
/bin/launchctl bootout system/$LABEL 2>/dev/null
/bin/rm -f /Library/LaunchDaemons/$LABEL.plist /usr/local/bin/whitegatectl /var/run/whitegate.sock /var/log/whitegated.log
/bin/rm -rf "/Applications/WhiteGate Lite.app" /Applications/WhiteGate.app
if [ "${1:-}" != "--keep-log" ]; then
	/bin/rm -rf "/Library/Application Support/WhiteGate"
fi
/usr/sbin/pkgutil --forget org.whitegate.WhiteGateLite.pkg >/dev/null 2>&1
/bin/rm -rf /usr/local/libexec/whitegate
echo "WhiteGate Lite is gone."
