// How much each program sent and received, and to where, over time: kept in
// SQLite (traffic.sqlite) for the screens (Olaireky, and WhiteGate later).
//
// Bytes are as NetworkStatistics counts them: what TCP and UDP carried
// (TLS and HTTP included, the IP and TCP headers not).
//
// Three tables of the same columns, one row per time slot, program (and the
// user running it), protocol, direction, other end and port:
//   minutes  60 s slots, kept Retention.minutes
//   hours    3600 s slots, kept Retention.hours
//   days     local days, kept Retention.days
// The other end ("remote") is the name the program asked for where known
// (DNS, TLS, QUIC), else the address; "" when NetworkStatistics never told
// it (a UDP socket sending to many). A reverse lookup's name is shown, not
// grouped by: it names the server, not the site (as Store does).
import Foundation

public final class Traffic {
	public static let schema = 1

	public struct Retention {
		public var minutes = 2 * 86400
		public var hours = 90 * 86400
		public var days = 730 * 86400
		public init() {}
	}

	/// Where the bytes went, as the daemon tells it.
	public struct Target {
		public var proto: String      // "tcp" or "udp"
		public var dir: String        // "out" or "in"
		public var remote: String     // what rows are grouped by: the name, else the address, else ""
		public var port: Int          // the other end's port; for "in", the port here
		public var ip: String?
		public var host: String?
		public var hostFrom: String?  // "dns", "sni", "quic" or "ptr"
		public var place: String      // Addr.place, or "unknown"
		public var known: String?

		public init(proto: String, dir: String, remote: String, port: Int, ip: String? = nil, host: String? = nil,
			hostFrom: String? = nil, place: String, known: String? = nil) {
			self.proto = proto
			self.dir = dir
			self.remote = remote
			self.port = port
			self.ip = ip
			self.host = host
			self.hostFrom = hostFrom
			self.place = place
			self.known = known
		}
	}

	struct Key: Hashable {
		var t: Int
		var app: String
		var uid: Int
		var proto: String
		var dir: String
		var remote: String
		var port: Int
	}

	struct Sum {
		var rx = 0
		var tx = 0
		var flows = 0
		var target: Target
	}

	public var retention = Retention()
	private let db: SQLite
	private var pending: [Key: Sum] = [:]
	private var programs: [String: ProcInfo] = [:] // "app|uid": the latest seen
	private var lastPrune = 0

	/// path: the database file, or ":memory:".
	public init(path: String) throws {
		db = try SQLite(path: path)
		try db.exec("PRAGMA journal_mode=WAL")
		try db.exec("PRAGMA synchronous=NORMAL")
		let columns = """
			t INTEGER NOT NULL, app_id INTEGER NOT NULL, proto TEXT NOT NULL, dir TEXT NOT NULL,
			remote TEXT NOT NULL, port INTEGER NOT NULL,
			ip TEXT, host TEXT, host_from TEXT, place TEXT, known TEXT,
			rx INTEGER NOT NULL DEFAULT 0, tx INTEGER NOT NULL DEFAULT 0, flows INTEGER NOT NULL DEFAULT 0,
			PRIMARY KEY (t, app_id, proto, dir, remote, port)
			"""
		try db.exec("""
			CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT);
			CREATE TABLE IF NOT EXISTS apps (
				id INTEGER PRIMARY KEY, app TEXT NOT NULL, uid INTEGER NOT NULL,
				name TEXT, name_ja TEXT, kind TEXT, bundle TEXT, bundle_id TEXT, exe TEXT, team TEXT,
				developer TEXT, apple INTEGER NOT NULL DEFAULT 0, first INTEGER, last INTEGER,
				UNIQUE (app, uid));
			CREATE TABLE IF NOT EXISTS minutes (\(columns)) WITHOUT ROWID;
			CREATE TABLE IF NOT EXISTS hours (\(columns)) WITHOUT ROWID;
			CREATE TABLE IF NOT EXISTS days (\(columns)) WITHOUT ROWID;
			CREATE TABLE IF NOT EXISTS usage (t INTEGER PRIMARY KEY, cpu REAL, memory INTEGER, flows INTEGER);
			INSERT OR IGNORE INTO meta VALUES ('schema', '\(Self.schema)');
			""")
	}

	// MARK: - Counting

	/// Adds bytes seen at time t (seconds since 1970) to its minute.
	/// newFlow: the first bytes of a flow, which counts it once.
	public func add(at t: Int, proc: ProcInfo, target: Target, rx: Int, tx: Int, newFlow: Bool = false) {
		guard rx > 0 || tx > 0 || newFlow else { return }
		let uid = proc.uid ?? -1
		programs["\(proc.app)|\(uid)"] = proc
		let k = Key(t: t - t % 60, app: proc.app, uid: uid, proto: target.proto, dir: target.dir,
			remote: target.remote, port: target.port)
		var s = pending[k] ?? Sum(target: target)
		s.rx += rx
		s.tx += tx
		if newFlow { s.flows += 1 }
		s.target = target
		pending[k] = s
	}

	/// Whether anything waits to be written.
	public var hasPending: Bool { !pending.isEmpty }

	/// Writes what was counted since the last time, in one transaction.
	public func flush(now: Int = Int(Date().timeIntervalSince1970)) throws {
		guard !pending.isEmpty else { return }
		let sums = pending
		let progs = programs
		pending.removeAll()
		programs.removeAll()
		do {
			try db.transaction {
				var ids: [String: Int] = [:]
				for (key, p) in progs {
					let uid = p.uid ?? -1
					let row = try db.query("""
						INSERT INTO apps (app, uid, name, name_ja, kind, bundle, bundle_id, exe, team, developer, apple, first, last)
						VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
						ON CONFLICT (app, uid) DO UPDATE SET name = excluded.name, name_ja = excluded.name_ja,
							kind = excluded.kind, bundle = COALESCE(excluded.bundle, bundle),
							bundle_id = COALESCE(excluded.bundle_id, bundle_id), exe = COALESCE(excluded.exe, exe),
							team = COALESCE(excluded.team, team), developer = COALESCE(excluded.developer, developer),
							apple = excluded.apple, last = excluded.last
						RETURNING id
						""", [p.app, uid, p.name, p.nameJa, p.kind, p.bundle, p.bundleID, p.exe, p.team, p.developer,
							p.apple, now, now])
					ids[key] = row.first?.first as? Int
				}
				for (table, slot) in [("minutes", { (t: Int) in t }), ("hours", { (t: Int) in t - t % 3600 }),
					("days", { (t: Int) in Self.dayStart(t) })] {
					// Minutes that fall in one hour (or day) are added up first.
					var rows: [Key: Sum] = [:]
					for (k, s) in sums {
						var k2 = k
						k2.t = slot(k.t)
						var r = rows[k2] ?? Sum(target: s.target)
						r.rx += s.rx
						r.tx += s.tx
						r.flows += s.flows
						r.target = s.target
						rows[k2] = r
					}
					try db.run("""
						INSERT INTO \(table) (t, app_id, proto, dir, remote, port, ip, host, host_from, place, known, rx, tx, flows)
						VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
						ON CONFLICT (t, app_id, proto, dir, remote, port) DO UPDATE SET
							ip = COALESCE(excluded.ip, ip), host = COALESCE(excluded.host, host),
							host_from = COALESCE(excluded.host_from, host_from), place = excluded.place,
							known = COALESCE(excluded.known, known),
							rx = rx + excluded.rx, tx = tx + excluded.tx, flows = flows + excluded.flows
						""", rows.compactMap { k, s in
							guard let id = ids["\(k.app)|\(k.uid)"] else { return nil }
							let g = s.target
							return [k.t, id, k.proto, k.dir, k.remote, k.port, g.ip, g.host, g.hostFrom, g.place, g.known,
								s.rx, s.tx, s.flows]
						})
				}
			}
		} catch {
			// Kept for the next time, rather than lost.
			for (k, s) in sums {
				var p = pending[k] ?? Sum(target: s.target)
				p.rx += s.rx
				p.tx += s.tx
				p.flows += s.flows
				pending[k] = p
			}
			programs.merge(progs) { new, _ in new }
			throw error
		}
		if now - lastPrune >= 3600 {
			lastPrune = now
			try prune(now: now)
		}
	}

	/// Forgets what is older than the retention, table by table.
	public func prune(now: Int = Int(Date().timeIntervalSince1970)) throws {
		try db.transaction {
			try db.run("DELETE FROM minutes WHERE t < ?", [[now - retention.minutes]])
			try db.run("DELETE FROM hours WHERE t < ?", [[now - retention.hours]])
			try db.run("DELETE FROM days WHERE t < ?", [[now - retention.days]])
			try db.run("DELETE FROM usage WHERE t < ?", [[now - retention.minutes]])
			try db.run("""
				DELETE FROM apps WHERE id NOT IN (SELECT app_id FROM days UNION SELECT app_id FROM hours
					UNION SELECT app_id FROM minutes)
				""")
		}
	}

	/// Forgets everything, or (before: a time) what came before it.
	public func clear(before: Int? = nil) throws {
		pending = pending.filter { before != nil && $0.key.t >= before! }
		try db.transaction {
			for table in ["minutes", "hours", "days", "usage"] {
				if let before {
					try db.run("DELETE FROM \(table) WHERE t < ?", [[before]])
				} else {
					try db.run("DELETE FROM \(table)")
				}
			}
			if before == nil { try db.run("DELETE FROM apps") }
		}
	}

	/// The daemon's own load: CPU (percent of one core) and memory (bytes)
	/// over the last minute, kept with the traffic.
	public func noteUsage(at t: Int, cpu: Double, memory: Int, flows: Int) {
		try? db.run("INSERT OR REPLACE INTO usage VALUES (?, ?, ?, ?)", [[t - t % 60, cpu, memory, flows]])
	}

	// MARK: - Reading

	/// The table for a time from since on: the finest that still holds it.
	func table(since: Int, now: Int) -> (name: String, step: Int) {
		if since >= now - retention.minutes { return ("minutes", 60) }
		if since >= now - retention.hours { return ("hours", 3600) }
		return ("days", 86400)
	}

	struct Row {
		var t: Int
		var app: [String: Any]
		var uid: Int
		var proto: String
		var dir: String
		var remote: String
		var port: Int
		var ip: String?
		var host: String?
		var hostFrom: String?
		var place: String
		var known: String?
		var rx: Int
		var tx: Int
		var flows: Int
	}

	/// The rows from since to until, of the programs mine lets through (by
	/// the user running them), of the places asked for (all if nil).
	func rows(since: Int, until: Int?, places: Set<String>?, app: String?, mine: (Int?) -> Bool,
		now: Int) throws -> (rows: [Row], step: Int) {
		try flush(now: now)
		let (table, step) = table(since: since, now: now)
		let from = table == "days" ? Self.dayStart(since) : since - since % step
		let rs = try db.query("""
			SELECT s.t, a.app, a.uid, a.name, a.name_ja, a.kind, a.bundle, a.bundle_id, a.exe, a.team, a.developer, a.apple,
				s.proto, s.dir, s.remote, s.port, s.ip, s.host, s.host_from, s.place, s.known, s.rx, s.tx, s.flows
			FROM \(table) s JOIN apps a ON a.id = s.app_id
			WHERE s.t >= ? AND s.t < ? AND (? IS NULL OR a.app = ?)
			""", [from, until ?? Int.max, app, app])
		var out: [Row] = []
		for r in rs {
			let uid = r[2] as? Int ?? -1
			guard mine(uid < 0 ? nil : uid) else { continue }
			let place = r[19] as? String ?? "unknown"
			if let places, !places.contains(place) { continue }
			var a: [String: Any] = ["app": r[1] as? String ?? "?", "name": r[3] as? String ?? "?",
				"kind": r[5] as? String ?? "unknown"]
			a["name_ja"] = r[4] as? String
			a["bundle"] = r[6] as? String
			a["icon"] = r[6] as? String
			a["bundle_id"] = r[7] as? String
			a["exe"] = r[8] as? String
			a["team"] = r[9] as? String
			a["developer"] = r[10] as? String
			if r[11] as? Int == 1 { a["apple"] = true }
			if uid >= 0 { a["uid"] = uid }
			out.append(Row(t: r[0] as? Int ?? 0, app: a, uid: uid, proto: r[12] as? String ?? "",
				dir: r[13] as? String ?? "", remote: r[14] as? String ?? "", port: r[15] as? Int ?? 0,
				ip: r[16] as? String, host: r[17] as? String, hostFrom: r[18] as? String, place: place,
				known: r[20] as? String, rx: r[21] as? Int ?? 0, tx: r[22] as? Int ?? 0, flows: r[23] as? Int ?? 0))
		}
		return (out, step)
	}

	/// The totals from since to until, by "app" (each with its top other
	/// ends) or by "remote" (each with the programs that talked to it),
	/// most bytes first. A program run by two users is two programs here.
	public func totals(since: Int, until: Int? = nil, by: String = "app", places: Set<String>? = nil,
		top: Int = 3, mine: (Int?) -> Bool = { _ in true },
		now: Int = Int(Date().timeIntervalSince1970)) throws -> [String: Any] {
		let (rows, step) = try rows(since: since, until: until, places: places, app: nil, mine: mine, now: now)
		struct Group {
			var info: [String: Any]
			var rx = 0
			var tx = 0
			var flows = 0
			var parts: [String: (info: [String: Any], rx: Int, tx: Int)] = [:]
			var ports: [String: (info: [String: Any], rx: Int, tx: Int)] = [:]
		}
		var groups: [String: Group] = [:]
		for r in rows {
			var remoteInfo: [String: Any] = ["remote": r.remote, "where": r.place]
			remoteInfo["ip"] = r.ip
			remoteInfo["host"] = r.host
			remoteInfo["host_from"] = r.hostFrom
			remoteInfo["known"] = r.known
			let (key, info, partKey, partInfo): (String, [String: Any], String, [String: Any]) = by == "remote"
				? ("\(r.remote)|\(r.place)", remoteInfo, "\(r.app["app"]!)|\(r.uid)", r.app)
				: ("\(r.app["app"]!)|\(r.uid)", r.app, "\(r.remote)|\(r.place)", remoteInfo)
			var g = groups[key] ?? Group(info: info)
			g.rx += r.rx
			g.tx += r.tx
			g.flows += r.flows
			var p = g.parts[partKey] ?? (partInfo, 0, 0)
			p.rx += r.rx
			p.tx += r.tx
			g.parts[partKey] = p
			var q = g.ports["\(r.proto)|\(r.dir)|\(r.port)"] ?? (["proto": r.proto, "dir": r.dir, "port": r.port], 0, 0)
			q.rx += r.rx
			q.tx += r.tx
			g.ports["\(r.proto)|\(r.dir)|\(r.port)"] = q
			groups[key] = g
		}
		let sorted = groups.values.sorted { $0.rx + $0.tx > $1.rx + $1.tx }
		var total = (rx: 0, tx: 0)
		let list: [[String: Any]] = sorted.map { g in
			total.rx += g.rx
			total.tx += g.tx
			var o = g.info
			o["rx"] = g.rx
			o["tx"] = g.tx
			o["flows"] = g.flows
			let parts = g.parts.values.sorted { $0.rx + $0.tx > $1.rx + $1.tx }
			o[by == "remote" ? "apps" : "remotes"] = parts.prefix(top).map { p -> [String: Any] in
				var q = p.info
				q["rx"] = p.rx
				q["tx"] = p.tx
				return q
			}
			o[by == "remote" ? "app_count" : "remote_count"] = parts.count
			o["ports"] = g.ports.values.sorted { $0.rx + $0.tx > $1.rx + $1.tx }.prefix(top).map { p -> [String: Any] in
				var q = p.info
				q["rx"] = p.rx
				q["tx"] = p.tx
				return q
			}
			return o
		}
		return ["since": since, "until": until ?? now, "step": step, "by": by, "rx": total.rx, "tx": total.tx,
			"rows": list]
	}

	/// The bytes over time, slot by slot (step seconds, at least the
	/// table's), by "app", by "remote" (and place) or as one "total"; app:
	/// only that program.
	/// Slots with nothing are left out.
	public func series(since: Int, until: Int? = nil, step: Int = 0, by: String = "app", app: String? = nil,
		places: Set<String>? = nil, mine: (Int?) -> Bool = { _ in true },
		now: Int = Int(Date().timeIntervalSince1970)) throws -> [String: Any] {
		let (rows, tableStep) = try rows(since: since, until: until, places: places, app: app, mine: mine, now: now)
		let step = max(step, tableStep)
		var lines: [String: (info: [String: Any], points: [Int: (rx: Int, tx: Int)])] = [:]
		for r in rows {
			let key = by == "total" ? "" : by == "remote" ? "\(r.remote)|\(r.place)" : "\(r.app["app"]!)|\(r.uid)"
			var l = lines[key] ?? (by == "total" ? [:] : by == "remote" ? ["remote": r.remote, "where": r.place] : r.app, [:])
			// Days are slots of their own (local days are not all 86400 s long).
			let slot = tableStep == 86400 && step == 86400 ? r.t : r.t - r.t % step
			var p = l.points[slot] ?? (0, 0)
			p.rx += r.rx
			p.tx += r.tx
			l.points[slot] = p
			lines[key] = l
		}
		let series: [[String: Any]] = lines.values.map { l in
			var o = l.info
			o["points"] = l.points.keys.sorted().map { [$0, l.points[$0]!.rx, l.points[$0]!.tx] }
			return o
		}
		return ["since": since, "until": until ?? now, "step": step, "series": series]
	}

	/// The start of the local day t is in.
	public static func dayStart(_ t: Int) -> Int {
		Int(Calendar.current.startOfDay(for: Date(timeIntervalSince1970: TimeInterval(t))).timeIntervalSince1970)
	}
}
