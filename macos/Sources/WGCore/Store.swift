// What was seen: one record per program, direction, protocol, other end
// (by name where known) and port, with how often and when. The same JSON as
// the Linux version (daemon/store.c), so the screens read both alike.
import Foundation

public struct Record {
	public var app: String
	public var kind: String
	public var name: String
	public var nameJa: String?
	public var bundle: String?
	public var bundleID: String?
	public var exe: String?
	public var team: String?
	public var developer: String?
	public var apple = false
	public var uid: Int?
	public var dir: String   // "out" or "in"
	public var proto: String // "tcp" or "udp"
	public var host: String?
	public var hostFrom: String? // where the name came from: "dns", "sni" or "ptr" (Names)
	public var known: String?    // what the other end is, if known: Known.of
	public var ip: String
	public var port: Int
	public var lan: Bool
	public var place: String // "internet", "lan", "vm", "local" or "internal": Addr.place
	public var count = 0
	public var first = 0
	public var last = 0
	public var blocked = 0
	public var lastBlocked = 0

	/// One record per name the program asked for; per address where a
	/// reverse lookup is all there is (it names the server, not the site).
	public var key: String {
		let h = hostFrom == "ptr" ? nil : host.flatMap { $0.isEmpty ? nil : $0 }
		return "\(app)|\(dir)|\(proto)|\(h ?? ip)|\(port)"
	}

	public func json() -> [String: Any] {
		var o: [String: Any] = ["app": app, "kind": kind, "name": name, "dir": dir, "proto": proto,
			"ip": ip, "port": port, "lan": lan, "where": place, "count": count, "first": first, "last": last]
		o["name_ja"] = nameJa
		o["bundle"] = bundle
		o["bundle_id"] = bundleID
		o["icon"] = bundle
		o["exe"] = exe
		o["team"] = team
		o["developer"] = developer
		if apple { o["apple"] = true }
		o["uid"] = uid
		o["host"] = host
		o["host_from"] = hostFrom
		o["known"] = known
		if blocked > 0 {
			o["blocked"] = blocked
			o["last_blocked"] = lastBlocked
		}
		return o
	}

	public init?(json o: [String: Any]) {
		guard let app = o["app"] as? String, let dir = o["dir"] as? String, let proto = o["proto"] as? String,
			let ip = o["ip"] as? String else { return nil }
		self.app = app
		self.dir = dir
		self.proto = proto
		self.ip = ip
		kind = o["kind"] as? String ?? "unknown"
		name = o["name"] as? String ?? app
		nameJa = o["name_ja"] as? String
		bundle = o["bundle"] as? String
		bundleID = o["bundle_id"] as? String
		exe = o["exe"] as? String
		team = o["team"] as? String
		developer = o["developer"] as? String
		apple = o["apple"] as? Bool ?? false
		uid = o["uid"] as? Int
		host = o["host"] as? String
		hostFrom = o["host_from"] as? String
		known = o["known"] as? String
		port = o["port"] as? Int ?? 0
		lan = o["lan"] as? Bool ?? false
		place = o["where"] as? String ?? (lan ? "lan" : "internet")
		count = o["count"] as? Int ?? 0
		first = o["first"] as? Int ?? 0
		last = o["last"] as? Int ?? 0
		blocked = o["blocked"] as? Int ?? 0
		lastBlocked = o["last_blocked"] as? Int ?? 0
	}

	public init(proc p: ProcInfo, dir: String, proto: String, host: String?, ip: String, port: Int, lan: Bool,
		place: String? = nil) {
		app = p.app
		kind = p.kind
		name = p.name
		nameJa = p.nameJa
		bundle = p.bundle
		bundleID = p.bundleID
		exe = p.exe
		team = p.team
		developer = p.developer
		apple = p.apple
		uid = p.uid
		self.dir = dir
		self.proto = proto
		self.host = host
		self.ip = ip
		self.port = port
		self.lan = lan
		self.place = place ?? (lan ? "lan" : "internet")
	}
}

public final class Store {
	public static let maxRecords = 5000

	public private(set) var records: [String: Record] = [:]
	/// The programs that have records (Record.app).
	public private(set) var apps: Set<String> = []
	public private(set) var generation = 0
	private let path: String?
	private var saved = 0

	/// path: the JSON file to keep it in, or nil to keep it in memory only.
	public init(path: String?) {
		self.path = path
		guard let path, let data = FileManager.default.contents(atPath: path),
			let a = try? JSONSerialization.jsonObject(with: data) as? [[String: Any]] else { return }
		for o in a {
			if let r = Record(json: o) { records[r.key] = r }
		}
		apps = Set(records.values.map(\.app))
		saved = generation
	}

	public func add(_ r: Record, blocked: Bool = false, now: Int = Int(Date().timeIntervalSince1970)) {
		var rec = records[r.key] ?? {
			var n = r
			n.first = now
			return n
		}()
		rec.ip = r.ip
		if blocked {
			rec.blocked += 1
			rec.lastBlocked = now
		} else {
			rec.count += 1
			rec.last = now
		}
		records[rec.key] = rec
		apps.insert(rec.app)
		trim()
		generation += 1
	}

	/// Gives the record a name found after it was made; returns its key,
	/// which changes with the name. Records that become one are added up.
	@discardableResult
	public func name(_ key: String, host: String?, from: String?, known: String?) -> String {
		guard var r = records.removeValue(forKey: key) else { return key }
		if let host {
			r.host = host
			r.hostFrom = from
		}
		if let known { r.known = known }
		if var o = records[r.key] {
			o.count += r.count
			o.blocked += r.blocked
			o.first = o.first == 0 ? r.first : min(o.first, r.first == 0 ? o.first : r.first)
			o.last = max(o.last, r.last)
			o.lastBlocked = max(o.lastBlocked, r.lastBlocked)
			o.ip = r.last >= o.last ? r.ip : o.ip
			records[o.key] = o
		} else {
			records[r.key] = r
		}
		generation += 1
		return r.key
	}

	/// The records of the address that have no name yet.
	public func unnamed(ip: String) -> [String] {
		records.values.filter { $0.ip == ip && $0.host == nil && $0.known == nil }.map(\.key)
	}

	/// Forgets everything, or (before: a time) the records last seen before it.
	/// Returns how many were forgotten.
	@discardableResult
	public func clear(before: Int? = nil) -> Int {
		let n = records.count
		if let before {
			records = records.filter { max($0.value.last, $0.value.lastBlocked) >= before }
		} else {
			records.removeAll()
		}
		apps = Set(records.values.map(\.app))
		generation += 1
		return n - records.count
	}

	public func json() -> [[String: Any]] {
		records.values.sorted { $0.last > $1.last }.map { $0.json() }
	}

	/// Writes the file if anything changed since the last time.
	public func save() throws {
		guard let path, saved != generation else { return }
		let data = try JSONSerialization.data(withJSONObject: json(), options: [.sortedKeys])
		try FileManager.default.createDirectory(atPath: (path as NSString).deletingLastPathComponent,
			withIntermediateDirectories: true)
		try data.write(to: URL(fileURLWithPath: path), options: .atomic)
		saved = generation
	}

	/// Keeps the newest records when there are too many.
	private func trim() {
		guard records.count > Self.maxRecords else { return }
		let old = records.values.sorted { max($0.last, $0.lastBlocked) < max($1.last, $1.lastBlocked) }
		for r in old.prefix(records.count - Self.maxRecords) { records[r.key] = nil }
		apps = Set(records.values.map(\.app))
	}
}
