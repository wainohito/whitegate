#!/bin/sh
# whitegated on the test VM, driven from the host: decisions by the rules,
# questions answered through whitegatectl, modes, records, stopping.
# Needs whitegated running on the VM from /boot/home/wg and the host peers
# of vm/srv/servers.py.
V=${V:-$HOME/renkuapp/whitegate/vm}
VM=${VM:-192.168.122.211}
S="ssh -F $V/ssh_config renkuvm"
CTL=/boot/home/wg/whitegatectl
H=192.168.122.1
step() { printf '\n== %s\n' "$*"; }
curl_vm() { $S "curl -s -o /dev/null -w '%{http_code} %{time_total}s' --max-time ${2:-10} $1"; echo; }

step "1 no agent: curl isn't in the rules, refused without asking"
$S "$CTL status"
curl_vm http://$H:8765/

step "2 an agent: curl is asked about; answered allow always from another shell"
$S "( $CTL agent > /tmp/agent.log 2>&1 & echo \$! > /tmp/agent.pid )"
sleep 1
$S "$CTL status | head -2"
$S "( curl -s -o /dev/null -w '%{http_code} %{time_total}s' --max-time 40 http://$H:8765/ > /tmp/curl1.out 2>&1 & )"
sleep 2
$S "cat /tmp/agent.log; $CTL pending"
ID=$($S "$CTL pending" | awk 'NR==1{print $1}')
$S "$CTL answer $ID allow always"
sleep 2
$S 'echo "curl: $(cat /tmp/curl1.out)"'
echo "again, now by the rule:"; curl_vm http://$H:8765/

step "3 a name from DNS: example.com asked about, refused once"
$S "( curl -s -o /dev/null -w '%{http_code} %{time_total}s' --max-time 40 http://example.com/ > /tmp/curl2.out 2>&1 & )"
sleep 3
$S "$CTL pending"
ID=$($S "$CTL pending" | awk 'NR==1{print $1}')
$S "$CTL answer $ID deny"
sleep 2
$S 'echo "curl: $(cat /tmp/curl2.out)"'

step "4 an incoming connection to a new service: refused (services start refused)"
$S '( nc -l -p 9999 > /dev/null 2>&1 & echo $! > /tmp/nc.pid )'
sleep 1
timeout 6 nc -z -w 4 $VM 9999 && echo "connected (wrong)" || echo "refused/unreachable (right)"
$S "$CTL call GetRules" | grep -o '"/boot/system/bin/nc":{[^}]*}'
$S 'kill $(cat /tmp/nc.pid) 2>/dev/null'

step "5 log mode: everything goes through and is recorded"
$S "$CTL mode log | head -1"
curl_vm http://$H:8765/ 
$S "wget -q -O /dev/null http://$H:8765/ && echo wget ok"
$S "$CTL call GetLog" | grep -o '"app":"[^"]*wget[^"]*"' | head -1

step "6 sockets: listeners and connections, by program"
$S "$CTL call GetListeners" | grep -o '"app":"[^"]*","kind":"[^"]*"' | sort -u | head
$S "$CTL call GetConnections" | grep -o '"app":"[^"]*"' | sort -u | head

step "7 off: whitegated lets go of the kernel"
$S "$CTL off | head -1"
$S "grep net_policy /boot/system/var/log/syslog | tail -2"
$S "$CTL mode normal | head -1"

step "8 records of what was refused"
$S "$CTL call GetLog" | python3 -c '
import json,sys
for r in json.load(sys.stdin):
    if r.get("blocked"): print("blocked:", r.get("app"), r.get("host") or r.get("ip"), r.get("port"), "x", r.get("blocked"))
'

step "agent's view"
$S 'cat /tmp/agent.log; kill $(cat /tmp/agent.pid)'
sleep 3
$S "$CTL status | head -2"
