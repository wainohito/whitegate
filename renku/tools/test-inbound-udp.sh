#!/bin/sh
# Inbound UDP tests, run on the host: an unconnected UDP socket on the VM
# (perl) records what reaches it. The sender sends twice, a second apart, as
# a program waiting for an answer would.
V=${V:-$HOME/renkuapp/whitegate/vm}
VM=${VM:-192.168.122.211}
S="ssh -F $V/ssh_config renkuvm"
send() { (echo "$1-1"; sleep 1; echo "$1-2") | timeout 4 nc -u -w 1 $VM 9998 >/dev/null 2>&1; sleep 0.5; }
mode() { $S "nohup /boot/home/policytest $1 > /tmp/wgtest/udp-$1.log 2>&1 < /dev/null & echo \$! > /tmp/wgtest/decider"; sleep 1; }
stop() { $S 'kill -INT $(cat /tmp/wgtest/decider); sleep 1'; }

$S 'mkdir -p /tmp/wgtest; rm -f /tmp/wgtest/udp-*.log; : > /tmp/wgtest/udp.txt
nohup perl -MIO::Socket::INET -e '"'"'$|=1; my $s=IO::Socket::INET->new(LocalPort=>9998,Proto=>"udp") or die; open(my $f,">>","/tmp/wgtest/udp.txt"); $f->autoflush(1); while($s->recv(my $d,2048)){print $f $d}'"'"' >/dev/null 2>&1 </dev/null & echo $! > /tmp/wgtest/udpserver'
sleep 1
send none
mode deny; send deny; stop
mode allow; send allow; stop
mode silent; send silent; stop
$S 'kill $(cat /tmp/wgtest/udpserver); echo "received:"; cat /tmp/wgtest/udp.txt; for f in /tmp/wgtest/udp-*.log; do echo "--- $f"; grep -v "tcp.*:22 " $f | grep -v "allow (No error)$" ; done'
