// The sockets every process has open, from libproc (root sees them all):
// what is listening, and everything, as lsof -i shows it. Nothing is left
// out; what each is gets said instead. See macos/spikes/sockets/.
import Darwin

public struct Listener: Hashable, Sendable {
	public var pid: Int
	public var proto: String // "tcp" or "udp"
	public var local: Endpoint

	/// Who can reach it: "any" (every network: 0.0.0.0 or ::, all of this
	/// Mac's addresses), "network" (the network of the one address it is
	/// bound to), "vm" (only the virtual machines on this Mac: an address of
	/// their bridge), "local" (only this Mac) or "internal" (only the T2 chip).
	public func reach(vm: [Subnet] = []) -> String {
		if Addr.isInternal(local) { return "internal" }
		if local.isLoopback { return "local" }
		if local.isAny { return "any" }
		if vm.contains(where: { $0.contains(local) }) { return "vm" }
		return "network"
	}

	/// "service": waits for others to connect. "client": a UDP socket on an
	/// ephemeral port, an app's own end of a conversation, which answers
	/// only those it talks to.
	public var role: String {
		proto == "udp" && Sockets.ephemeral.contains(local.port) ? "client" : "service"
	}
}

/// One socket, as lsof -i lists it.
public struct SocketInfo: Sendable {
	public var pid: Int
	public var proto: String          // "tcp" or "udp"
	public var local: Endpoint?
	public var remote: Endpoint?
	public var state: String          // TCP: LISTEN, ESTABLISHED…; UDP: ""
	/// "unbound": no port yet (lsof's *:*), "listening", "connected", "open"
	/// (a UDP socket with a port, talking to anyone it sends to).
	public var status: String {
		if state == "LISTEN" { return "listening" }
		if let r = remote, !r.isUnset { return "connected" }
		if local == nil || local!.port == 0 { return "unbound" }
		return proto == "tcp" ? state.lowercased() : "open"
	}
}

public enum Sockets {
	/// Where UDP sockets get a port when they ask for none (macOS's ephemeral range).
	public static let ephemeral = 49152...65535

	static let tcpStates = ["CLOSED", "LISTEN", "SYN_SENT", "SYN_RECEIVED", "ESTABLISHED", "CLOSE_WAIT",
		"FIN_WAIT_1", "CLOSING", "LAST_ACK", "FIN_WAIT_2", "TIME_WAIT"]

	/// TCP sockets in LISTEN, and UDP sockets bound to a port and not connected.
	/// The same socket is listed once: launchd opens the sockets of the
	/// services it starts and hands them over (netbiosd's 137 and 138), and
	/// a socket both hold counts as the service's.
	public static func listeners() -> [Listener] {
		var bySocket: [UInt64: Listener] = [:] // the kernel's socket -> who listens
		var order: [UInt64] = []
		for (pid, si) in everySocket() {
			let l: Listener
			if si.psi.soi_kind == Int32(SOCKINFO_TCP) {
				let tcp = si.psi.soi_proto.pri_tcp
				guard tcp.tcpsi_state == TSI_S_LISTEN, let e = endpoint(tcp.tcpsi_ini, foreign: false) else { continue }
				l = Listener(pid: Int(pid), proto: "tcp", local: e)
			} else if si.psi.soi_kind == Int32(SOCKINFO_IN), si.psi.soi_protocol == IPPROTO_UDP {
				let ini = si.psi.soi_proto.pri_in
				guard let e = endpoint(ini, foreign: false), e.port != 0,
					let f = endpoint(ini, foreign: true), f.isUnset else { continue }
				l = Listener(pid: Int(pid), proto: "udp", local: e)
			} else {
				continue
			}
			let so = si.psi.soi_so
			if let had = bySocket[so] {
				if had.pid == 1, l.pid != 1 { bySocket[so] = l }
				continue
			}
			bySocket[so] = l
			order.append(so)
		}
		var seen = Set<Listener>()
		return order.compactMap { bySocket[$0] }.filter { seen.insert($0).inserted }
	}

	/// Every TCP and UDP socket, one entry per process that holds it (as lsof -i).
	public static func all() -> [SocketInfo] {
		var out: [SocketInfo] = []
		for (pid, si) in everySocket() {
			if si.psi.soi_kind == Int32(SOCKINFO_TCP) {
				let tcp = si.psi.soi_proto.pri_tcp
				let s = Int(tcp.tcpsi_state)
				out.append(SocketInfo(pid: Int(pid), proto: "tcp", local: endpoint(tcp.tcpsi_ini, foreign: false),
					remote: endpoint(tcp.tcpsi_ini, foreign: true), state: s < tcpStates.count ? tcpStates[s] : "\(s)"))
			} else if si.psi.soi_kind == Int32(SOCKINFO_IN) {
				let ini = si.psi.soi_proto.pri_in
				let proto = si.psi.soi_protocol == IPPROTO_UDP ? "udp" : "ip\(si.psi.soi_protocol)"
				out.append(SocketInfo(pid: Int(pid), proto: proto, local: endpoint(ini, foreign: false),
					remote: endpoint(ini, foreign: true), state: ""))
			}
		}
		return out
	}

	static func everySocket() -> [(Int32, socket_fdinfo)] {
		allPids().flatMap { pid in sockets(of: pid).map { (pid, $0) } }
	}

	static func allPids() -> [Int32] {
		let n = proc_listallpids(nil, 0)
		guard n > 0 else { return [] }
		var pids = [Int32](repeating: 0, count: Int(n) + 64)
		let got = proc_listallpids(&pids, Int32(pids.count * MemoryLayout<Int32>.size))
		return pids.prefix(Int(max(got, 0))).filter { $0 > 0 }
	}

	static func sockets(of pid: Int32) -> [socket_fdinfo] {
		let size = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, nil, 0)
		guard size > 0 else { return [] }
		let stride = MemoryLayout<proc_fdinfo>.stride
		var fds = [proc_fdinfo](repeating: proc_fdinfo(), count: Int(size) / stride + 16)
		let got = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, &fds, Int32(fds.count * stride))
		guard got > 0 else { return [] }
		var out: [socket_fdinfo] = []
		for fd in fds.prefix(Int(got) / stride) where fd.proc_fdtype == UInt32(PROX_FDTYPE_SOCKET) {
			var si = socket_fdinfo()
			let n = proc_pidfdinfo(pid, fd.proc_fd, PROC_PIDFDSOCKETINFO, &si, Int32(MemoryLayout<socket_fdinfo>.size))
			guard n == Int32(MemoryLayout<socket_fdinfo>.size) else { continue }
			guard si.psi.soi_family == AF_INET || si.psi.soi_family == AF_INET6 else { continue }
			out.append(si)
		}
		return out
	}

	static func endpoint(_ ini: in_sockinfo, foreign: Bool) -> Endpoint? {
		let port = Int(UInt16(bigEndian: UInt16(truncatingIfNeeded: foreign ? ini.insi_fport : ini.insi_lport)))
		if ini.insi_vflag & UInt8(INI_IPV4) != 0 {
			let a = foreign ? ini.insi_faddr.ina_46.i46a_addr4 : ini.insi_laddr.ina_46.i46a_addr4
			return Endpoint(family: AF_INET, bytes: withUnsafeBytes(of: a) { Array($0) }, port: port)
		}
		if ini.insi_vflag & UInt8(INI_IPV6) != 0 {
			let a = foreign ? ini.insi_faddr.ina_6 : ini.insi_laddr.ina_6
			return Endpoint(family: AF_INET6, bytes: withUnsafeBytes(of: a) { Array($0) }, port: port)
		}
		return nil
	}
}
