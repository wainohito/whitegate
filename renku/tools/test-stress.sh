#!/bin/sh
# Stress: 8 parallel loops of short connections (TCP and UDP) while deciders
# come and go, one of them killed without detaching. Run on RenkuOS.
H=${H:-192.168.122.1}
P=${P:-/boot/home/policytest}
L=/tmp/wgtest; mkdir -p $L; rm -f $L/stress-*
worker() {
	ok=0; bad=0
	for i in $(seq 1 40); do
		if curl -s -o /dev/null --max-time 5 http://$H:8765/; then ok=$((ok+1)); else bad=$((bad+1)); fi
		echo x | nc -u -w 1 $H 8766 >/dev/null 2>&1
	done
	echo "worker $1: ok=$ok failed=$bad" > $L/stress-$1
}
for w in 1 2 3 4 5 6 7 8; do worker $w & done
for round in 1 2 3; do
	$P allow > $L/stress-allow-$round.log 2>&1 & d=$!; sleep 3; kill -INT $d; wait $d
	$P late > /dev/null 2>&1 & d=$!; sleep 2; kill -INT $d; wait $d
	$P allow > /dev/null 2>&1 & d=$!; sleep 2; kill -KILL $d; wait $d 2>/dev/null
		# killed: the module notices on its next question
	$P allow > /dev/null 2>&1 & d=$!; sleep 2; kill -INT $d; wait $d
done
wait
cat $L/stress-[0-9]*
grep -c "^#" $L/stress-allow-*.log
grep net_policy /boot/system/var/log/syslog | tail -4
uptime
