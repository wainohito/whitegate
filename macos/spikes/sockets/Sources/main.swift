// sockspike: list every process's TCP and UDP sockets with libproc, the way
// whitegated would, and measure what it reaches.
//
//   sockspike                       one pass: counts and the connections found
//   sockspike --watch 10 --every 1000
//                                   pass every 1000 ms for 10 s: distinct
//                                   connections seen, and the cost of a pass
//
// Run once as yourself and once with sudo to compare.
import Darwin
import Foundation

struct Conn: Hashable {
	var pid: Int32
	var exe: String
	var proto: String  // tcp, udp
	var local: String
	var remote: String
	var state: String  // TCP state, or "" for UDP
}

struct Pass {
	var pids = 0         // processes in the system
	var readable = 0     // processes whose file table we could read
	var denied = 0       // EPERM on the file table
	var sockets = 0      // IPv4/IPv6 sockets seen
	var conns: [Conn] = []
}

let tcpStates = ["CLOSED", "LISTEN", "SYN_SENT", "SYN_RECEIVED", "ESTABLISHED", "CLOSE_WAIT",
	"FIN_WAIT_1", "CLOSING", "LAST_ACK", "FIN_WAIT_2", "TIME_WAIT"]

func addrString(_ ini: in_sockinfo, foreign: Bool) -> String {
	let port = Int(UInt16(bigEndian: UInt16(truncatingIfNeeded: foreign ? ini.insi_fport : ini.insi_lport)))
	var buf = [CChar](repeating: 0, count: Int(INET6_ADDRSTRLEN))
	if ini.insi_vflag & UInt8(INI_IPV4) != 0 {
		var a = foreign ? ini.insi_faddr.ina_46.i46a_addr4 : ini.insi_laddr.ina_46.i46a_addr4
		inet_ntop(AF_INET, &a, &buf, socklen_t(buf.count))
		return "\(String(cString: buf)):\(port)"
	}
	var a = foreign ? ini.insi_faddr.ina_6 : ini.insi_laddr.ina_6
	inet_ntop(AF_INET6, &a, &buf, socklen_t(buf.count))
	return "[\(String(cString: buf))]:\(port)"
}

func exePath(_ pid: Int32) -> String {
	var buf = [CChar](repeating: 0, count: Int(MAXPATHLEN) * 4)
	return proc_pidpath(pid, &buf, UInt32(buf.count)) > 0 ? String(cString: buf) : "?"
}

func allPids() -> [Int32] {
	let n = proc_listallpids(nil, 0)
	var pids = [Int32](repeating: 0, count: Int(n) + 64)
	let got = proc_listallpids(&pids, Int32(pids.count * MemoryLayout<Int32>.size))
	return Array(pids.prefix(Int(max(got, 0)))).filter { $0 > 0 }
}

func scan() -> Pass {
	var pass = Pass()
	for pid in allPids() {
		pass.pids += 1
		let size = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, nil, 0)
		if size <= 0 {
			if errno == EPERM { pass.denied += 1 }
			continue
		}
		let count = Int(size) / MemoryLayout<proc_fdinfo>.stride + 16
		var fds = [proc_fdinfo](repeating: proc_fdinfo(), count: count)
		let got = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, &fds, Int32(count * MemoryLayout<proc_fdinfo>.stride))
		if got <= 0 {
			if errno == EPERM { pass.denied += 1 }
			continue
		}
		pass.readable += 1
		var exe: String?
		for fd in fds.prefix(Int(got) / MemoryLayout<proc_fdinfo>.stride)
		where fd.proc_fdtype == UInt32(PROX_FDTYPE_SOCKET) {
			var si = socket_fdinfo()
			let n = proc_pidfdinfo(pid, fd.proc_fd, PROC_PIDFDSOCKETINFO, &si, Int32(MemoryLayout<socket_fdinfo>.size))
			guard n == Int32(MemoryLayout<socket_fdinfo>.size) else { continue }
			let family = si.psi.soi_family
			guard family == AF_INET || family == AF_INET6 else { continue }
			pass.sockets += 1
			let kind = si.psi.soi_kind
			var conn = Conn(pid: pid, exe: "", proto: "", local: "", remote: "", state: "")
			if kind == Int32(SOCKINFO_TCP) {
				let tcp = si.psi.soi_proto.pri_tcp
				conn.proto = "tcp"
				conn.local = addrString(tcp.tcpsi_ini, foreign: false)
				conn.remote = addrString(tcp.tcpsi_ini, foreign: true)
				let s = Int(tcp.tcpsi_state)
				conn.state = s < tcpStates.count ? tcpStates[s] : "\(s)"
			} else if kind == Int32(SOCKINFO_IN) {
				let ini = si.psi.soi_proto.pri_in
				conn.proto = "udp"
				conn.local = addrString(ini, foreign: false)
				conn.remote = addrString(ini, foreign: true)
			} else {
				continue
			}
			if exe == nil { exe = exePath(pid) }
			conn.exe = exe!
			pass.conns.append(conn)
		}
	}
	return pass
}

func now() -> Double {
	var t = timespec()
	clock_gettime(CLOCK_MONOTONIC, &t)
	return Double(t.tv_sec) + Double(t.tv_nsec) / 1e9
}

func cpuSeconds() -> Double {
	var u = rusage()
	getrusage(RUSAGE_SELF, &u)
	return Double(u.ru_utime.tv_sec + u.ru_stime.tv_sec) + Double(u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e6
}

func isOutbound(_ c: Conn) -> Bool {
	c.state != "LISTEN" && !c.remote.hasPrefix("0.0.0.0:0") && !c.remote.hasPrefix("[::]:0")
}

// Arguments
var watch = 0.0, every = 1000.0, verbose = false
var args = CommandLine.arguments.dropFirst().makeIterator()
while let a = args.next() {
	switch a {
	case "--watch": watch = Double(args.next() ?? "") ?? 10
	case "--every": every = Double(args.next() ?? "") ?? 1000
	case "-v": verbose = true
	default:
		FileHandle.standardError.write("usage: sockspike [--watch SECONDS] [--every MS] [-v]\n".data(using: .utf8)!)
		exit(2)
	}
}

print("uid: \(getuid())  euid: \(geteuid())")

if watch <= 0 {
	let t0 = now(), c0 = cpuSeconds()
	let p = scan()
	let wall = (now() - t0) * 1000, cpu = (cpuSeconds() - c0) * 1000
	let out = p.conns.filter(isOutbound)
	print("processes: \(p.pids)  readable: \(p.readable)  denied: \(p.denied)")
	print("inet sockets: \(p.sockets)  with a remote end: \(out.count)  listening: \(p.conns.filter { $0.state == "LISTEN" }.count)")
	print(String(format: "one pass: %.1f ms wall, %.1f ms CPU", wall, cpu))
	let byExe = Dictionary(grouping: out, by: { $0.exe })
	print("programs with a remote end: \(byExe.count)")
	for (exe, cs) in byExe.sorted(by: { $0.value.count > $1.value.count }) {
		print("  \(cs.count)\t\(exe)")
		if verbose {
			for c in cs { print("      \(c.proto) \(c.local) -> \(c.remote) \(c.state)") }
		}
	}
	exit(0)
}

var seen = Set<Conn>()
var passes = 0, wallTotal = 0.0, cpuTotal = 0.0, wallMax = 0.0
let end = now() + watch
while now() < end {
	let t0 = now(), c0 = cpuSeconds()
	let p = scan()
	let w = now() - t0
	wallTotal += w; wallMax = max(wallMax, w); cpuTotal += cpuSeconds() - c0; passes += 1
	for c in p.conns where isOutbound(c) {
		var k = c
		k.state = ""  // count a connection once, whatever state it was in
		seen.insert(k)
	}
	let rest = every / 1000 - (now() - t0)
	if rest > 0 { usleep(useconds_t(rest * 1e6)) }
}
print("passes: \(passes) every \(Int(every)) ms over \(Int(watch)) s")
print(String(format: "a pass: %.1f ms wall on average, %.1f ms at most; CPU %.1f%% of one core",
	wallTotal / Double(passes) * 1000, wallMax * 1000, cpuTotal / watch * 100))
print("distinct connections with a remote end: \(seen.count)")
let byExe = Dictionary(grouping: seen, by: { $0.exe })
for (exe, cs) in byExe.sorted(by: { $0.value.count > $1.value.count }) {
	print("  \(cs.count)\t\(exe)")
	if verbose {
		for c in cs.sorted(by: { $0.remote < $1.remote }) { print("      \(c.proto) \(c.local) -> \(c.remote)") }
	}
}
