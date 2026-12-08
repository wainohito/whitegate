#!/bin/sh
# Takes away WhiteGate Lite or Olaireky. whitegated, the service both use,
# goes with the last of them.
#   sudo /usr/local/libexec/whitegate/uninstall                 WhiteGate Lite
#   sudo /usr/local/libexec/whitegate/uninstall --app olaireky  Olaireky
#   sudo /usr/local/libexec/whitegate/uninstall --all           both, and whitegated
#   --keep-log   when whitegated goes, keep its log, notes, rules and traffic
#                (in /Library/Application Support/WhiteGate)
LABEL=org.whitegate.whitegated
WG="/Applications/WhiteGate Lite.app"
OL="/Applications/Olaireky.app"
APP=whitegate
KEEP=0
while [ $# -gt 0 ]; do
	case "$1" in
	--keep-log) KEEP=1 ;;
	--all) APP=all ;;
	--app)
		shift
		APP="${1:-}"
		;;
	*)
		echo "usage: $0 [--app whitegate|olaireky | --all] [--keep-log]" >&2
		exit 2
		;;
	esac
	shift
done
[ "$(id -u)" = 0 ] || { echo "run: sudo $0"; exit 1; }

case "$APP" in
whitegate | all)
	/bin/rm -rf "$WG" /Applications/WhiteGate.app
	/usr/sbin/pkgutil --forget org.whitegate.WhiteGateLite.pkg >/dev/null 2>&1
	echo "WhiteGate Lite is gone."
	;;
esac
case "$APP" in
olaireky | all)
	/bin/rm -rf "$OL"
	/usr/sbin/pkgutil --forget org.olaireky.Olaireky.pkg >/dev/null 2>&1
	echo "Olaireky is gone."
	;;
esac
case "$APP" in
whitegate | olaireky | all) ;;
*)
	echo "usage: $0 [--app whitegate|olaireky | --all] [--keep-log]" >&2
	exit 2
	;;
esac

# whitegated stays while an app uses it.
if [ -d "$WG" ]; then
	echo "whitegated stays: WhiteGate Lite uses it."
	exit 0
fi
if [ -d "$OL" ]; then
	echo "whitegated stays: Olaireky uses it."
	exit 0
fi

# Stopping whitegated takes its pf rules away and gives pf back.
/bin/launchctl bootout system/$LABEL 2>/dev/null
/bin/rm -f /Library/LaunchDaemons/$LABEL.plist /usr/local/bin/whitegatectl /var/run/whitegate.sock /var/log/whitegated.log
if [ "$KEEP" = 0 ]; then
	/bin/rm -rf "/Library/Application Support/WhiteGate"
fi
/usr/sbin/pkgutil --forget org.whitegate.whitegated.pkg >/dev/null 2>&1
/bin/rm -rf /usr/local/libexec/whitegate
echo "whitegated is gone."
