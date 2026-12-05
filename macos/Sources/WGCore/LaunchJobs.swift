// The launchd jobs that launchd listens for: it opens their sockets itself
// and starts the job when a connection comes (netbiosd's 137 and 138, sshd's
// 22 when Remote Login is on). Until then, the socket is launchd's (pid 1);
// this tells which job it is for, from the jobs' plists.
import Darwin
import Foundation

public struct LaunchJob: Sendable, Equatable {
	public var label: String
	public var program: String? // the job's program, if its plist names one
}

public enum LaunchJobs {
	public static let folders = ["/System/Library/LaunchDaemons", "/Library/LaunchDaemons",
		"/System/Library/LaunchAgents", "/Library/LaunchAgents"]

	nonisolated(unsafe) private static var table: [String: LaunchJob] = [:]
	nonisolated(unsafe) private static var read = Date.distantPast
	private static let lock = NSLock()

	/// The job launchd listens for on port/proto ("tcp" or "udp"); the plists
	/// are read again every 5 minutes.
	public static func job(port: Int, proto: String) -> LaunchJob? {
		lock.lock()
		defer { lock.unlock() }
		if Date().timeIntervalSince(read) > 300 {
			table = scan(folders)
			read = Date()
		}
		return table["\(port)/\(proto)"]
	}

	public static func scan(_ folders: [String]) -> [String: LaunchJob] {
		var t: [String: LaunchJob] = [:]
		for dir in folders {
			let names = (try? FileManager.default.contentsOfDirectory(atPath: dir))?.sorted() ?? []
			for n in names where n.hasSuffix(".plist") {
				guard let d = NSDictionary(contentsOfFile: dir + "/" + n) as? [String: Any] else { continue }
				for (key, job) in entries(d) where t[key] == nil { t[key] = job }
			}
		}
		return t
	}

	/// "port/proto" for each socket a plist asks launchd to listen on.
	public static func entries(_ d: [String: Any]) -> [(String, LaunchJob)] {
		guard let label = d["Label"] as? String, let sockets = d["Sockets"] as? [String: Any] else { return [] }
		let program = d["Program"] as? String ?? (d["ProgramArguments"] as? [String])?.first
		let job = LaunchJob(label: label, program: program)
		var out: [(String, LaunchJob)] = []
		for value in sockets.values {
			let list = value as? [[String: Any]] ?? (value as? [String: Any]).map { [$0] } ?? []
			for s in list {
				guard s["SockPathName"] == nil, s["SockPassive"] as? Bool ?? true else { continue }
				let proto = (s["SockType"] as? String)?.lowercased() == "dgram" ? "udp" : "tcp"
				guard let port = port(s["SockServiceName"], proto: proto) else { continue }
				out.append(("\(port)/\(proto)", job))
			}
		}
		return out
	}

	static func port(_ v: Any?, proto: String) -> Int? {
		if let n = v as? Int { return n }
		guard let s = v as? String else { return nil }
		if let n = Int(s) { return n }
		guard let e = getservbyname(s, proto) else { return nil }
		return Int(UInt16(bigEndian: UInt16(truncatingIfNeeded: e.pointee.s_port)))
	}

	/// A name for the job: its program's file name, else the end of its label
	/// (com.apple.netbiosd: netbiosd).
	public static func name(_ j: LaunchJob) -> String {
		if let p = j.program { return (p as NSString).lastPathComponent }
		return j.label.split(separator: ".").last.map(String.init) ?? j.label
	}
}
