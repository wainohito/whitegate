#!/bin/sh
# Outbound tests of the network/policy module, run on RenkuOS.
# Needs policytest in $P and the host peers of vm/srv/servers.py on $H.
H=${H:-192.168.122.1}
P=${P:-/boot/home/policytest}
L=${L:-/tmp/wgtest}
mkdir -p $L
now() { perl -MTime::HiRes=time -e 'printf "%.2f", time'; }
run() {
	name=$1; shift
	s=$(now); out=$("$@" 2>&1); rc=$?; e=$(now)
	printf '[%s] rc=%s %ss %s\n' "$name" "$rc" "$(perl -e "printf '%.2f', $e-$s")" "$(echo "$out" | tr '\n' ' ' | cut -c1-120)"
}
http() { curl -s -o /dev/null -w '%{http_code}' --max-time ${1:-10} http://$H:8765/; }
udp() { echo hi | nc -u -w 2 $H 8766; }
start() { $P $1 > $L/$1.log 2>&1 & pid=$!; perl -e 'select(undef,undef,undef,0.5)'; }
stop() { kill -INT $pid; wait $pid 2>/dev/null; }

run A-none-tcp http
run A-none-udp udp

start allow
run B-allow-tcp http
run B-allow-tcp-again http
run B-allow-dns curl -s -o /dev/null -w '%{http_code}' --max-time 15 http://example.com/
run B-allow-udp udp
stop

start deny
run C-deny-tcp http
run C-deny-udp udp
stop

start silent
run D-silent-nonblocking curl -s -o /dev/null -w '%{http_code}' --connect-timeout 3 --max-time 4 http://$H:8765/
stop

start late
run E-late-tcp http
stop

run F-after-detach-tcp http

for f in allow deny silent late; do echo "--- $f.log"; cat $L/$f.log; done
