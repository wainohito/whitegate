// What the window shows, fetched from whitegated every few seconds.
import AppKit
import Foundation
import WGCore

/// One place a program connected to (a record of the log).
struct Destination: Identifiable {
	let id: String
	let o: [String: Any]
	var place: String { o["where"] as? String ?? "internet" }
	var count: Int { o["count"] as? Int ?? 0 }
	var last: Int { o["last"] as? Int ?? 0 }
	var port: Int { o["port"] as? Int ?? 0 }
	var proto: String { o["proto"] as? String ?? "?" }
	var incoming: Bool { o["dir"] as? String == "in" }
}

/// A program and everywhere it connected.
struct Program: Identifiable {
	let id: String // the record key ("app")
	let info: [String: Any]
	let destinations: [Destination]
	var kind: String { info["kind"] as? String ?? "unknown" }
	var last: Int { destinations.map(\.last).max() ?? 0 }
	var places: [String: Int] { Dictionary(grouping: destinations, by: \.place).mapValues(\.count) }
	/// Where its icon comes from: its app, else its program file.
	var iconPath: String? { info["bundle"] as? String ?? info["exe"] as? String }
}

/// A connection open now, or a socket.
struct Row: Identifiable {
	let id: String
	let o: [String: Any]
}

@MainActor
final class Model: ObservableObject {
	@Published var status: [String: Any] = [:]
	@Published var programs: [Program] = []
	@Published var connections: [Row] = []
	@Published var listeners: [Row] = []
	@Published var problem: String?

	private var icons: [String: NSImage] = [:]
	private var busy = false
	private let socketPath = ProcessInfo.processInfo.environment["WHITEGATE_SOCKET"] ?? API.socketPath

	func refresh() {
		guard !busy else { return }
		busy = true
		let path = socketPath
		DispatchQueue.global(qos: .userInitiated).async {
			let result: Result<([String: Any], [[String: Any]], [[String: Any]], [[String: Any]]), Error> = Result {
				let c = try Client(path: path)
				return (try c.call("GetStatus") as? [String: Any] ?? [:],
					try c.call("GetLog") as? [[String: Any]] ?? [],
					try c.call("GetConnections") as? [[String: Any]] ?? [],
					try c.call("GetListeners") as? [[String: Any]] ?? [])
			}
			DispatchQueue.main.async {
				self.busy = false
				switch result {
				case .success(let (status, log, conns, listeners)):
					self.problem = nil
					self.status = status
					self.programs = Self.programs(from: log)
					self.connections = conns.enumerated().map { i, o in
						Row(id: "\(o["pid"] ?? 0)|\(o["lport"] ?? 0)|\(o["ip"] ?? "")|\(o["port"] ?? 0)|\(i)", o: o)
					}
					self.listeners = listeners.map { o in
						Row(id: "\(o["pid"] ?? 0)|\(o["proto"] ?? "")|\(o["local"] ?? "")|\(o["lport"] ?? 0)", o: o)
					}
				case .failure(let e):
					self.problem = "\(e)"
				}
			}
		}
	}

	static func programs(from log: [[String: Any]]) -> [Program] {
		Dictionary(grouping: log) { $0["app"] as? String ?? "?" }.map { app, rs in
			let dests = rs.enumerated().map { i, r in
				Destination(id: "\(r["dir"] ?? "")|\(r["proto"] ?? "")|\(Words.peer(r))|\(r["port"] ?? 0)|\(i)", o: r)
			}.sorted { $0.last > $1.last }
			return Program(id: app, info: rs.max { ($0["last"] as? Int ?? 0) < ($1["last"] as? Int ?? 0) } ?? [:],
				destinations: dests)
		}.sorted { Words.shown($0.info).localizedStandardCompare(Words.shown($1.info)) == .orderedAscending }
	}

	func icon(_ path: String?) -> NSImage {
		guard let path else { return NSWorkspace.shared.icon(for: .unixExecutable) }
		if let i = icons[path] { return i }
		let i = NSWorkspace.shared.icon(forFile: path)
		icons[path] = i
		return i
	}

	/// Remembers an AI's answer about a program. Administrators only, as on the command line.
	func saveNote(app: String, answer: String, source: String, done: @escaping (String?) -> Void) {
		let path = socketPath
		DispatchQueue.global(qos: .userInitiated).async {
			let failure: String?
			do {
				_ = try Client(path: path).call("SetNote", [app, ["answer": answer, "source": source]])
				failure = nil
			} catch {
				failure = "\(error)"
			}
			DispatchQueue.main.async {
				done(failure)
				self.refresh()
			}
		}
	}

	/// Forgets the log, or what was last seen more than days ago. Administrators only.
	func clearLog(days: Int?, done: @escaping (String) -> Void) {
		let path = socketPath
		let args: [Any] = days.map { [Int(Date().timeIntervalSince1970) - $0 * 86400] } ?? []
		DispatchQueue.global(qos: .userInitiated).async {
			let said: String
			do {
				let n = try Client(path: path).call("ClearLog", args) as? Int ?? 0
				said = T("Forgot \(n) records.", "記録を \(n) 件消しました。")
			} catch {
				said = "\(error)"
			}
			DispatchQueue.main.async {
				done(said)
				self.refresh()
			}
		}
	}

	func forgetNote(app: String) {
		let path = socketPath
		DispatchQueue.global(qos: .userInitiated).async {
			_ = try? Client(path: path).call("ForgetNote", [app])
			DispatchQueue.main.async { self.refresh() }
		}
	}

	/// The program's listening sockets, for "Ask an AI".
	func listening(of app: String) -> [[String: Any]] {
		listeners.map(\.o).filter { $0["app"] as? String == app }
	}
}
