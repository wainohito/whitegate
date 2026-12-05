#!/bin/bash
# Spike: can whitegated keep its own pf rules, in an anchor under
# com.apple, without touching /etc/pf.conf? See docs/macos-lite.md,
# "先に確かめること" 2.
#
#   sudo ./pf-spike.sh start   enable pf (with a reference), load the anchor,
#                              check the rules work and what keeps them
#   sudo ./pf-spike.sh check   is pf still on, is the anchor still there?
#                              (run after sleep, after a reboot, after an update)
#   sudo ./pf-spike.sh clean   take everything away again
#
# Results go to ../results/pf-*.txt. The test port is 18766 on this Mac only.
set -u
cd "$(dirname "$0")"
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }

ANCHOR="com.apple/150.WhiteGate"
PORT=18766
RES=../results
TOKEN_FILE="$RES/pf-token"
mkdir -p "$RES"
OUT="$RES/pf-$1-$(date +%Y%m%d-%H%M%S).txt"
exec > >(tee "$OUT") 2>&1

say() { printf '\n== %s\n' "$*"; }

pf_enabled() { pfctl -s info 2>/dev/null | head -1; }
anchor_rules() { pfctl -a "$ANCHOR" -s rules 2>/dev/null; }

# Rules as whitegated would write them: the port open to the LAN only, the
# rest refused. A connection from 127.0.0.1 stands in for "from the
# Internet" (not in the LAN list), one from this Mac's LAN address for
# "from the LAN".
rules() {
	cat <<EOF
pass in quick proto tcp from { 10.0.0.0/8, 172.16.0.0/12, 192.168.0.0/16 } to any port $PORT
block drop in quick proto tcp from any to any port $PORT
EOF
}

try_connect() { # prints "connected" or "refused/timeout"
	if curl -s -m 3 -o /dev/null "http://127.0.0.1:$PORT/"; then echo connected; else echo "no connection"; fi
}

server_start() {
	mkdir -p /tmp/wg-pf-spike && echo hi > /tmp/wg-pf-spike/index.html
	(cd /tmp/wg-pf-spike && exec python3 -I -m http.server $PORT --bind 0.0.0.0 >/dev/null 2>&1) &
	SERVER=$!
	# Wait until it answers (python3 takes a few seconds to start), before
	# any rule is loaded or while the port isn't refused.
	for _ in $(seq 40); do
		lsof -nP -iTCP:$PORT -sTCP:LISTEN >/dev/null 2>&1 && return
		sleep 0.25
	done
	echo "test server did not start"
}

case "${1:-}" in
start)
	say "macOS"; sw_vers
	say "pf before"; pf_enabled
	say "enable pf with a reference (pfctl -E)"
	pfctl -E 2>&1 | tee "$RES/pf-enable.log"
	sed -n 's/.*Token : \([0-9]*\).*/\1/p' "$RES/pf-enable.log" > "$TOKEN_FILE"
	echo "token: $(cat "$TOKEN_FILE")"
	pf_enabled

	server_start
	say "without rules (expect: connected)"; try_connect
	say "load $ANCHOR"
	rules | pfctl -a "$ANCHOR" -f - 2>&1
	anchor_rules
	say "from 127.0.0.1, not LAN (expect: no connection)"
	try_connect
	say "from this Mac's LAN address $(ipconfig getifaddr en0) (expect: connected, LAN rule)"
	curl -s -m 3 -o /dev/null "http://$(ipconfig getifaddr en0):$PORT/" && echo connected || echo "no connection"

	say "reload the main ruleset as launchd does at boot (pfctl -f /etc/pf.conf)"
	pfctl -f /etc/pf.conf 2>&1 | grep -v '^$'
	echo "anchor afterwards:"; anchor_rules; echo "(end)"
	say "after the reload (expect: no connection if the anchor survived)"; try_connect

	say "toggle the Application Firewall and back"
	ALF=$(/usr/libexec/ApplicationFirewall/socketfilterfw --getglobalstate)
	echo "$ALF"
	case "$ALF" in
	*enabled*) /usr/libexec/ApplicationFirewall/socketfilterfw --setglobalstate off >/dev/null
		/usr/libexec/ApplicationFirewall/socketfilterfw --setglobalstate on >/dev/null ;;
	*) /usr/libexec/ApplicationFirewall/socketfilterfw --setglobalstate on >/dev/null
		sleep 1
		/usr/libexec/ApplicationFirewall/socketfilterfw --setglobalstate off >/dev/null ;;
	esac
	/usr/libexec/ApplicationFirewall/socketfilterfw --getglobalstate
	pf_enabled
	echo "anchor afterwards:"; anchor_rules; echo "(end)"
	say "after the firewall toggle (expect: no connection)"; try_connect

	kill "$SERVER" 2>/dev/null; wait "$SERVER" 2>/dev/null
	say "left in place: pf reference $(cat "$TOKEN_FILE") and $ANCHOR"
	echo "Now: sleep and wake, then run 'sudo ./pf-spike.sh check'; then reboot and run it again."
	;;
check)
	say "macOS"; sw_vers | tr '\n' ' '; echo
	say "uptime"; uptime
	say "pf"; pf_enabled
	say "pf references"; pfctl -s References 2>/dev/null || echo "(no -s References)"
	say "$ANCHOR"; anchor_rules; echo "(end)"
	say "anchors under com.apple"; pfctl -a com.apple -s Anchors 2>/dev/null
	server_start
	say "connect from loopback (no connection = rules still bite)"; try_connect
	kill "$SERVER" 2>/dev/null; wait "$SERVER" 2>/dev/null
	;;
clean)
	pfctl -a "$ANCHOR" -F all 2>&1 | grep -v '^$'
	if [ -s "$TOKEN_FILE" ]; then pfctl -X "$(cat "$TOKEN_FILE")" 2>&1; rm -f "$TOKEN_FILE"; fi
	pf_enabled
	rm -rf /tmp/wg-pf-spike
	;;
*)
	echo "usage: sudo $0 start|check|clean"; exit 2 ;;
esac
chown -R "${SUDO_UID:-0}:${SUDO_GID:-0}" "$RES"
