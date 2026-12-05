// whitegated for WhiteGate Lite, the light version for macOS (docs/macos-lite.md): watches
// every flow through NetworkStatistics, notes which program talks to where
// (by name: DNS answers and TLS server names read with libpcap, L2), and
// answers on a Unix socket. It stops nothing.
import CNames
import CNStat
import Darwin
import Foundation
import WGCore

let version = "0.1.8-macos"
// Options, for trying it out without root (it then sees only your own flows):
//   whitegated --user --state /tmp/wg --socket /tmp/wg/whitegate.sock
var stateDir = "/Library/Application Support/WhiteGate"
var socketPath = API.socketPath
var asUser = false
var argv = CommandLine.arguments.dropFirst().makeIterator()
while let a = argv.next() {
	switch a {
	case "--state": stateDir = argv.next() ?? stateDir
	case "--socket": socketPath = argv.next() ?? socketPath
	case "--user": asUser = true
	default:
		FileHandle.standardError.write("usage: whitegated [--user] [--state DIR] [--socket PATH]\n".data(using: .utf8)!)
		exit(2)
	}
}

func log(_ s: String) {
	FileHandle.standardError.write("whitegated: \(s)\n".data(using: .utf8)!)
}

/// A flow while it lives.
struct Flow {
	var proc: ProcInfo
	var proto: String
	var local: Endpoint?
	var remote: Endpoint?
	var state: String
	var dir: String
	var noted = false
	var key: String?   // its record
	var named = false  // its record has a name, or is a known other end
	var rx: UInt64 = 0
	var tx: UInt64 = 0
}

/// What NetworkStatistics told, copied out of the C struct.
struct FlowEvent {
	var source: UInt64
	var removed: Bool
	var pid: Int
	var epid: Int
	var name: String
	var proto: String
	var state: String
	var local: Endpoint?
	var remote: Endpoint?
	var rx: UInt64
	var tx: UInt64
}

func cString<T>(_ tuple: T) -> String {
	withUnsafeBytes(of: tuple) { String(cString: $0.bindMemory(to: CChar.self).baseAddress!) }
}

final class Daemon {
	/// Everything below is touched on this queue only.
	let queue = DispatchQueue(label: "org.whitegate.daemon")
	let started = Int(Date().timeIntervalSince1970)
	let store: Store
	let apps = AppInfoResolver()
	var flows: [UInt64: Flow] = [:]
	var listeners: [Listener] = []
	var listening: Set<String> = [] // "pid|proto|port"
	var vmNets: [Subnet] = []       // the virtual machines' networks, while they are up
	var dnsServers: Set<String> = [] // the DNS servers macOS asks now
	let names = Names()
	var readers: [String: OpaquePointer] = [:] // interface: what reads names on it (CNames)
	var readerErrors: [String: String] = [:]
	let ptrQueue = DispatchQueue(label: "org.whitegate.ptr", qos: .utility)
	/// Programs seen for the first time (no records before), newest last,
	/// numbered: the app asks for those after the last it has (GetNews).
	var news: [[String: Any]] = []
	var newsSeq = 0
	var ptrAsked: Set<String> = []
	var collecting = "NetworkStatistics"
	var timers: [DispatchSourceTimer] = []

	let notes: Notes
	/// Who may connect to the services waiting here (rules.json), and pf.
	let inbound: Inbound
	var pfToken: String?      // our reference to pf being on
	var pfRules: String?      // the anchor's rules as last loaded
	var pfProblem: String?
	var tokenFile: String { (stateDir as NSString).appendingPathComponent("pf-token") }

	init() {
		store = Store(path: (stateDir as NSString).appendingPathComponent("log.json"))
		notes = Notes(path: (stateDir as NSString).appendingPathComponent("notes.json"))
		inbound = Inbound(path: (stateDir as NSString).appendingPathComponent("rules.json"))
	}

	func start() throws {
		scanListeners()
		var err = [CChar](repeating: 0, count: 256)
		let ctx = Unmanaged.passUnretained(self).toOpaque()
		if wg_nstat_start({ f, ctx in
			guard let f, let ctx else { return }
			let d = Unmanaged<Daemon>.fromOpaque(ctx).takeUnretainedValue()
			let e = f.pointee
			let ev = FlowEvent(source: e.source, removed: e.event == Int32(WG_NSTAT_REMOVED), pid: Int(e.pid),
				epid: Int(e.epid), name: cString(e.name), proto: cString(e.proto), state: cString(e.state),
				local: e.has_local != 0 ? Endpoint(e.local) : nil, remote: e.has_remote != 0 ? Endpoint(e.remote) : nil,
				rx: e.rx, tx: e.tx)
			d.queue.async { d.handle(ev) }
		}, ctx, &err, Int32(err.count)) != 0 {
			// TODO(L1): fall back to reading sockets with libproc every few seconds.
			collecting = "none"
			log("cannot watch flows: \(String(cString: err))")
		}
		scanInterfaces()
		// A reference a run before this one took, not given back (it crashed).
		if !asUser, let old = try? String(contentsOfFile: tokenFile, encoding: .utf8) {
			PF.release(old.trimmingCharacters(in: .whitespacesAndNewlines))
			unlink(tokenFile)
		}
		applyInbound()
		every(5) {
			self.scanListeners()
			self.applyInbound()
		}
		every(60) { self.applyInbound(verify: true) }
		every(10) { self.scanInterfaces() }
		every(10) { wg_nstat_refresh() }
		every(60) { self.save() }

		let server = try Server(path: socketPath) { method, args, peer in
			let admin = peer.isAdmin
			return try self.queue.sync { try self.call(method, args, mine: { Peer.mayRead(uid: $0, peer: peer.uid, admin: admin) }, admin: admin) }
		}
		server.run()
		log("started \(version), state in \(stateDir), API on \(socketPath)")
	}

	func every(_ seconds: Int, _ f: @escaping () -> Void) {
		let t = DispatchSource.makeTimerSource(queue: queue)
		t.schedule(deadline: .now() + .seconds(seconds), repeating: .seconds(seconds))
		t.setEventHandler(handler: f)
		t.resume()
		timers.append(t)
	}

	func save() {
		do { try store.save() } catch { log("cannot save the log: \(error)") }
	}

	/// Reads names on the interfaces that are up; stops on those gone.
	func scanInterfaces() {
		dnsServers = Known.dnsServers()
		let want = Interfaces.watched()
		for (ifname, r) in readers where !want.contains(ifname) || wg_names_alive(r) == 0 {
			wg_names_stop(r)
			readers[ifname] = nil
		}
		let ctx = Unmanaged.passUnretained(self).toOpaque()
		for ifname in want where readers[ifname] == nil {
			var err = [CChar](repeating: 0, count: 256)
			if let r = wg_names_start(ifname, { n, ctx in
				guard let n, let ctx else { return }
				let d = Unmanaged<Daemon>.fromOpaque(ctx).takeUnretainedValue()
				let e = n.pointee
				let bytes = withUnsafeBytes(of: e.addr) { Array($0.prefix(e.family == AF_INET ? 4 : 16)) }
				let ip = Endpoint(family: e.family, bytes: bytes, port: 0).ip
				let from = e.kind == Int32(WG_NAME_QUIC) ? "quic" : e.kind == Int32(WG_NAME_SNI) ? "sni" : "dns"
				d.names.note(ip: ip, name: cString(e.name), from: from, lport: from == "dns" ? nil : Int(e.lport))
			}, ctx, &err, Int32(err.count)) {
				readers[ifname] = r
				readerErrors[ifname] = nil
			} else {
				let why = String(cString: err)
				if readerErrors[ifname] != why { log("cannot read names on \(ifname): \(why)") }
				readerErrors[ifname] = why
			}
		}
	}

	func scanListeners() {
		vmNets = Interfaces.virtualMachineSubnets()
		listeners = Sockets.listeners()
		listening = Set(listeners.map { "\($0.pid)|\($0.proto)|\($0.local.port)" })
	}

	// MARK: - Inbound

	/// A listener as the API shows it: its program (launchd's waiting jobs
	/// as themselves), where it waits, and who may reach it.
	func listenerInfo(_ l: Listener) -> [String: Any] {
		var o: [String: Any]
		// launchd holding the socket of a job not started yet: that job.
		if l.pid == 1, let job = LaunchJobs.job(port: l.local.port, proto: l.proto) {
			if let exe = job.program, FileManager.default.fileExists(atPath: exe) {
				o = apps.program(exe: exe, uid: 0).json()
			} else {
				o = ["app": job.label, "kind": "system", "name": LaunchJobs.name(job), "uid": 0, "pid": 0]
			}
			o["job"] = job.label
			o["via"] = "launchd"
			o["waiting"] = true // started when a connection comes
		} else {
			o = apps.resolve(pid: l.pid, name: "").json()
		}
		o["proto"] = l.proto
		o["local"] = l.local.ip
		o["lport"] = l.local.port
		o["reach"] = l.reach(vm: vmNets)
		o["role"] = l.role
		if ruled(o) {
			let app = o["app"] as? String ?? "?"
			if Inbound.alwaysOpen.contains("\(l.local.port)/\(l.proto)") {
				o["accept"] = "always"
			} else if inbound.on {
				o["accept"] = inbound.accept(app)
				o["until"] = inbound.services[app]?.until
			}
		}
		return o
	}

	/// Whether the rules are about it: a service others could reach.
	func ruled(_ o: [String: Any]) -> Bool {
		o["role"] as? String == "service" && ["any", "network", "vm"].contains(o["reach"] as? String ?? "")
	}

	func waitingServices() -> [Waiting] {
		listeners.map(listenerInfo).filter(ruled).map {
			Waiting(app: $0["app"] as? String ?? "?", proto: $0["proto"] as? String ?? "tcp", port: $0["lport"] as? Int ?? 0)
		}
	}

	func saveInbound() {
		do { try inbound.save() } catch { log("cannot save the rules: \(error)") }
	}

	/// Keeps pf's anchor as the rules and the services waiting now want it;
	/// verify: also when nothing changed, whether pf still has it (pf goes
	/// off when the Mac starts, and someone may have turned it off).
	func applyInbound(verify: Bool = false) {
		guard !asUser else { return }
		let now = Int(Date().timeIntervalSince1970)
		if inbound.expire(now: now) { saveInbound() }
		guard inbound.on else {
			stopPF()
			return
		}
		let infos = listeners.map(listenerInfo).filter(ruled)
		let ws = infos.map {
			Waiting(app: $0["app"] as? String ?? "?", proto: $0["proto"] as? String ?? "tcp", port: $0["lport"] as? Int ?? 0)
		}
		let added = inbound.adopt(ws)
		if !added.isEmpty {
			saveInbound()
			// Told as news: a service started waiting, and is refused.
			for app in added {
				guard var o = infos.first(where: { $0["app"] as? String == app }) else { continue }
				newsSeq += 1
				o["seq"] = newsSeq
				o["time"] = now
				o["refused"] = true
				news.append(o)
			}
			if news.count > 100 { news.removeFirst(news.count - 100) }
		}
		let (ifs, lan) = Interfaces.forRules()
		let text = Inbound.ruleset(ports: inbound.ports(ws), interfaces: ifs, lan: lan)
		var load = text != pfRules
		if !load, verify, !PF.enabled || (text.contains("block") && PF.loadedRules.isEmpty) {
			log("pf lost the rules: loading them again")
			load = true
		}
		guard load else { return }
		if pfToken == nil || !PF.enabled {
			if let t = pfToken { PF.release(t) }
			pfToken = PF.enable()
			if let t = pfToken { try? t.write(toFile: tokenFile, atomically: true, encoding: .utf8) }
		}
		PF.ensureAnchorPoint()
		if let e = PF.load(text) {
			if pfProblem != e { log("cannot load the pf rules: \(e)") }
			pfProblem = e
			pfRules = nil
		} else {
			pfProblem = nil
			pfRules = text
		}
	}

	/// The rules taken away and pf given back.
	func stopPF() {
		guard pfRules != nil || pfToken != nil else { return }
		PF.flush()
		if let t = pfToken { PF.release(t) }
		unlink(tokenFile)
		pfToken = nil
		pfRules = nil
		pfProblem = nil
	}

	// MARK: - Flows

	func handle(_ e: FlowEvent) {
		if e.removed {
			// A short flow: its TLS server name may have come since.
			if var f = flows[e.source] { nameRecord(&f) }
			flows[e.source] = nil
			return
		}
		var f = flows[e.source] ?? {
			// The program is looked up once, at once: it may be gone soon.
			let p = apps.resolve(pid: e.pid, epid: e.epid, name: e.name)
			return Flow(proc: p, proto: e.proto, local: nil, remote: nil, state: "", dir: "out")
		}()
		f.state = e.state
		f.rx = e.rx
		f.tx = e.tx
		if let l = e.local { f.local = l }
		if let r = e.remote, !r.isUnset { f.remote = r }
		if let l = f.local, f.proto == "tcp", listening.contains("\(e.pid)|tcp|\(l.port)") {
			f.dir = "in"
		}
		// Everything is noted, inside this Mac too; the screens tell apart
		// where the other end is (Addr.place).
		if !f.noted, let r = f.remote {
			f.noted = true
			let port = f.dir == "in" ? (f.local?.port ?? 0) : r.port
			let place = Addr.place(local: f.local, remote: r, vm: vmNets)
			let h = f.dir == "out" ? names.lookup(ip: r.ip, lport: f.local?.port) : nil
			var rec = Record(proc: f.proc, dir: f.dir, proto: f.proto, host: h?.name, ip: r.ip, port: port, lan: r.isLAN,
				place: place)
			rec.hostFrom = h?.from
			rec.known = Known.of(ip: r.ip, host: h?.name, port: port, dnsServers: dnsServers)
			let first = !store.apps.contains(rec.app)
			store.add(rec)
			if first {
				newsSeq += 1
				var o = rec.json()
				o["seq"] = newsSeq
				o["time"] = Int(Date().timeIntervalSince1970)
				news.append(o)
				if news.count > 100 { news.removeFirst(news.count - 100) }
			}
			f.key = rec.key
			f.named = rec.host != nil || rec.known != nil
			if !f.named, f.dir == "out", place == "internet" || place == "lan" { askReverse(r.ip) }
		} else {
			nameRecord(&f)
		}
		flows[e.source] = f
	}

	/// Names the flow's record if its name has come since it was made (the
	/// TLS server name comes after the connection is made).
	func nameRecord(_ f: inout Flow) {
		guard f.noted, !f.named, f.dir == "out", let key = f.key, let r = f.remote,
			let h = names.lookup(ip: r.ip, lport: f.local?.port), h.from != "ptr" else { return }
		f.key = store.name(key, host: h.name, from: h.from,
			known: Known.of(ip: r.ip, host: h.name, port: r.port, dnsServers: dnsServers))
		f.named = true
	}

	/// Asks a reverse lookup for an address with no name, a little later (its
	/// TLS server name may come first), once.
	func askReverse(_ ip: String) {
		guard !ptrAsked.contains(ip) else { return }
		if ptrAsked.count > 20_000 { ptrAsked.removeAll() }
		ptrAsked.insert(ip)
		queue.asyncAfter(deadline: .now() + 3) {
			guard self.names.lookup(ip: ip) == nil else { return self.nameAll(ip) }
			self.ptrQueue.async {
				guard let host = Names.reverse(ip) else { return }
				self.names.note(ip: ip, name: host, from: "ptr")
				self.queue.async { self.nameAll(ip) }
			}
		}
	}

	/// Names the records of the address that have no name yet.
	func nameAll(_ ip: String) {
		guard let h = names.lookup(ip: ip) else { return }
		for key in store.unnamed(ip: ip) {
			let port = store.records[key]?.port ?? 0
			let new = store.name(key, host: h.name, from: h.from,
				known: Known.of(ip: ip, host: h.name, port: port, dnsServers: dnsServers))
			for (s, f) in flows where f.key == key {
				flows[s]?.key = new
				flows[s]?.named = true
			}
		}
	}

	/// Adds what the program is: the built-in explanation, else what the
	/// person saved from an AI's answer, else that it is part of macOS.
	func describe(_ o: [String: Any]) -> [String: Any] {
		var o = o
		let app = o["app"] as? String ?? ""
		if let a = Programs.about(exe: o["exe"] as? String, name: o["name"] as? String ?? "") {
			o.merge(a.json()) { $1 }
			o["about_from"] = "whitegate"
		} else if let n = notes.notes[app] {
			o["plain"] = n.plain
			o["plain_ja"] = n.plain
			o["about"] = n.about
			o["about_ja"] = n.about
			o["about_from"] = "note"
			o["note"] = n.json()
		} else if o["apple"] as? Bool == true, o["bundle"] == nil {
			o.merge(Programs.unknownSystem.json().filter { !($0.value as? String ?? "").isEmpty }) { $1 }
			o["about_from"] = "none"
		}
		return o
	}

	// MARK: - The API

	/// mine: whether the one who asks may read the traffic of a program run
	/// by that user (Peer.mayRead): the log, the connections, the sockets.
	func call(_ method: String, _ args: [Any], mine: (Int?) -> Bool = { _ in true }, admin: Bool = true) throws -> Any {
		switch method {
		case "GetStatus":
			return ["mode": "log", "since": started, "version": version, "names": names.count,
				"reading_names_on": readers.keys.sorted(), "desktops": 0,
				"resting": false, "paused_until": 0, "collecting": collecting,
				"flows": flows.values.filter { mine($0.proc.uid) }.count,
				"records": store.records.values.filter { mine($0.uid) }.count,
				"only_yours": !admin] as [String: Any]
		case "GetLog":
			return store.json().filter { mine($0["uid"] as? Int) }.map(describe)
		case "ClearLog":
			// ClearLog(), or ClearLog(before): only what was last seen before
			// that time (seconds since 1970). Returns how many were forgotten.
			let n = store.clear(before: args.first as? Int)
			save()
			return n
		case "GetConnections":
			return flows.compactMap { source, f -> [String: Any]? in
				guard let r = f.remote, f.state != "Closed", f.state != "TimeWait", mine(f.proc.uid) else { return nil }
				var o = describe(f.proc.json())
				o["proto"] = f.proto
				o["local"] = f.local?.ip
				o["lport"] = f.local?.port
				o["ip"] = r.ip
				o["port"] = r.port
				o["lan"] = r.isLAN
				o["where"] = Addr.place(local: f.local, remote: r, vm: vmNets)
				let h = f.dir == "out" ? names.lookup(ip: r.ip, lport: f.local?.port) : nil
				o["host"] = h?.name
				o["host_from"] = h?.from
				o["known"] = Known.of(ip: r.ip, host: h?.name, port: r.port, dnsServers: dnsServers)
				o["dir"] = f.dir
				o["state"] = f.state == "SynSent" ? "connecting" : "open"
				o["id"] = String(source) // the same while the flow lives
				o["rx"] = f.rx
				o["tx"] = f.tx
				return o
			}
		case "GetListeners":
			return listeners.map { describe(listenerInfo($0)) }
		case "GetInbound":
			// pf: what pf holds in the anchor now (administrators: it names the LAN's networks).
			return ["on": inbound.on, "working": pfRules != nil && pfProblem == nil, "problem": pfProblem as Any,
				"pf": admin && !asUser ? PF.run(["-a", PF.anchor, "-v", "-s", "rules"]).out : "",
				"states": admin && !asUser ? PF.run(["-s", "states"]).out.split(separator: "\n").filter { l in
					inbound.services.isEmpty ? false : listeners.contains { l.contains(":\($0.local.port) ") || l.contains("[\($0.local.port)]") } && !l.contains("udp")
				}.joined(separator: "\n") : "",
				"services": inbound.services.mapValues { $0.json() },
				"always_open": Inbound.alwaysOpen.sorted()] as [String: Any]
		case "SetInbound":
			// SetInbound(on): on, the services waiting now are open to the LAN
			// and those that come later refused; off, nothing is refused.
			guard let on = args.first as? Bool else { throw APIError("SetInbound(on)") }
			inbound.turn(on: on, waiting: waitingServices())
			saveInbound()
			applyInbound()
			return NSNull()
		case "SetAccept":
			// SetAccept(app, accept[, minutes]): "any", "lan" or "none"; with
			// minutes, "any" for that long and then back to what it was.
			guard args.count >= 2, let app = args[0] as? String, let accept = args[1] as? String,
				Inbound.choices.contains(accept) else { throw APIError("SetAccept(app, any|lan|none[, minutes])") }
			let minutes = args.count > 2 ? args[2] as? Int : nil
			inbound.set(app, accept: accept, minutes: minutes, now: Int(Date().timeIntervalSince1970))
			saveInbound()
			applyInbound()
			return inbound.services[app]?.json() ?? [:]
		case "GetSockets":
			// Everything, as lsof -i: what each is, rather than leaving any out.
			return Sockets.all().compactMap { s -> [String: Any]? in
				let p = apps.resolve(pid: s.pid, name: "")
				guard mine(p.uid) else { return nil }
				var o = describe(p.json())
				o["proto"] = s.proto
				o["local"] = s.local?.ip
				o["lport"] = s.local?.port
				if let r = s.remote, !r.isUnset {
					o["ip"] = r.ip
					o["port"] = r.port
					o["where"] = Addr.place(local: s.local, remote: r, vm: vmNets)
				} else if let l = s.local, Addr.isInternal(l) {
					o["where"] = "internal"
				}
				o["state"] = s.state
				o["status"] = s.status
				return o
			}
		case "GetNews":
			// GetNews(after): the programs seen for the first time since
			// number after, and the newest number; "since": when this
			// whitegated started (the numbers start again with it).
			let after = args.first as? Int ?? 0
			return ["seq": newsSeq, "since": started,
				"news": news.filter { ($0["seq"] as? Int ?? 0) > after && mine($0["uid"] as? Int) }.map(describe)] as [String: Any]
		case "GetNotes":
			return notes.notes.mapValues { $0.json() }
		case "SetNote":
			// SetNote(app, note): note as {"plain", "about", "source"}, or the
			// AI's answer as text ({"answer": "名前：…\n説明：…", "source"}).
			guard args.count == 2, let app = args[0] as? String, let o = args[1] as? [String: Any] else {
				throw APIError("SetNote(app, note)")
			}
			let source = o["source"] as? String ?? "?"
			let note: Note?
			if let answer = o["answer"] as? String {
				note = Note.parse(answer, source: source)
			} else if let about = o["about"] as? String, !about.isEmpty {
				note = Note(plain: o["plain"] as? String, about: about, source: source)
			} else {
				note = nil
			}
			guard let note else { throw APIError("The note is empty.") }
			try notes.set(app, note)
			return note.json()
		case "ForgetNote":
			guard let app = args.first as? String else { throw APIError("ForgetNote(app)") }
			try notes.set(app, nil)
			return NSNull()
		default:
			throw APIError("No such method: \(method).")
		}
	}
}

// MARK: - Start

guard getuid() == 0 || asUser else {
	log("run as root (it is started by launchd: /Library/LaunchDaemons/org.whitegate.whitegated.plist)")
	exit(1)
}
signal(SIGPIPE, SIG_IGN)
// What it writes is for root alone: the log tells who connected where. Only
// the API's socket is open to all (API.swift), and it checks who asks.
umask(0o077)
if !asUser {
	mkdir(stateDir, 0o700)
	chmod(stateDir, 0o700)
	for f in ["log.json", "notes.json", "rules.json"] { chmod((stateDir as NSString).appendingPathComponent(f), 0o600) }
}
let daemon = Daemon()
do {
	try daemon.start()
} catch {
	log("\(error)")
	exit(1)
}
var signals: [DispatchSourceSignal] = []
for sig in [SIGTERM, SIGINT] {
	signal(sig, SIG_IGN)
	let s = DispatchSource.makeSignalSource(signal: sig, queue: daemon.queue)
	s.setEventHandler {
		daemon.save()
		daemon.stopPF()
		unlink(socketPath)
		log("stopped")
		exit(0)
	}
	s.resume()
	signals.append(s)
}
dispatchMain()
