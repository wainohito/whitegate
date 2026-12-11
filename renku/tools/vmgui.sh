#!/bin/sh
# Drives the test VM's screen from the host (QEMU monitor through libvirt;
# the VM has a USB tablet, so positions are screen pixels).
#   vmgui.sh click X Y [right]   vmgui.sh move X Y
#   vmgui.sh key KEY...          (QEMU names: ret, esc, tab, ctrl-w, a, ...)
#   vmgui.sh type TEXT           (ASCII letters, digits, space, . / : -)
#   vmgui.sh shot FILE           (a screenshot, copied to the host)
DOM=${DOM:-RenkuOS1203}
V=${V:-$HOME/renkuapp/whitegate/vm}
hmp() { virsh -c qemu:///system qemu-monitor-command "$DOM" --hmp "$1" > /dev/null; }
qmp() { virsh -c qemu:///system qemu-monitor-command "$DOM" "{\"execute\":\"input-send-event\",\"arguments\":{\"events\":[$1]}}" > /dev/null; }
# Screen pixels to the tablet's 0..32767.
W=${W:-1440}
H=${H:-900}
abs() { qmp "{\"type\":\"abs\",\"data\":{\"axis\":\"x\",\"value\":$(( $1 * 32767 / (W - 1) ))}},{\"type\":\"abs\",\"data\":{\"axis\":\"y\",\"value\":$(( $2 * 32767 / (H - 1) ))}}"; }
btn() { qmp "{\"type\":\"btn\",\"data\":{\"down\":$2,\"button\":\"$1\"}}"; }
pause() { timeout "$1" tail -f /dev/null; }
case "$1" in
move) abs "$2" "$3" ;;
click)
	abs "$2" "$3"; pause 0.2
	b=left; [ "$4" = right ] && b=right
	btn $b true; pause 0.1; btn $b false ;;
key) shift; for k in "$@"; do hmp "sendkey $k"; pause 0.15; done ;;
type)
	echo "$2" | fold -w1 | while IFS= read -r c; do
		case "$c" in
		'') k=spc ;; .) k=dot ;; /) k=slash ;; :) k=shift-semicolon ;; -) k=minus ;;
		[A-Z]) k=shift-$(echo "$c" | tr A-Z a-z) ;;
		*) k=$c ;;
		esac
		hmp "sendkey $k"; pause 0.08
	done ;;
shot)
	ssh -F "$V/ssh_config" renkuvm "screenshot -s /tmp/vmgui.png > /dev/null 2>&1; true"
	scp -F "$V/ssh_config" -q renkuvm:/tmp/vmgui.png "$2" ;;
*) echo "usage: vmgui.sh click X Y [right] | move X Y | key K... | type TEXT | shot FILE" >&2; exit 2 ;;
esac
