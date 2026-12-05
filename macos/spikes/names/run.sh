#!/bin/bash
# Run as root: sudo ./run.sh [SECONDS]  (browse a few sites meanwhile)
cd "$(dirname "$0")" || exit 1
[ "$(id -u)" = 0 ] || { echo "run: sudo $0"; exit 1; }
mkdir -p results
s=${1:-90}
echo "watching en0 for $s seconds: open a few web pages meanwhile..."
date +%s > results/start
./namespike -i en0 "$s" > results/names.tsv
echo "done: $(grep -c ^dns results/names.tsv) DNS answers, $(grep -c ^sni results/names.tsv) TLS site names"
chown -R "$SUDO_USER" results
