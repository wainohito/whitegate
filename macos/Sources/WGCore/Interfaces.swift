// The Mac's own networks that lead to virtual machines: the bridges that
// macOS makes for them (bridge100 and up, used by VMware Fusion, Parallels,
// UTM and the like through Apple's vmnet), and older VMware's vmnet1, vmnet8.
// bridge0 is the Thunderbolt Bridge, a real network, and is not one of them.
import Darwin

public struct Subnet: Hashable, Sendable {
	public var interface: String
	public var family: Int32
	public var address: [UInt8]
	public var mask: [UInt8]

	public func contains(_ e: Endpoint) -> Bool {
		guard e.family == family, e.bytes.count == address.count else { return false }
		for i in 0..<address.count where e.bytes[i] & mask[i] != address[i] & mask[i] {
			return false
		}
		return true
	}
}

public enum Interfaces {
	/// Whether the interface leads to virtual machines on this Mac.
	public static func isVirtualMachineInterface(_ name: String) -> Bool {
		if name.hasPrefix("bridge"), let n = Int(name.dropFirst(6)), n >= 100 { return true }
		if name.hasPrefix("vmnet"), Int(name.dropFirst(5)) != nil { return true }
		if name.hasPrefix("vnic"), Int(name.dropFirst(4)) != nil { return true } // older Parallels
		return false
	}

	/// The networks of the virtual machines' interfaces that are up now.
	public static func virtualMachineSubnets() -> [Subnet] {
		var out: [Subnet] = []
		var list: UnsafeMutablePointer<ifaddrs>?
		guard getifaddrs(&list) == 0 else { return [] }
		defer { freeifaddrs(list) }
		var p = list
		while let ifa = p?.pointee {
			defer { p = ifa.ifa_next }
			let name = String(cString: ifa.ifa_name)
			guard isVirtualMachineInterface(name), let a = ifa.ifa_addr, let m = ifa.ifa_netmask else { continue }
			switch Int32(a.pointee.sa_family) {
			case AF_INET:
				let addr = a.withMemoryRebound(to: sockaddr_in.self, capacity: 1) { withUnsafeBytes(of: $0.pointee.sin_addr) { Array($0) } }
				let mask = m.withMemoryRebound(to: sockaddr_in.self, capacity: 1) { withUnsafeBytes(of: $0.pointee.sin_addr) { Array($0) } }
				out.append(Subnet(interface: name, family: AF_INET, address: addr, mask: mask))
			case AF_INET6:
				let addr = a.withMemoryRebound(to: sockaddr_in6.self, capacity: 1) { withUnsafeBytes(of: $0.pointee.sin6_addr) { Array($0) } }
				let mask = m.withMemoryRebound(to: sockaddr_in6.self, capacity: 1) { withUnsafeBytes(of: $0.pointee.sin6_addr) { Array($0) } }
				// Link-local addresses are on every interface; only the bridge's own prefixes tell.
				if addr.first == 0xfe, (addr[1] & 0xc0) == 0x80 { continue }
				out.append(Subnet(interface: name, family: AF_INET6, address: addr, mask: mask))
			default:
				break
			}
		}
		return out
	}
}

extension Interfaces {
	/// The interfaces whose traffic names are read from: up, with an address
	/// other than link-local, not loopback, not the virtual machines' (their
	/// questions are theirs, not this Mac's programs').
	public static func watched() -> Set<String> {
		var out: Set<String> = []
		var list: UnsafeMutablePointer<ifaddrs>?
		guard getifaddrs(&list) == 0 else { return [] }
		defer { freeifaddrs(list) }
		var p = list
		while let ifa = p?.pointee {
			defer { p = ifa.ifa_next }
			let name = String(cString: ifa.ifa_name)
			let flags = Int32(ifa.ifa_flags)
			guard flags & IFF_UP != 0, flags & IFF_RUNNING != 0, flags & IFF_LOOPBACK == 0,
				!isVirtualMachineInterface(name), let a = ifa.ifa_addr else { continue }
			switch Int32(a.pointee.sa_family) {
			case AF_INET:
				out.insert(name)
			case AF_INET6:
				let b = a.withMemoryRebound(to: sockaddr_in6.self, capacity: 1) { withUnsafeBytes(of: $0.pointee.sin6_addr) { Array($0) } }
				if !(b[0] == 0xfe && (b[1] & 0xc0) == 0x80) { out.insert(name) }
			default:
				break
			}
		}
		return out
	}
}

extension Interfaces {
	/// For the inbound rules: the interfaces they apply to (up, and not the
	/// loopback nor the link to the T2 chip), and the networks that count as
	/// the LAN (those of every interface, virtual machines' included, as
	/// address/prefix), with the link-local ones (AirDrop uses them).
	public static func forRules() -> (interfaces: [String], lan: [String]) {
		var ifs = Set<String>(), toT2 = Set<String>()
		var lan: Set<String> = ["fe80::/10", "169.254.0.0/16"]
		var list: UnsafeMutablePointer<ifaddrs>?
		guard getifaddrs(&list) == 0 else { return ([], []) }
		defer { freeifaddrs(list) }
		var p = list
		while let ifa = p?.pointee {
			defer { p = ifa.ifa_next }
			let name = String(cString: ifa.ifa_name)
			let flags = Int32(ifa.ifa_flags)
			guard flags & IFF_UP != 0, flags & IFF_LOOPBACK == 0 else { continue }
			ifs.insert(name)
			guard let a = ifa.ifa_addr, let m = ifa.ifa_netmask else { continue }
			let family = Int32(a.pointee.sa_family)
			var addr: [UInt8], mask: [UInt8]
			switch family {
			case AF_INET:
				addr = a.withMemoryRebound(to: sockaddr_in.self, capacity: 1) { withUnsafeBytes(of: $0.pointee.sin_addr) { Array($0) } }
				mask = m.withMemoryRebound(to: sockaddr_in.self, capacity: 1) { withUnsafeBytes(of: $0.pointee.sin_addr) { Array($0) } }
			case AF_INET6:
				addr = a.withMemoryRebound(to: sockaddr_in6.self, capacity: 1) { withUnsafeBytes(of: $0.pointee.sin6_addr) { Array($0) } }
				mask = m.withMemoryRebound(to: sockaddr_in6.self, capacity: 1) { withUnsafeBytes(of: $0.pointee.sin6_addr) { Array($0) } }
				if Addr.isInternal(Endpoint(family: AF_INET6, bytes: addr, port: 0)) { toT2.insert(name) }
				if addr[0] == 0xfe, (addr[1] & 0xc0) == 0x80 { continue }
			default:
				continue
			}
			lan.insert(cidr(family: family, address: addr, mask: mask))
		}
		return (ifs.subtracting(toT2).sorted(), lan.sorted())
	}

	/// 192.168.0.51 with 255.255.255.0: "192.168.0.0/24".
	public static func cidr(family: Int32, address: [UInt8], mask: [UInt8]) -> String {
		let net = zip(address, mask).map { $0 & $1 }
		let bits = mask.reduce(0) { $0 + $1.nonzeroBitCount }
		return Endpoint(family: family, bytes: net, port: 0).ip + "/\(bits)"
	}
}
