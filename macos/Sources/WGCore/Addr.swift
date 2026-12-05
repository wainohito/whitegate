// Addresses: what kind of place the other end is (as daemon/addr.c).
import Darwin

/// One end of a connection, IPv4-mapped IPv6 addresses taken as IPv4.
public struct Endpoint: Hashable, Sendable {
	public var family: Int32  // AF_INET or AF_INET6
	public var bytes: [UInt8] // 4 or 16
	public var port: Int

	public init(family: Int32, bytes: [UInt8], port: Int) {
		if family == AF_INET6, bytes.count == 16, bytes[0..<10].allSatisfy({ $0 == 0 }),
			bytes[10] == 0xff, bytes[11] == 0xff {
			self.family = AF_INET
			self.bytes = Array(bytes[12..<16])
		} else {
			self.family = family
			self.bytes = bytes
			// The kernel keeps a link-local address's scope (the interface)
			// inside it, in the second 16 bits: fe80:4::…. Not part of the address.
			if family == AF_INET6, bytes.count == 16, bytes[0] == 0xfe, bytes[1] & 0xc0 == 0x80 {
				self.bytes[2] = 0
				self.bytes[3] = 0
			}
		}
		self.port = port
	}

	public init?(_ ss: sockaddr_storage) {
		var ss = ss
		switch Int32(ss.ss_family) {
		case AF_INET:
			let sin = withUnsafeBytes(of: &ss) { $0.load(as: sockaddr_in.self) }
			let b = withUnsafeBytes(of: sin.sin_addr) { Array($0) }
			self.init(family: AF_INET, bytes: b, port: Int(UInt16(bigEndian: sin.sin_port)))
		case AF_INET6:
			let sin6 = withUnsafeBytes(of: &ss) { $0.load(as: sockaddr_in6.self) }
			let b = withUnsafeBytes(of: sin6.sin6_addr) { Array($0) }
			self.init(family: AF_INET6, bytes: b, port: Int(UInt16(bigEndian: sin6.sin6_port)))
		default:
			return nil
		}
	}

	public var ip: String { Addr.string(family: family, bytes: bytes) }
	public var isAny: Bool { bytes.allSatisfy { $0 == 0 } }
	public var isLoopback: Bool { Addr.isLoopback(family: family, bytes: bytes) }
	public var isLAN: Bool { Addr.isLAN(family: family, bytes: bytes) }
	/// Unset: nothing on the other end yet (a flow just made, a UDP socket not connected).
	public var isUnset: Bool { isAny || port == 0 }
}

public enum Addr {
	public static func string(family: Int32, bytes: [UInt8]) -> String {
		var buf = [CChar](repeating: 0, count: Int(INET6_ADDRSTRLEN))
		let ok = bytes.withUnsafeBufferPointer { b in
			inet_ntop(family, b.baseAddress, &buf, socklen_t(buf.count)) != nil
		}
		return ok ? String(cString: buf) : "?"
	}

	public static func isLoopback(family: Int32, bytes: [UInt8]) -> Bool {
		if family == AF_INET { return bytes.first == 127 }
		return bytes.count == 16 && bytes[0..<15].allSatisfy { $0 == 0 } && bytes[15] == 1
	}

	/// The local network, as daemon/addr.c wg_addr_is_lan.
	public static func isLAN(family: Int32, bytes a: [UInt8]) -> Bool {
		if family == AF_INET {
			guard a.count == 4 else { return false }
			return a[0] == 10 || (a[0] == 172 && (a[1] & 0xf0) == 16) ||
				(a[0] == 192 && a[1] == 168) || (a[0] == 169 && a[1] == 254) ||
				(a[0] >= 224 && a[0] <= 239) || (a[0] == 100 && (a[1] & 0xc0) == 64) ||
				a[0] == 127 || a == [255, 255, 255, 255]
		}
		guard a.count == 16 else { return false }
		return (a[0] & 0xfe) == 0xfc ||                 // fc00::/7
			(a[0] == 0xfe && (a[1] & 0xc0) == 0x80) ||  // fe80::/10
			a[0] == 0xff || isLoopback(family: family, bytes: a)
	}

	/// Where the other end is: "internet", "lan", "vm" (a virtual machine on
	/// this Mac, by the networks in vm: Interfaces.virtualMachineSubnets),
	/// "local" (this Mac) or "internal" (the T2 chip, a part inside this Mac).
	public static func place(local: Endpoint?, remote: Endpoint, vm: [Subnet] = []) -> String {
		if isInternal(remote) || (local.map { isInternal($0) } ?? false) { return "internal" }
		if remote.isLoopback { return "local" }
		if vm.contains(where: { $0.contains(remote) }) { return "vm" }
		if remote.isLAN { return "lan" }
		return "internet"
	}

	/// The link between macOS and the T2 chip (Apple's iBridge, ac:de:48:…):
	/// part of the Mac itself, not of any network.
	public static func isInternal(_ e: Endpoint) -> Bool {
		e.family == AF_INET6 && e.bytes.count == 16 &&
			Array(e.bytes[0..<2]) == [0xfe, 0x80] && Array(e.bytes[8..<11]) == [0xae, 0xde, 0x48]
	}
}
