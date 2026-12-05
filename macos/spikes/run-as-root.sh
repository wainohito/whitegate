#!/bin/sh
# Run the spikes as root and save what they report in results/.
#   sudo ./run-as-root.sh
set -e
cd "$(dirname "$0")"
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
mkdir -p results
echo "== libproc, one pass as root"
sockets/.build/release/sockspike | tee results/root-sockspike.txt | head -4
echo "== NetworkStatistics as root, 15 s (DNS lookups and curl meanwhile)"
nstat/nstatspike 15 > results/root-nstat.txt 2> results/root-nstat.err &
w=$!
sleep 1
for h in www.apple.com www.debian.org example.com; do
	dscacheutil -flushcache
	curl -s -o /dev/null "https://$h/" || true
	sleep 1
done
wait $w
cat results/root-nstat.err
echo "programs seen:"
awk -F'\t' '{print $3}' results/root-nstat.txt | sort | uniq -c | sort -rn | head -25
chown -R "${SUDO_UID:-0}:${SUDO_GID:-0}" results
