#!/bin/sh
# Inbound tests of the network/policy module, run on the host: the VM
# listens on TCP 9999 and UDP 9998; policytest decides there.
V=${V:-$HOME/renkuapp/whitegate/vm}
VM=${VM:-192.168.122.211}
S="ssh -F $V/ssh_config renkuvm"
now() { date +%s.%N; }
tcp() { timeout 12 nc -z -w 10 $VM 9999 >/dev/null 2>&1 && echo connected || echo "failed($?)"; }
udp() { echo ping | timeout 4 nc -u -w 2 $VM 9998 >/dev/null 2>&1; $S 'cat /tmp/wgtest/udp.txt 2>/dev/null; : > /tmp/wgtest/udp.txt'; }
run() { name=$1; shift; s=$(now); out=$("$@" 2>&1); e=$(now); printf '[%s] %.2fs %s\n' "$name" "$(echo "$e - $s" | bc)" "$(echo $out | cut -c1-100)"; }
# Haiku has no pkill: the decider's team is kept in a file.
mode() { $S "mkdir -p /tmp/wgtest; nohup /boot/home/policytest $1 > /tmp/wgtest/in-$1.log 2>&1 < /dev/null & echo \$! > /tmp/wgtest/decider"; }
stop() { $S 'kill -INT $(cat /tmp/wgtest/decider) 2>/dev/null; sleep 1'; }

$S 'mkdir -p /tmp/wgtest; rm -f /tmp/wgtest/in-*.log; : > /tmp/wgtest/udp.txt
nohup sh -c "while true; do echo ok | nc -l -p 9999 >/dev/null; done" >/dev/null 2>&1 < /dev/null & echo \$! > /tmp/wgtest/listeners
nohup sh -c "while true; do nc -u -l -p 9998 >> /tmp/wgtest/udp.txt; done" >/dev/null 2>&1 < /dev/null & echo \$! >> /tmp/wgtest/listeners'
sleep 1

run G-none-tcp tcp
run G-none-udp udp
mode deny; sleep 1
run H-deny-tcp tcp
run H-deny-udp udp
stop
mode silent; sleep 1
run I-silent-tcp tcp
stop
mode late; sleep 1
run J-late-tcp tcp
stop
mode allow; sleep 1
run K-allow-tcp tcp
run K-allow-udp udp
stop
# The decider dies: outbound must keep working, inbound must be refused.
mode crash; sleep 1
$S true   # this SSH connection is asked about and allowed for good
sleep 6
run L-gone-ssh $S echo still-reachable
run L-gone-out-tcp $S 'curl -s -o /dev/null -w %{http_code} --max-time 10 http://192.168.122.1:8765/'
run L-gone-out-dns $S 'curl -s -o /dev/null -w %{http_code} --max-time 15 http://example.com/'
run L-gone-in-tcp tcp
# A new decider takes over.
mode allow; sleep 1
run M-reattach-tcp tcp
stop
run N-detached-tcp tcp
$S 'kill $(cat /tmp/wgtest/listeners); for t in $(ps | grep "nc -.*l -p 999" | grep -v grep | awk "{print \$(NF-3)}"); do kill $t; done
for f in /tmp/wgtest/in-*.log; do echo "--- $f"; cat $f; done; grep net_policy /boot/system/var/log/syslog | tail -8'
