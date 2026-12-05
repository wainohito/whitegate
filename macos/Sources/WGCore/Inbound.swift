// Who may connect to the services waiting on this Mac: a choice per program
// (its record key, "app"), kept in rules.json, and the pf rules made of it.
// Per program rather than per port: AirPlay and Continuity (rapportd,
// sharingd) take a new port each time they start.
import Darwin
import Foundation

public struct ServiceRule: Equatable, Sendable {
	/// "any" (every network), "lan" (the networks this Mac is on) or "none".
	public var accept: String
	/// While accept is "any" for a while: until when, and what comes back then.
	public var until: Int?
	public var back: String?

	public init(accept: String, until: Int? = nil, back: String? = nil) {
		self.accept = accept
		self.until = until
		self.back = back
	}

	public func json() -> [String: Any] {
		var o: [String: Any] = ["accept": accept]
		o["until"] = until
		o["back"] = back
		return o
	}

	init?(json o: [String: Any]) {
		guard let a = o["accept"] as? String, Inbound.choices.contains(a) else { return nil }
		self.init(accept: a, until: o["until"] as? Int, back: o["back"] as? String)
	}
}

/// A service waiting now, as the rules see it.
public struct Waiting: Hashable, Sendable {
	public var app: String
	public var proto: String
	public var port: Int

	public init(app: String, proto: String, port: Int) {
		self.app = app
		self.proto = proto
		self.port = port
	}
}

public final class Inbound {
	public static let choices = ["any", "lan", "none"]
	/// Never refused: DHCP. Its client's answers (68, and 546 for IPv6) come
	/// before this Mac knows its network: refusing them cuts it off. Its
	/// servers (67, 547: bootpd, dhcp6d) run only while macOS shares its
	/// network, with virtual machines or Internet Sharing, and give them
	/// their addresses: refusing them cuts those off.
	public static let alwaysOpen: Set<String> = ["67/udp", "68/udp", "546/udp", "547/udp"]

	public private(set) var on = false
	public private(set) var services: [String: ServiceRule] = [:]
	let path: String?

	public init(path: String?) {
		self.path = path
		guard let path, let d = FileManager.default.contents(atPath: path),
			let o = try? JSONSerialization.jsonObject(with: d) as? [String: Any] else { return }
		on = o["on"] as? Bool ?? false
		for (app, r) in o["services"] as? [String: [String: Any]] ?? [:] {
			if let rule = ServiceRule(json: r) { services[app] = rule }
		}
	}

	public func json() -> [String: Any] {
		["on": on, "services": services.mapValues { $0.json() }]
	}

	public func save() throws {
		guard let path else { return }
		let d = try JSONSerialization.data(withJSONObject: json(), options: [.prettyPrinted, .sortedKeys])
		try d.write(to: URL(fileURLWithPath: path), options: .atomic)
	}

	/// Turning it on: the services waiting now keep working on the LAN
	/// (AirPlay, AirDrop, Continuity); those that come later start refused.
	public func turn(on: Bool, waiting: [Waiting]) {
		if on, !self.on {
			for w in waiting where services[w.app] == nil { services[w.app] = ServiceRule(accept: "lan") }
		}
		self.on = on
	}

	/// New programs waiting: refused until someone chooses. Returns those added.
	@discardableResult
	public func adopt(_ waiting: [Waiting]) -> [String] {
		guard on else { return [] }
		var added: [String] = []
		for w in waiting where services[w.app] == nil {
			services[w.app] = ServiceRule(accept: "none")
			added.append(w.app)
		}
		return added
	}

	/// accept for good, or "any" for some minutes (then back to what it was).
	public func set(_ app: String, accept: String, minutes: Int? = nil, now: Int) {
		let before = services[app]
		if let minutes, minutes > 0 {
			let back = before?.until != nil ? before?.back : before?.accept
			services[app] = ServiceRule(accept: "any", until: now + minutes * 60, back: back ?? "none")
		} else {
			services[app] = ServiceRule(accept: accept)
		}
	}

	/// Ends what was for a while. Returns whether anything changed.
	public func expire(now: Int) -> Bool {
		var changed = false
		for (app, r) in services {
			if let until = r.until, until <= now {
				services[app] = ServiceRule(accept: r.back ?? "none")
				changed = true
			}
		}
		return changed
	}

	public func accept(_ app: String) -> String { services[app]?.accept ?? "none" }

	/// What each port of the waiting services gets: when programs share a port,
	/// the most open of theirs (mDNSResponder's 5353, shared by browsers).
	public func ports(_ waiting: [Waiting]) -> [String: String] {
		let open = ["none": 0, "lan": 1, "any": 2]
		var out: [String: String] = [:]
		for w in waiting {
			let key = "\(w.port)/\(w.proto)"
			if Self.alwaysOpen.contains(key) { continue }
			let a = accept(w.app)
			if let had = out[key], open[had]! >= open[a]! { continue }
			out[key] = a
		}
		return out
	}

	/// The rules of the pf anchor: on the interfaces given (not lo0, nor the
	/// T2 chip's), new TCP connections and UDP packets to the ports: from the
	/// LAN passed for "lan", then the rest refused. Replies to this Mac's own
	/// connections pass (pf's state), and so does everything on ports nobody
	/// chose for. No table: the LAN's networks are written in the rule.
	public static func ruleset(ports: [String: String], interfaces: [String], lan: [String]) -> String {
		var lines = ["# WhiteGate Lite: who may connect to the services waiting on this Mac."]
		let ifs = interfaces.sorted()
		guard !ifs.isEmpty else { return lines.joined(separator: "\n") + "\n" }
		let on = ifs.count == 1 ? ifs[0] : "{ " + ifs.joined(separator: " ") + " }"
		let nets = lan.isEmpty ? ["fe80::/10"] : lan
		let from = nets.count == 1 ? nets[0] : "{ " + nets.joined(separator: ", ") + " }"
		func list(_ accept: [String], _ proto: String) -> String? {
			let ps = ports.filter { accept.contains($0.value) && $0.key.hasSuffix("/" + proto) }
				.compactMap { Int($0.key.split(separator: "/")[0]) }.sorted()
			if ps.isEmpty { return nil }
			return ps.count == 1 ? "\(ps[0])" : "{ " + ps.map(String.init).joined(separator: " ") + " }"
		}
		for proto in ["tcp", "udp"] {
			let flags = proto == "tcp" ? " flags S/SA" : ""
			if let ps = list(["lan"], proto) {
				lines.append("pass in quick on \(on) proto \(proto) from \(from) to any port \(ps)\(flags) keep state")
			}
			if let ps = list(["lan", "none"], proto) {
				lines.append("block drop in quick on \(on) proto \(proto) from any to any port \(ps)\(flags)")
			}
		}
		return lines.joined(separator: "\n") + "\n"
	}
}
