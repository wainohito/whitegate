// The daemon's API: one JSON object per line over a Unix socket, with the
// method names of the Linux version's D-Bus API (org.whitegate.Daemon1).
//
//   → {"method": "GetLog", "args": []}
//   ← {"ok": true, "result": …}  or  {"ok": false, "error": "…"}
import Darwin
import Foundation

public enum API {
	public static let socketPath = "/var/run/whitegate.sock"
	/// Methods that change something: only root and administrators.
	public static let changes: Set<String> = ["ClearLog", "SetNote", "ForgetNote", "SetInbound", "SetAccept"]
}

public struct APIError: Error, CustomStringConvertible {
	public var description: String
	public init(_ d: String) { description = d }
}

/// Who is on the other end of a connection.
public struct Peer {
	public var uid: uid_t
	public var gid: gid_t

	/// root, or a member of the admin group.
	public var isAdmin: Bool {
		if uid == 0 { return true }
		guard let pw = getpwuid(uid) else { return false }
		var groups = [Int32](repeating: 0, count: 64)
		var n = Int32(groups.count)
		if getgrouplist(pw.pointee.pw_name, Int32(bitPattern: gid), &groups, &n) < 0 { return false }
		let admin = getgrnam("admin").map { Int32(bitPattern: $0.pointee.gr_gid) } ?? 80
		return groups.prefix(Int(n)).contains(admin)
	}

	/// What of whose traffic someone may read: an administrator, everyone's;
	/// anyone else, only that of the programs they run themselves (not the
	/// system's, which may work for others, nor other people's).
	public static func mayRead(uid: Int?, peer: uid_t, admin: Bool) -> Bool {
		admin || uid == Int(peer)
	}
}

/// Serves the API: a thread per connection, the handler called for each request.
public final class Server {
	public typealias Handler = (_ method: String, _ args: [Any], _ peer: Peer) throws -> Any

	private let fd: Int32
	private let handler: Handler

	public init(path: String = API.socketPath, handler: @escaping Handler) throws {
		self.handler = handler
		unlink(path)
		fd = socket(AF_UNIX, SOCK_STREAM, 0)
		guard fd >= 0 else { throw APIError("socket: \(String(cString: strerror(errno)))") }
		var addr = sockaddr_un()
		addr.sun_family = sa_family_t(AF_UNIX)
		guard path.utf8.count < MemoryLayout.size(ofValue: addr.sun_path) else { throw APIError("socket path too long") }
		withUnsafeMutableBytes(of: &addr.sun_path) { p in
			path.utf8CString.withUnsafeBytes { p.copyMemory(from: $0) }
		}
		let ok = withUnsafePointer(to: &addr) {
			$0.withMemoryRebound(to: sockaddr.self, capacity: 1) { bind(fd, $0, socklen_t(MemoryLayout<sockaddr_un>.size)) }
		}
		guard ok == 0 else { throw APIError("bind \(path): \(String(cString: strerror(errno)))") }
		// Everyone may look; what changes things checks who asks.
		chmod(path, 0o666)
		guard listen(fd, 16) == 0 else { throw APIError("listen: \(String(cString: strerror(errno)))") }
	}

	public func run() {
		Thread.detachNewThread { [self] in
			while true {
				let c = accept(fd, nil, nil)
				if c < 0 { continue }
				Thread.detachNewThread { [self] in serve(c) }
			}
		}
	}

	private func serve(_ c: Int32) {
		defer { close(c) }
		var uid: uid_t = 0, gid: gid_t = 0
		guard getpeereid(c, &uid, &gid) == 0 else { return }
		let peer = Peer(uid: uid, gid: gid)
		let input = FileHandle(fileDescriptor: c, closeOnDealloc: false)
		var pending = Data()
		while true {
			let chunk = input.availableData
			if chunk.isEmpty { return }
			pending.append(chunk)
			while let nl = pending.firstIndex(of: 0x0a) {
				let line = pending[pending.startIndex..<nl]
				pending = Data(pending[(nl + 1)...])
				var reply = respond(to: Data(line), peer: peer)
				reply.append(0x0a)
				if !writeAll(c, reply) { return }
			}
		}
	}

	private func respond(to line: Data, peer: Peer) -> Data {
		var out: [String: Any]
		do {
			guard let req = try JSONSerialization.jsonObject(with: line) as? [String: Any],
				let method = req["method"] as? String else { throw APIError("Not a request.") }
			if API.changes.contains(method), !peer.isAdmin {
				throw APIError("Only an administrator may do that.")
			}
			out = ["ok": true, "result": try handler(method, req["args"] as? [Any] ?? [], peer)]
		} catch {
			out = ["ok": false, "error": "\(error)"]
		}
		return (try? JSONSerialization.data(withJSONObject: out, options: [.fragmentsAllowed]))
			?? Data(#"{"ok":false,"error":"The answer isn't JSON."}"#.utf8)
	}
}

func writeAll(_ fd: Int32, _ data: Data) -> Bool {
	data.withUnsafeBytes { b in
		var off = 0
		while off < b.count {
			let n = write(fd, b.baseAddress! + off, b.count - off)
			if n <= 0 { return false }
			off += n
		}
		return true
	}
}

/// Calls the daemon.
public final class Client {
	private let fd: Int32
	private let input: FileHandle
	private var pending = Data()

	public init(path: String = API.socketPath) throws {
		let s = socket(AF_UNIX, SOCK_STREAM, 0)
		var addr = sockaddr_un()
		addr.sun_family = sa_family_t(AF_UNIX)
		withUnsafeMutableBytes(of: &addr.sun_path) { p in
			path.utf8CString.withUnsafeBytes { p.copyMemory(from: UnsafeRawBufferPointer(rebasing: $0.prefix(p.count - 1))) }
		}
		let ok = withUnsafePointer(to: &addr) {
			$0.withMemoryRebound(to: sockaddr.self, capacity: 1) { connect(s, $0, socklen_t(MemoryLayout<sockaddr_un>.size)) }
		}
		guard s >= 0, ok == 0 else {
			let e = String(cString: strerror(errno))
			if s >= 0 { close(s) }
			throw APIError("WhiteGate isn't running (\(path): \(e)).")
		}
		fd = s
		input = FileHandle(fileDescriptor: s, closeOnDealloc: true)
	}

	public func call(_ method: String, _ args: [Any] = []) throws -> Any {
		var req = try JSONSerialization.data(withJSONObject: ["method": method, "args": args])
		req.append(0x0a)
		guard writeAll(fd, req) else { throw APIError("WhiteGate closed the connection.") }
		while pending.firstIndex(of: 0x0a) == nil {
			let chunk = input.availableData
			if chunk.isEmpty { throw APIError("WhiteGate closed the connection.") }
			pending.append(chunk)
		}
		let nl = pending.firstIndex(of: 0x0a)!
		let line = pending[pending.startIndex..<nl]
		pending = Data(pending[(nl + 1)...])
		guard let reply = try JSONSerialization.jsonObject(with: Data(line)) as? [String: Any] else {
			throw APIError("WhiteGate's answer isn't JSON.")
		}
		if reply["ok"] as? Bool == true { return reply["result"] ?? NSNull() }
		throw APIError(reply["error"] as? String ?? "WhiteGate refused.")
	}
}
