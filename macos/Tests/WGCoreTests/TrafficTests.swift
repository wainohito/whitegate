import XCTest
@testable import WGCore

final class TrafficTests: XCTestCase {
	let safari = ProcInfo(app: "com.apple.Safari", kind: "app", name: "Safari", bundle: "/Applications/Safari.app",
		bundleID: "com.apple.Safari", uid: 501, pid: 10)
	let mail = ProcInfo(app: "com.apple.mail", kind: "app", name: "Mail", uid: 501, pid: 11)
	let other = ProcInfo(app: "com.apple.Safari", kind: "app", name: "Safari", uid: 502, pid: 12)
	let daemon = ProcInfo(app: "/usr/sbin/mDNSResponder", kind: "system", name: "mDNSResponder", uid: 65, pid: 13)

	func target(_ remote: String, port: Int = 443, place: String = "internet") -> Traffic.Target {
		Traffic.Target(proto: "tcp", dir: "out", remote: remote, port: port, ip: "192.0.2.1", host: remote,
			hostFrom: "dns", place: place)
	}

	// 2026-12-08 12:00:00 UTC, on a minute and an hour.
	let t0 = 1_796_731_200

	func testTotalsByApp() throws {
		let tr = try Traffic(path: ":memory:")
		tr.add(at: t0, proc: safari, target: target("video.example"), rx: 800, tx: 40, newFlow: true)
		tr.add(at: t0 + 30, proc: safari, target: target("video.example"), rx: 200, tx: 10)
		tr.add(at: t0 + 70, proc: safari, target: target("cdn.example"), rx: 100, tx: 5, newFlow: true)
		tr.add(at: t0 + 70, proc: mail, target: target("imap.example", port: 993), rx: 50, tx: 50, newFlow: true)
		let o = try tr.totals(since: t0 - 60, now: t0 + 120)
		XCTAssertEqual(o["rx"] as? Int, 1150)
		XCTAssertEqual(o["tx"] as? Int, 105)
		XCTAssertEqual(o["step"] as? Int, 60)
		let rows = o["rows"] as! [[String: Any]]
		XCTAssertEqual(rows.map { $0["name"] as? String }, ["Safari", "Mail"])
		XCTAssertEqual(rows[0]["rx"] as? Int, 1100)
		XCTAssertEqual(rows[0]["flows"] as? Int, 2)
		XCTAssertEqual(rows[0]["bundle"] as? String, "/Applications/Safari.app")
		let remotes = rows[0]["remotes"] as! [[String: Any]]
		XCTAssertEqual(remotes.map { $0["remote"] as? String }, ["video.example", "cdn.example"])
		XCTAssertEqual(remotes[0]["rx"] as? Int, 1000)
		let ports = rows[1]["ports"] as! [[String: Any]]
		XCTAssertEqual(ports.first?["port"] as? Int, 993)
		XCTAssertEqual(ports.first?["proto"] as? String, "tcp")
	}

	func testTotalsByRemote() throws {
		let tr = try Traffic(path: ":memory:")
		tr.add(at: t0, proc: safari, target: target("cdn.example"), rx: 100, tx: 0)
		tr.add(at: t0, proc: mail, target: target("cdn.example"), rx: 300, tx: 0)
		tr.add(at: t0, proc: mail, target: target("imap.example"), rx: 10, tx: 0)
		let rows = try tr.totals(since: t0, by: "remote", now: t0 + 60)["rows"] as! [[String: Any]]
		XCTAssertEqual(rows.map { $0["remote"] as? String }, ["cdn.example", "imap.example"])
		XCTAssertEqual(rows[0]["rx"] as? Int, 400)
		XCTAssertEqual((rows[0]["apps"] as! [[String: Any]]).map { $0["name"] as? String }, ["Mail", "Safari"])
		XCTAssertEqual(rows[0]["app_count"] as? Int, 2)
	}

	func testOnlyMine() throws {
		let tr = try Traffic(path: ":memory:")
		tr.add(at: t0, proc: safari, target: target("a.example"), rx: 1, tx: 0)
		tr.add(at: t0, proc: other, target: target("b.example"), rx: 2, tx: 0)
		tr.add(at: t0, proc: daemon, target: target("c.example"), rx: 4, tx: 0)
		let o = try tr.totals(since: t0, mine: { $0 == 501 }, now: t0 + 60)
		XCTAssertEqual(o["rx"] as? Int, 1)
		// Two users' Safari are two rows for an administrator.
		XCTAssertEqual((try tr.totals(since: t0, now: t0 + 60)["rows"] as! [[String: Any]]).count, 3)
	}

	func testPlaces() throws {
		let tr = try Traffic(path: ":memory:")
		tr.add(at: t0, proc: safari, target: target("a.example"), rx: 1, tx: 0)
		tr.add(at: t0, proc: safari, target: target("127.0.0.1", place: "local"), rx: 1000, tx: 1000)
		XCTAssertEqual(try tr.totals(since: t0, places: ["internet", "lan"], now: t0 + 60)["rx"] as? Int, 1)
	}

	func testWrittenAndAddedUp() throws {
		let path = NSTemporaryDirectory() + "traffic-\(UUID().uuidString).sqlite"
		defer { for s in ["", "-wal", "-shm"] { try? FileManager.default.removeItem(atPath: path + s) } }
		do {
			let tr = try Traffic(path: path)
			tr.add(at: t0, proc: safari, target: target("a.example"), rx: 10, tx: 1)
			try tr.flush(now: t0 + 60)
			tr.add(at: t0 + 10, proc: safari, target: target("a.example"), rx: 5, tx: 1)
			try tr.flush(now: t0 + 60)
		}
		let tr = try Traffic(path: path)
		let rows = try tr.totals(since: t0, now: t0 + 60)["rows"] as! [[String: Any]]
		XCTAssertEqual(rows.count, 1)
		XCTAssertEqual(rows[0]["rx"] as? Int, 15)
		// Older than the minutes keep: read from the hours, then the days.
		let hours = try tr.totals(since: t0 - 3 * 86400, now: t0 + 60)
		XCTAssertEqual(hours["step"] as? Int, 3600)
		XCTAssertEqual(hours["rx"] as? Int, 15)
		let days = try tr.totals(since: t0 - 100 * 86400, now: t0 + 60)
		XCTAssertEqual(days["step"] as? Int, 86400)
		XCTAssertEqual(days["rx"] as? Int, 15)
	}

	func testSeries() throws {
		let tr = try Traffic(path: ":memory:")
		tr.add(at: t0, proc: safari, target: target("a.example"), rx: 10, tx: 1)
		tr.add(at: t0 + 60, proc: safari, target: target("b.example"), rx: 20, tx: 2)
		tr.add(at: t0 + 360, proc: mail, target: target("c.example"), rx: 40, tx: 4)
		let o = try tr.series(since: t0, step: 300, by: "app", now: t0 + 600)
		XCTAssertEqual(o["step"] as? Int, 300)
		let s = (o["series"] as! [[String: Any]]).first { $0["name"] as? String == "Safari" }!
		XCTAssertEqual(s["points"] as? [[Int]], [[t0, 30, 3]])
		let total = try tr.series(since: t0, step: 300, by: "total", now: t0 + 600)["series"] as! [[String: Any]]
		XCTAssertEqual(total[0]["points"] as? [[Int]], [[t0, 30, 3], [t0 + 300, 40, 4]])
		let remotes = try tr.series(since: t0, step: 300, by: "remote", now: t0 + 600)["series"] as! [[String: Any]]
		XCTAssertEqual(Set(remotes.compactMap { $0["remote"] as? String }), ["a.example", "b.example", "c.example"])
	}

	func testPruneAndClear() throws {
		let tr = try Traffic(path: ":memory:")
		tr.add(at: t0, proc: safari, target: target("a.example"), rx: 10, tx: 1)
		try tr.flush(now: t0)
		try tr.prune(now: t0 + 3 * 86400)
		XCTAssertEqual(try tr.totals(since: t0, now: t0 + 3 * 86400)["rx"] as? Int, 10) // the hours still have it
		try tr.clear()
		XCTAssertEqual(try tr.totals(since: t0, now: t0 + 3 * 86400)["rx"] as? Int, 0)
	}
}
