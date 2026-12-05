// The names of the other ends: what the programs asked DNS for and what
// their TLS connections asked for (read by whitegated, CNames), else what a
// reverse lookup says. Kept in memory only, newest first.
import Darwin
import Foundation

public struct HostName: Equatable, Sendable {
	public var name: String
	public var from: String // "dns", "sni" (TLS), "quic" or "ptr" (a reverse lookup)
	public var seen: Int
}

public final class Names: @unchecked Sendable {
	public static let max = 50_000

	private let lock = NSLock()
	private var byIP: [String: HostName] = [:]
	private var bySocket: [String: HostName] = [:] // "port|ip": one TLS connection

	public init() {}

	public var count: Int { lock.withLock { byIP.count } }

	/// Notes a name for an address; lport: the TLS connection's own port.
	/// A reverse lookup never replaces what the program itself asked for.
	public func note(ip: String, name: String, from: String, lport: Int? = nil,
		now: Int = Int(Date().timeIntervalSince1970)) {
		var n = name.lowercased()
		while n.hasSuffix(".") { n.removeLast() }
		guard !n.isEmpty else { return }
		let h = HostName(name: n, from: from, seen: now)
		lock.withLock {
			if from == "ptr", let old = byIP[ip], old.from != "ptr" { return }
			byIP[ip] = h
			if let lport { bySocket["\(lport)|\(ip)"] = h }
			if byIP.count > Self.max { byIP = Self.newest(byIP) }
			if bySocket.count > Self.max { bySocket = Self.newest(bySocket) }
		}
	}

	/// The name of the address, the connection's own first.
	public func lookup(ip: String, lport: Int? = nil) -> HostName? {
		lock.withLock {
			if let lport, let h = bySocket["\(lport)|\(ip)"] { return h }
			return byIP[ip]
		}
	}

	private static func newest(_ m: [String: HostName]) -> [String: HostName] {
		Dictionary(uniqueKeysWithValues: m.sorted { $0.value.seen > $1.value.seen }.prefix(max / 2).map { ($0.key, $0.value) })
	}

	/// What a reverse lookup (PTR) says of the address, if anything. It may
	/// take a while: not on a queue that others wait for.
	public static func reverse(_ ip: String) -> String? {
		var ss = sockaddr_storage()
		var len: socklen_t
		if ip.contains(":") {
			var a = sockaddr_in6()
			a.sin6_len = UInt8(MemoryLayout<sockaddr_in6>.size)
			a.sin6_family = sa_family_t(AF_INET6)
			guard inet_pton(AF_INET6, ip, &a.sin6_addr) == 1 else { return nil }
			withUnsafeMutableBytes(of: &ss) { $0.storeBytes(of: a, as: sockaddr_in6.self) }
			len = socklen_t(MemoryLayout<sockaddr_in6>.size)
		} else {
			var a = sockaddr_in()
			a.sin_len = UInt8(MemoryLayout<sockaddr_in>.size)
			a.sin_family = sa_family_t(AF_INET)
			guard inet_pton(AF_INET, ip, &a.sin_addr) == 1 else { return nil }
			withUnsafeMutableBytes(of: &ss) { $0.storeBytes(of: a, as: sockaddr_in.self) }
			len = socklen_t(MemoryLayout<sockaddr_in>.size)
		}
		var host = [CChar](repeating: 0, count: Int(NI_MAXHOST))
		let r = withUnsafePointer(to: &ss) {
			$0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
				getnameinfo($0, len, &host, socklen_t(host.count), nil, 0, NI_NAMEREQD)
			}
		}
		guard r == 0 else { return nil }
		let s = String(cString: host)
		return s.isEmpty || s == ip ? nil : s
	}
}
