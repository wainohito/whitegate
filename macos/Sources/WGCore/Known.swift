// Other ends that can be named without their host name: this network's DNS
// server, the public DNS services (apps that ask them themselves, often
// encrypted, so their questions can't be read), and Apple's privacy relay
// (iCloud Private Relay, Limit IP Address Tracking), which hides where the
// connection really goes.
import Foundation
import SystemConfiguration

public enum Known {
	static let publicDNS: [String: [String]] = [
		"dns-google": ["8.8.8.8", "8.8.4.4", "2001:4860:4860::8888", "2001:4860:4860::8844"],
		"dns-cloudflare": ["1.1.1.1", "1.0.0.1", "2606:4700:4700::1111", "2606:4700:4700::1001"],
		"dns-quad9": ["9.9.9.9", "149.112.112.112", "2620:fe::fe", "2620:fe::9"],
		"dns-opendns": ["208.67.222.222", "208.67.220.220", "2620:119:35::35", "2620:119:53::53"],
		"dns-adguard": ["94.140.14.14", "94.140.15.15", "2a10:50c0::ad1:ff", "2a10:50c0::ad2:ff"],
	]
	static let byIP: [String: String] = {
		var m: [String: String] = [:]
		for (id, ips) in publicDNS { for ip in ips { m[Addr.normalize(ip) ?? ip] = id } }
		return m
	}()
	/// The relay's entrances, by the name asked for, or the reverse lookup.
	static let relayHosts: Set<String> = ["mask.icloud.com", "mask-h2.icloud.com", "mask-api.icloud.com"]
	static let relayPTRSuffixes = [".akaquill.net"]

	/// What the other end is, if known: an id for Words.known.
	public static func of(ip: String, host: String?, port: Int, dnsServers: Set<String> = []) -> String? {
		if port == 53, dnsServers.contains(ip) { return "dns-network" }
		if let id = byIP[ip] { return id }
		if let h = host {
			if relayHosts.contains(h) || relayPTRSuffixes.contains(where: { h.hasSuffix($0) }) { return "apple-relay" }
		}
		return nil
	}

	/// The DNS servers macOS asks now (as scutil --dns).
	public static func dnsServers() -> Set<String> {
		guard let store = SCDynamicStoreCreate(nil, "whitegated" as CFString, nil, nil),
			let dns = SCDynamicStoreCopyValue(store, "State:/Network/Global/DNS" as CFString) as? [String: Any],
			let servers = dns["ServerAddresses"] as? [String] else { return [] }
		return Set(servers.compactMap { Addr.normalize($0.split(separator: "%").first.map(String.init) ?? $0) })
	}
}

extension Addr {
	/// The address as Endpoint.ip writes it, so that the same address compares equal.
	public static func normalize(_ s: String) -> String? {
		var b4 = in_addr()
		if inet_pton(AF_INET, s, &b4) == 1 {
			return Endpoint(family: AF_INET, bytes: withUnsafeBytes(of: b4) { Array($0) }, port: 0).ip
		}
		var b6 = in6_addr()
		if inet_pton(AF_INET6, s, &b6) == 1 {
			return Endpoint(family: AF_INET6, bytes: withUnsafeBytes(of: b6) { Array($0) }, port: 0).ip
		}
		return nil
	}
}
