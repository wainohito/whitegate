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
	static let shared = Model()

	/// Whether the main window is open: then everything is fetched every 3
	/// seconds; else only the state, every 9, for the menu bar.
	var windowOpen = false
	/// A program to show (from a notification): its app and kind.
	@Published var focus: (app: String, kind: String)?
	/// Opens the main window (set by the menu bar's label, which is always there).
	var openMain: (() -> Void)?
	private var ticks = 0
	private var ticker: Timer?

	init() {
		ticker = Timer.scheduledTimer(withTimeInterval: 3, repeats: true) { [weak self] _ in
			MainActor.assumeIsolated { self?.tick() }
		}
		refreshStatus()
	}

	func tick() {
		ticks += 1
		pollNews()
		if windowOpen {
			refresh()
		} else if ticks % 3 == 0 {
			refreshStatus()
		}
	}

	/// Programs that connected for the first time, for the notifications.
	func pollNews() {
		guard problem == nil, let since = status["since"] as? Int else { return }
		let path = socketPath
		let after = Notifier.shared.after(since: since)
		DispatchQueue.global(qos: .utility).async {
			guard let r = try? Client(path: path).call("GetNews", [after]) as? [String: Any] else { return }
			DispatchQueue.main.async { Notifier.shared.receive(r) }
		}
	}

	/// The state alone (GetStatus), for the menu bar.
	func refreshStatus() {
		let path = socketPath
		DispatchQueue.global(qos: .utility).async {
			let result = Result { () throws -> ([String: Any], [String: Any]) in
				let c = try Client(path: path)
				return (try c.call("GetStatus") as? [String: Any] ?? [:], (try? c.call("GetInbound") as? [String: Any]) ?? [:])
			}
			DispatchQueue.main.async {
				switch result {
				case .success(let (s, inbound)):
					self.problem = nil
					self.status = s
					self.inbound = inbound
				case .failure(let e):
					self.problem = "\(e)"
				}
				self.checkService()
			}
		}
	}

	@Published var status: [String: Any] = [:]
	@Published var programs: [Program] = []
	@Published var connections: [Row] = []
	@Published var listeners: [Row] = []
	/// Who may connect to the services here (GetInbound): on, working, problem, services.
	@Published var inbound: [String: Any] = [:]
	var inboundOn: Bool { inbound["on"] as? Bool == true }
	var admin: Bool { status["only_yours"] as? Bool != true }
	@Published var problem: String?
	/// whitegated under launchd: "running", "stopped" (turned off, or not
	/// started) or "missing" (not installed).
	@Published var service = "running"
	nonisolated static let label = "org.whitegate.whitegated"
	nonisolated static let plist = "/Library/LaunchDaemons/org.whitegate.whitegated.plist"

	private var icons: [String: NSImage] = [:]
	private var busy = false
	private let socketPath = ProcessInfo.processInfo.environment["WHITEGATE_SOCKET"] ?? API.socketPath

	func refresh() {
		guard !busy else { return }
		busy = true
		let path = socketPath
		DispatchQueue.global(qos: .userInitiated).async {
			let result: Result<([String: Any], [[String: Any]], [[String: Any]], [[String: Any]], [String: Any]), Error> = Result {
				let c = try Client(path: path)
				return (try c.call("GetStatus") as? [String: Any] ?? [:],
					try c.call("GetLog") as? [[String: Any]] ?? [],
					try c.call("GetConnections") as? [[String: Any]] ?? [],
					try c.call("GetListeners") as? [[String: Any]] ?? [],
					(try? c.call("GetInbound") as? [String: Any]) ?? [:])
			}
			DispatchQueue.main.async {
				self.busy = false
				switch result {
				case .success(let (status, log, conns, listeners, inbound)):
					self.problem = nil
					self.status = status
					self.inbound = inbound
					self.programs = Self.programs(from: log)
					self.connections = conns.map { o in
						Row(id: o["id"] as? String ?? "\(o["pid"] ?? 0)|\(o["proto"] ?? "")|\(o["lport"] ?? 0)|\(o["ip"] ?? "")|\(o["port"] ?? 0)", o: o)
					}
					self.listeners = listeners.map { o in
						Row(id: "\(o["pid"] ?? 0)|\(o["proto"] ?? "")|\(o["local"] ?? "")|\(o["lport"] ?? 0)", o: o)
					}
				case .failure(let e):
					self.problem = "\(e)"
				}
				self.checkService()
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

	/// Asks launchd whether whitegated runs (a normal user may ask).
	func checkService() {
		DispatchQueue.global(qos: .utility).async {
			let state: String
			if !FileManager.default.fileExists(atPath: Self.plist) {
				state = "missing"
			} else {
				let out = Self.run("/bin/launchctl", ["print", "system/\(Self.label)"]).out
				state = out.contains("state = running") ? "running" : "stopped"
			}
			DispatchQueue.main.async { self.service = state }
		}
	}

	/// Turns whitegated on or off for good (until turned again, across
	/// restarts): launchctl as root, so macOS asks for an administrator's password.
	func setService(on: Bool, done: @escaping (String?) -> Void) {
		let l = Self.label
		let sh = on
			? "/bin/launchctl enable system/\(l); /bin/launchctl bootstrap system \(Self.plist) 2>/dev/null; true"
			: "/bin/launchctl disable system/\(l); /bin/launchctl bootout system/\(l) 2>/dev/null; true"
		let prompt = on ? T("WhiteGate Lite wants to start its service.", "WhiteGate Lite のサービスを動かします。")
			: T("WhiteGate Lite wants to stop its service.", "WhiteGate Lite のサービスを止めます。")
		let script = "do shell script \"\(sh)\" with administrator privileges with prompt \"\(prompt)\""
		DispatchQueue.global(qos: .userInitiated).async {
			let r = Self.run("/usr/bin/osascript", ["-e", script])
			// -128: the person chose Cancel.
			let failure = r.status == 0 || r.err.contains("-128") ? nil : r.err.trimmingCharacters(in: .whitespacesAndNewlines)
			Thread.sleep(forTimeInterval: 1)
			DispatchQueue.main.async {
				done(failure)
				self.refresh()
				self.checkService()
			}
		}
	}

	nonisolated static let uninstaller = "/usr/local/libexec/whitegate/uninstall"

	/// Takes WhiteGate Lite away (the uninstall script, as root: macOS asks
	/// for an administrator's password); then this app quits, being gone.
	func uninstall(keepLog: Bool, done: @escaping (String?) -> Void) {
		let sh = "\(Self.uninstaller)" + (keepLog ? " --keep-log" : "")
		let prompt = T("WhiteGate Lite wants to remove itself.", "WhiteGate Lite を取り除きます。")
		let script = "do shell script \"\(sh)\" with administrator privileges with prompt \"\(prompt)\""
		DispatchQueue.global(qos: .userInitiated).async {
			let r = Self.run("/usr/bin/osascript", ["-e", script])
			let failure = r.status == 0 || r.err.contains("-128") ? nil : r.err.trimmingCharacters(in: .whitespacesAndNewlines)
			DispatchQueue.main.async {
				if r.status == 0 {
					_ = LoginItem.set(false)
					NSApp.terminate(nil)
				}
				done(failure)
			}
		}
	}

	nonisolated static func run(_ path: String, _ args: [String]) -> (status: Int32, out: String, err: String) {
		let p = Process()
		p.executableURL = URL(fileURLWithPath: path)
		p.arguments = args
		let out = Pipe(), err = Pipe()
		p.standardOutput = out
		p.standardError = err
		guard (try? p.run()) != nil else { return (-1, "", "cannot run \(path)") }
		let o = out.fileHandleForReading.readDataToEndOfFile()
		let e = err.fileHandleForReading.readDataToEndOfFile()
		p.waitUntilExit()
		return (p.terminationStatus, String(decoding: o, as: UTF8.self), String(decoding: e, as: UTF8.self))
	}

	/// The program of a row of Now or Waiting: with all it connected to, if
	/// it is in the log.
	func program(for o: [String: Any]) -> Program {
		let app = o["app"] as? String ?? "?"
		return programs.first { $0.id == app } ?? Program(id: app, info: o, destinations: [])
	}

	/// The app's icon; a program not in an app gets the one for programs
	/// (its own file would show as a blank document).
	func icon(_ path: String?) -> NSImage {
		guard let path, path.hasSuffix(".app") else { return NSWorkspace.shared.icon(for: .unixExecutable) }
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

	/// Manages who may connect, or stops (administrators).
	func setInbound(on: Bool, done: @escaping (String?) -> Void) {
		change("SetInbound", [on], done: done)
	}

	/// accept: "any", "lan" or "none"; minutes: "any" for that long.
	func setAccept(app: String, accept: String, minutes: Int? = nil, done: @escaping (String?) -> Void = { _ in }) {
		change("SetAccept", [app, accept] + (minutes.map { [$0] } ?? []), done: done)
	}

	private func change(_ method: String, _ args: [Any], done: @escaping (String?) -> Void) {
		let path = socketPath
		DispatchQueue.global(qos: .userInitiated).async {
			var failure: String?
			do { _ = try Client(path: path).call(method, args) } catch { failure = "\(error)" }
			DispatchQueue.main.async {
				done(failure)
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
