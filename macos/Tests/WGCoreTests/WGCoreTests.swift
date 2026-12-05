import Darwin
import Foundation
import CNames
import CommonCrypto
import CryptoKit
import XCTest
@testable import WGCore

final class AddrTests: XCTestCase {
	func testLAN() {
		XCTAssertTrue(Addr.isLAN(family: AF_INET, bytes: [192, 168, 0, 51]))
		XCTAssertTrue(Addr.isLAN(family: AF_INET, bytes: [10, 1, 2, 3]))
		XCTAssertTrue(Addr.isLAN(family: AF_INET, bytes: [172, 31, 0, 1]))
		XCTAssertFalse(Addr.isLAN(family: AF_INET, bytes: [172, 32, 0, 1]))
		XCTAssertFalse(Addr.isLAN(family: AF_INET, bytes: [17, 253, 144, 10]))
		XCTAssertTrue(Addr.isLAN(family: AF_INET6, bytes: [0xfe, 0x80] + [UInt8](repeating: 0, count: 13) + [1]))
		XCTAssertFalse(Addr.isLAN(family: AF_INET6, bytes: [0x26, 0x00] + [UInt8](repeating: 0, count: 13) + [1]))
	}

	func testMappedIPv4() {
		let e = Endpoint(family: AF_INET6, bytes: [UInt8](repeating: 0, count: 10) + [0xff, 0xff, 192, 168, 0, 1], port: 80)
		XCTAssertEqual(e.family, AF_INET)
		XCTAssertEqual(e.ip, "192.168.0.1")
	}

	func testInternal() {
		// fe80::aede:48ff:fe33:4455, the T2 chip's side of the iBridge link
		let t2: [UInt8] = [0xfe, 0x80, 0, 0, 0, 0, 0, 0, 0xae, 0xde, 0x48, 0xff, 0xfe, 0x33, 0x44, 0x55]
		XCTAssertTrue(Addr.isInternal(Endpoint(family: AF_INET6, bytes: t2, port: 49939)))
		var other = t2
		other[8] = 0x12
		XCTAssertFalse(Addr.isInternal(Endpoint(family: AF_INET6, bytes: other, port: 1)))
	}

	func testLinkLocalScopeDropped() {
		// fe80:4::aede:48ff:fe00:1122, as libproc gives it
		let b: [UInt8] = [0xfe, 0x80, 0, 4, 0, 0, 0, 0, 0xae, 0xde, 0x48, 0xff, 0xfe, 0x00, 0x11, 0x22]
		let e = Endpoint(family: AF_INET6, bytes: b, port: 49153)
		XCTAssertEqual(e.ip, "fe80::aede:48ff:fe00:1122")
		XCTAssertTrue(Addr.isInternal(e))
	}

	func testSockaddr() {
		var sin = sockaddr_in()
		sin.sin_family = sa_family_t(AF_INET)
		sin.sin_port = UInt16(443).bigEndian
		inet_pton(AF_INET, "17.253.144.10", &sin.sin_addr)
		var ss = sockaddr_storage()
		withUnsafeMutableBytes(of: &ss) { p in withUnsafeBytes(of: sin) { p.copyMemory(from: $0) } }
		let e = Endpoint(ss)
		XCTAssertEqual(e?.ip, "17.253.144.10")
		XCTAssertEqual(e?.port, 443)
	}
}

final class AppInfoTests: XCTestCase {
	func testOutermostApp() {
		let helper = "/Applications/Google Chrome.app/Contents/Frameworks/Google Chrome Framework.framework/Versions/1/Helpers/Google Chrome Helper.app/Contents/MacOS/Google Chrome Helper"
		XCTAssertEqual(AppInfoResolver.outermostApp(helper), "/Applications/Google Chrome.app")
		XCTAssertNil(AppInfoResolver.outermostApp("/usr/bin/curl"))
		let py = "/Applications/Xcode.app/Contents/Developer/Library/Frameworks/Python3.framework/Versions/3.9/Resources/Python.app/Contents/MacOS/Python"
		XCTAssertEqual(AppInfoResolver.outermostApp(py),
			"/Applications/Xcode.app/Contents/Developer/Library/Frameworks/Python3.framework/Versions/3.9/Resources/Python.app", "Xcode's Python is not Xcode")
		XCTAssertNil(AppInfoResolver.outermostApp("/Applications/Xcode.app/Contents/Developer/usr/bin/git"))
	}

	func testPlaces() {
		XCTAssertTrue(AppInfoResolver.isApplicationsPath("/System/Applications/Mail.app"))
		XCTAssertTrue(AppInfoResolver.isApplicationsPath("/Users/wai/Applications/Foo.app"))
		XCTAssertFalse(AppInfoResolver.isApplicationsPath("/System/Library/CoreServices/PowerChime.app"))
		XCTAssertTrue(AppInfoResolver.isSystemPath("/usr/sbin/mDNSResponder"))
		XCTAssertFalse(AppInfoResolver.isSystemPath("/usr/local/bin/gh"))
		XCTAssertFalse(AppInfoResolver.isSystemPath("/usr/bin/curl"))
		XCTAssertTrue(AppInfoResolver.isXPCService(
			"/System/Library/Frameworks/WebKit.framework/Versions/A/XPCServices/com.apple.WebKit.Networking.xpc/Contents/MacOS/com.apple.WebKit.Networking"))
		XCTAssertFalse(AppInfoResolver.isXPCService("/usr/bin/curl"))
		XCTAssertTrue(AppInfoResolver.looksLikeVersion("2.1.337"))
		XCTAssertFalse(AppInfoResolver.looksLikeVersion("curl"))
		XCTAssertFalse(AppInfoResolver.looksLikeVersion("7z"))
	}

	func testResolveSelf() {
		let p = AppInfoResolver().resolve(pid: Int(getpid()), name: "xctest")
		XCTAssertEqual(p.pid, Int(getpid()))
		XCTAssertNotNil(p.exe)
		XCTAssertEqual(p.uid, Int(getuid()))
	}

	func testCommandRunByAPersonIsApp() throws {
		let task = Process()
		task.executableURL = URL(fileURLWithPath: "/bin/sleep")
		task.arguments = ["2"]
		try task.run()
		defer { task.terminate() }
		let p = AppInfoResolver().resolve(pid: Int(task.processIdentifier), name: "sleep")
		XCTAssertEqual(p.exe, "/bin/sleep")
		XCTAssertEqual(p.kind, getuid() < 500 ? "system" : "app")
		XCTAssertTrue(p.apple)
	}

	func testSystemProgramIsApple() {
		let (_, apple, developer) = AppInfoResolver.signature("/usr/bin/curl")
		XCTAssertNil(developer, "Apple's own: no developer name")
		XCTAssertTrue(apple)
	}

	func testGoneProcess() {
		let p = AppInfoResolver().resolve(pid: 999_999, name: "gone")
		XCTAssertEqual(p.name, "gone")
		XCTAssertEqual(p.kind, "unknown")
		XCTAssertNil(p.exe)
	}
}

final class SocketsTests: XCTestCase {
	func testListenersAreListedOnceAndSaidWhatTheyAre() {
		let ls = Sockets.listeners()
		XCTAssertEqual(ls.count, Set(ls).count)
		for l in ls where Addr.isInternal(l.local) { XCTAssertEqual(l.reach(), "internal") }
		for l in ls where l.proto == "udp" && Sockets.ephemeral.contains(l.local.port) { XCTAssertEqual(l.role, "client") }
	}

	func testAllSocketsIncludeOurOwn() throws {
		let fd = socket(AF_INET, SOCK_DGRAM, 0)
		defer { close(fd) }
		let mine = Sockets.all().filter { $0.pid == Int(getpid()) && $0.proto == "udp" }
		XCTAssertTrue(mine.contains { $0.status == "unbound" })
	}
}

final class NoteTests: XCTestCase {
	func testParseJapanese() {
		let n = Note.parse("前置き\n名前：アクティベーション\n説明：本物の Mac であることを証明します。\n  ロックも扱います。", source: "Claude")
		XCTAssertEqual(n?.plain, "アクティベーション")
		XCTAssertEqual(n?.about, "本物の Mac であることを証明します。 ロックも扱います。")
		XCTAssertEqual(n?.source, "Claude")
	}

	func testParseEnglishAndFreeText() {
		XCTAssertEqual(Note.parse("Name: Wi-Fi\nAbout: Runs Wi-Fi.", source: "x")?.plain, "Wi-Fi")
		let free = Note.parse("  just some words  ", source: "x")
		XCTAssertNil(free?.plain)
		XCTAssertEqual(free?.about, "just some words")
		XCTAssertNil(Note.parse("  ", source: "x"))
	}

	func testSaveAndLoad() throws {
		let dir = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
		let path = dir.appendingPathComponent("notes.json").path
		try Notes(path: path).set("/usr/libexec/foo", Note(plain: "Foo", about: "Does foo.", source: "Claude"))
		XCTAssertEqual(Notes(path: path).notes["/usr/libexec/foo"]?.about, "Does foo.")
		try? FileManager.default.removeItem(at: dir)
	}
}

final class ProgramsTests: XCTestCase {
	func testKnownAndUnknown() {
		XCTAssertEqual(Programs.about(exe: "/usr/libexec/mobileactivationd", name: "x")?.plainJa, "アクティベーション")
		XCTAssertNotNil(Programs.about(exe: nil, name: "mDNSResponder"))
		XCTAssertNil(Programs.about(exe: "/usr/libexec/corekdld", name: "corekdld"))
	}

	func testPlaces() {
		let t2 = Endpoint(family: AF_INET6, bytes: [0xfe, 0x80, 0, 0, 0, 0, 0, 0, 0xae, 0xde, 0x48, 0xff, 0xfe, 0x33, 0x44, 0x55], port: 1)
		XCTAssertEqual(Addr.place(local: nil, remote: t2), "internal")
		XCTAssertEqual(Addr.place(local: nil, remote: Endpoint(family: AF_INET, bytes: [127, 0, 0, 1], port: 1)), "local")
		XCTAssertEqual(Addr.place(local: nil, remote: Endpoint(family: AF_INET, bytes: [192, 168, 0, 1], port: 1)), "lan")
		XCTAssertEqual(Addr.place(local: nil, remote: Endpoint(family: AF_INET, bytes: [17, 253, 144, 10], port: 1)), "internet")
	}

	func testProgramNames() {
		XCTAssertEqual(AppInfoResolver.nameFromIdentifier("com.anthropic.claude-code"), "Claude Code")
		XCTAssertEqual(AppInfoResolver.nameFromIdentifier("node"), "Node")
		XCTAssertEqual(AppInfoResolver.developerName("Developer ID Application: Anthropic PBC (Q6L2SF6YDW)", team: "Q6L2SF6YDW"), "Anthropic PBC")
		XCTAssertNil(AppInfoResolver.developerName("Apple Mac OS Application Signing", team: nil))
		XCTAssertNil(AppInfoResolver.developerName("Software Signing", team: nil))
	}

	func testMayRead() {
		XCTAssertTrue(Peer.mayRead(uid: 501, peer: 501, admin: false))
		XCTAssertFalse(Peer.mayRead(uid: 502, peer: 501, admin: false), "not other people's")
		XCTAssertFalse(Peer.mayRead(uid: 0, peer: 501, admin: false), "not the system's")
		XCTAssertFalse(Peer.mayRead(uid: nil, peer: 501, admin: false))
		XCTAssertTrue(Peer.mayRead(uid: 502, peer: 501, admin: true))
		XCTAssertTrue(Peer.mayRead(uid: nil, peer: 501, admin: true))
	}

	func testNames() {
		let n = Names()
		n.note(ip: "142.250.21.94", name: "WWW.Google.co.jp.", from: "dns", now: 1)
		XCTAssertEqual(n.lookup(ip: "142.250.21.94")?.name, "www.google.co.jp")
		n.note(ip: "142.250.21.94", name: "nrt12s.1e100.net", from: "ptr", now: 2)
		XCTAssertEqual(n.lookup(ip: "142.250.21.94")?.from, "dns", "a reverse lookup doesn't replace a DNS answer")
		n.note(ip: "142.250.21.94", name: "maps.google.com", from: "sni", lport: 50000, now: 3)
		XCTAssertEqual(n.lookup(ip: "142.250.21.94", lport: 50000)?.name, "maps.google.com")
		XCTAssertEqual(n.lookup(ip: "142.250.21.94", lport: 50001)?.name, "maps.google.com")
		XCTAssertNil(n.lookup(ip: "192.0.2.1"))
	}

	func testKnown() {
		XCTAssertEqual(Known.of(ip: Addr.normalize("2001:4860:4860:0::8888")!, host: nil, port: 443), "dns-google")
		XCTAssertEqual(Known.of(ip: "192.168.0.1", host: nil, port: 53, dnsServers: ["192.168.0.1"]), "dns-network")
		XCTAssertNil(Known.of(ip: "192.168.0.1", host: nil, port: 80, dnsServers: ["192.168.0.1"]))
		XCTAssertEqual(Known.of(ip: "2a02:26f7:d8:0:ace0:6e07::", host: "g2a02-26f7-00d8-0000-ace0-6e07-0000-0000.source.akaquill.net", port: 443), "apple-relay")
		XCTAssertEqual(Known.of(ip: "17.0.0.1", host: "mask.icloud.com", port: 443), "apple-relay")
		XCTAssertTrue(Words.peer(["known": "dns-google", "port": 443, "ip": "8.8.8.8"]).hasPrefix("Google Public DNS"))
	}

	func testClearBefore() {
		let s = Store(path: nil)
		let p = ProcInfo(app: "a", kind: "app", name: "a", nameJa: nil, bundle: nil, bundleID: nil,
			exe: nil, team: nil, apple: false, uid: 501, pid: 1, via: nil)
		s.add(Record(proc: p, dir: "out", proto: "tcp", host: "old.example", ip: "192.0.2.1", port: 443, lan: false), now: 100)
		s.add(Record(proc: p, dir: "out", proto: "tcp", host: "new.example", ip: "192.0.2.2", port: 443, lan: false), now: 300)
		XCTAssertEqual(s.clear(before: 200), 1)
		XCTAssertEqual(s.records.values.map { $0.host }, ["new.example"])
		XCTAssertEqual(s.clear(), 1)
		XCTAssertTrue(s.records.isEmpty)
	}

	func testAppsSeen() {
		let s = Store(path: nil)
		let p = ProcInfo(app: "a", kind: "app", name: "a", nameJa: nil, bundle: nil, bundleID: nil,
			exe: nil, team: nil, apple: false, uid: 501, pid: 1, via: nil)
		XCTAssertFalse(s.apps.contains("a"))
		s.add(Record(proc: p, dir: "out", proto: "tcp", host: "x.example", ip: "192.0.2.1", port: 443, lan: false), now: 100)
		XCTAssertTrue(s.apps.contains("a"))
		s.clear(before: 200)
		XCTAssertFalse(s.apps.contains("a"), "cleared: new again to the daemon (the app remembers whom it told)")
	}

	func testNameRecord() {
		let s = Store(path: nil)
		let p = ProcInfo(app: "com.apple.Safari", kind: "app", name: "Safari", nameJa: nil, bundle: nil, bundleID: nil,
			exe: nil, team: nil, apple: true, uid: 501, pid: 1, via: nil)
		s.add(Record(proc: p, dir: "out", proto: "tcp", host: "github.com", ip: "140.82.113.3", port: 443, lan: false), now: 10)
		s.add(Record(proc: p, dir: "out", proto: "tcp", host: nil, ip: "140.82.113.4", port: 443, lan: false), now: 20)
		let key = s.unnamed(ip: "140.82.113.4").first!
		let new = s.name(key, host: "github.com", from: "sni", known: nil)
		XCTAssertEqual(s.records.count, 1, "the same name: one record")
		XCTAssertEqual(s.records[new]?.count, 2)
		XCTAssertEqual(s.records[new]?.first, 10)
		XCTAssertEqual(s.records[new]?.last, 20)
		s.add(Record(proc: p, dir: "out", proto: "tcp", host: nil, ip: "2.2.2.2", port: 443, lan: false), now: 30)
		let k2 = s.name(s.unnamed(ip: "2.2.2.2").first!, host: "a.example.net", from: "ptr", known: nil)
		XCTAssertTrue(k2.contains("2.2.2.2"), "by address when only a reverse lookup names it")
		XCTAssertTrue(s.unnamed(ip: "2.2.2.2").isEmpty)
	}

	func testVirtualMachines() {
		XCTAssertTrue(Interfaces.isVirtualMachineInterface("bridge100"))
		XCTAssertTrue(Interfaces.isVirtualMachineInterface("bridge101"))
		XCTAssertTrue(Interfaces.isVirtualMachineInterface("vmnet8"))
		XCTAssertFalse(Interfaces.isVirtualMachineInterface("bridge0"))
		XCTAssertFalse(Interfaces.isVirtualMachineInterface("en0"))
		let net = Subnet(interface: "bridge101", family: AF_INET, address: [192, 168, 69, 1], mask: [255, 255, 255, 0])
		let guest = Endpoint(family: AF_INET, bytes: [192, 168, 69, 2], port: 22)
		XCTAssertTrue(net.contains(guest))
		XCTAssertFalse(net.contains(Endpoint(family: AF_INET, bytes: [192, 168, 0, 2], port: 22)))
		XCTAssertEqual(Addr.place(local: nil, remote: guest, vm: [net]), "vm")
		XCTAssertEqual(Addr.place(local: nil, remote: guest), "lan")
		let l = Listener(pid: 1, proto: "tcp", local: Endpoint(family: AF_INET, bytes: [192, 168, 69, 1], port: 80))
		XCTAssertEqual(l.reach(vm: [net]), "vm")
		XCTAssertEqual(l.reach(), "network")
	}

	func testAskURL() {
		let u = Ask.url(service: "claude", question: "a & b?")
		XCTAssertEqual(u?.absoluteString, "https://claude.ai/new?q=a%20%26%20b%3F")
		XCTAssertEqual(Ask.url(service: "Gemini", question: "x")?.absoluteString, "https://gemini.google.com/app")
		XCTAssertNil(Ask.url(service: "nope", question: "x"))
	}

	func testQuestionAsksForTheForm() {
		let q = Ask.question(program: ["name": "corekdld", "exe": "/usr/libexec/corekdld", "apple": true, "uid": 0],
			records: [["host": "x", "port": 1, "proto": "tcp", "where": "internal", "count": 2]], listening: [], ja: true)
		XCTAssertTrue(q.contains("名前："))
		XCTAssertTrue(q.contains("Mac の内部の部品"))
	}
}

final class StoreTests: XCTestCase {
	func proc() -> ProcInfo {
		ProcInfo(app: "com.apple.Safari", kind: "app", name: "Safari", nameJa: nil, bundle: "/Applications/Safari.app",
			bundleID: "com.apple.Safari", exe: "/Applications/Safari.app/Contents/MacOS/Safari", team: nil, apple: true,
			uid: 501, pid: 1, via: nil)
	}

	func testCounts() {
		let s = Store(path: nil)
		let r = Record(proc: proc(), dir: "out", proto: "tcp", host: nil, ip: "17.253.144.10", port: 443, lan: false)
		s.add(r, now: 100)
		s.add(r, now: 200)
		XCTAssertEqual(s.records.count, 1)
		let rec = s.records.values.first!
		XCTAssertEqual(rec.count, 2)
		XCTAssertEqual(rec.first, 100)
		XCTAssertEqual(rec.last, 200)
	}

	func testSaveAndLoad() throws {
		let dir = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
		let path = dir.appendingPathComponent("log.json").path
		let s = Store(path: path)
		s.add(Record(proc: proc(), dir: "out", proto: "tcp", host: "www.apple.com", ip: "17.253.144.10", port: 443, lan: false))
		try s.save()
		let again = Store(path: path)
		XCTAssertEqual(again.records.count, 1)
		XCTAssertEqual(again.records.values.first?.host, "www.apple.com")
		XCTAssertEqual(again.records.values.first?.apple, true)
		try? FileManager.default.removeItem(at: dir)
	}

	func testTrim() {
		let s = Store(path: nil)
		for i in 0..<(Store.maxRecords + 10) {
			s.add(Record(proc: proc(), dir: "out", proto: "tcp", host: nil, ip: "10.0.0.1", port: i, lan: true), now: i)
		}
		XCTAssertEqual(s.records.count, Store.maxRecords)
		XCTAssertNil(s.records.values.first { $0.port < 10 })
	}
}

/// The keys of QUIC's Initial packets, against the examples of RFC 9001 (v1)
/// and RFC 9369 (v2), appendix A.
final class QUICTests: XCTestCase {
	func hex(_ b: [UInt8]) -> String { b.map { String(format: "%02x", $0) }.joined() }

	func keys(_ version: UInt32) -> (String, String, String) {
		let dcid: [UInt8] = [0x83, 0x94, 0xc8, 0xf0, 0x3e, 0x51, 0x57, 0x08]
		var key = [UInt8](repeating: 0, count: 16), iv = [UInt8](repeating: 0, count: 12), hp = [UInt8](repeating: 0, count: 16)
		XCTAssertEqual(wg_names_quic_keys(version, dcid, Int32(dcid.count), &key, &iv, &hp), 1)
		return (hex(key), hex(iv), hex(hp))
	}

	func testVersion1() {
		let (key, iv, hp) = keys(1)
		XCTAssertEqual(key, "1f369613dd76d5467730efcbe3b1a22d")
		XCTAssertEqual(iv, "fa044b2f42a3fd3b46fb255c")
		XCTAssertEqual(hp, "9f50449e04a0e810283a1e9933adedd2")
	}

	func testVersion2() {
		let (key, iv, hp) = keys(0x6b3343cf)
		XCTAssertEqual(key, "8b1a0bc121284290a29e0971b5cd045d")
		XCTAssertEqual(iv, "91f73e2351d8fa91660e909f")
		XCTAssertEqual(hp, "45b95e15235d6f45a6b19cbcb0294ba9")
	}

	func testUnknownVersion() {
		var key = [UInt8](repeating: 0, count: 16), iv = [UInt8](repeating: 0, count: 12), hp = [UInt8](repeating: 0, count: 16)
		XCTAssertEqual(wg_names_quic_keys(0xff00001d, [1, 2, 3, 4], 4, &key, &iv, &hp), 0)
	}
}

/// Client Initial packets made here (encrypted as a QUIC client does), read
/// back as from the network.
final class QUICPacketTests: XCTestCase {
	let dcid: [UInt8] = [0x83, 0x94, 0xc8, 0xf0, 0x3e, 0x51, 0x57, 0x08]

	/// A ClientHello naming the server, made long with a padding extension.
	func clientHello(_ name: String, padding: Int) -> [UInt8] {
		let n = Array(name.utf8)
		var ext: [UInt8] = [0x00, 0x15] // a padding extension first
		ext.append(contentsOf: be16(padding))
		ext.append(contentsOf: [UInt8](repeating: 0, count: padding))
		ext.append(contentsOf: [0x00, 0x00]) // server_name
		ext.append(contentsOf: be16(n.count + 5))
		ext.append(contentsOf: be16(n.count + 3))
		ext.append(0)
		ext.append(contentsOf: be16(n.count))
		ext.append(contentsOf: n)
		var body: [UInt8] = [0x03, 0x03]
		body.append(contentsOf: [UInt8](repeating: 7, count: 32)) // random
		body.append(0) // no session ID
		body.append(contentsOf: [0x00, 0x02, 0x13, 0x01, 0x01, 0x00]) // one cipher suite, no compression
		body.append(contentsOf: be16(ext.count))
		body.append(contentsOf: ext)
		var hello: [UInt8] = [0x01, 0]
		hello.append(contentsOf: be16(body.count))
		hello.append(contentsOf: body)
		return hello
	}

	func be16(_ v: Int) -> [UInt8] { [UInt8(v >> 8), UInt8(v & 0xff)] }
	func varint(_ v: Int) -> [UInt8] { v < 64 ? [UInt8(v)] : [0x40 | UInt8(v >> 8), UInt8(v & 0xff)] }

	func ecb(_ key: [UInt8], _ block: [UInt8]) -> [UInt8] {
		var out = [UInt8](repeating: 0, count: 16), moved = 0
		_ = CCCrypt(CCOperation(kCCEncrypt), CCAlgorithm(kCCAlgorithmAES), CCOptions(kCCOptionECBMode), key, 16, nil, block, 16, &out, 16, &moved)
		return out
	}

	/// One Initial packet carrying the CRYPTO frames given (offset, data), padded to 1200.
	func initial(_ frames: [(Int, [UInt8])], pn: UInt8) throws -> [UInt8] {
		var key = [UInt8](repeating: 0, count: 16), iv = [UInt8](repeating: 0, count: 12), hp = [UInt8](repeating: 0, count: 16)
		XCTAssertEqual(wg_names_quic_keys(1, dcid, Int32(dcid.count), &key, &iv, &hp), 1)
		var payload: [UInt8] = []
		for (off, data) in frames {
			payload.append(0x06)
			payload.append(contentsOf: varint(off))
			payload.append(contentsOf: varint(data.count))
			payload.append(contentsOf: data)
		}
		var header: [UInt8] = [0xc0, 0, 0, 0, 1, UInt8(dcid.count)]
		header.append(contentsOf: dcid)
		header.append(contentsOf: [0, 0]) // no source ID, no token
		let total = 1200 - header.count - 2 - 1 - 16 // length (2), packet number (1), tag
		payload += [UInt8](repeating: 0, count: max(0, total - payload.count)) // PADDING frames
		let length = 1 + payload.count + 16
		header.append(contentsOf: [0x40 | UInt8(length >> 8), UInt8(length & 0xff), pn])
		var nonce = iv
		nonce[11] ^= pn
		let box = try AES.GCM.seal(payload, using: SymmetricKey(data: key), nonce: AES.GCM.Nonce(data: nonce), authenticating: header)
		var packet = header
		packet.append(contentsOf: box.ciphertext)
		packet.append(contentsOf: box.tag)
		let pnOff = header.count - 1
		let mask = ecb(hp, Array(packet[(pnOff + 4)..<(pnOff + 20)]))
		packet[0] ^= mask[0] & 0x0f
		packet[pnOff] ^= mask[1]
		return packet
	}

	func read(_ a: [UInt8], _ b: [UInt8]? = nil) -> String? {
		var out = [CChar](repeating: 0, count: 256)
		let ok: Int32
		if let b {
			ok = wg_names_test_quic(a, Int32(a.count), b, Int32(b.count), &out)
		} else {
			ok = wg_names_test_quic(a, Int32(a.count), nil, 0, &out)
		}
		return ok == 1 ? String(cString: out) : nil
	}

	func testOnePacket() throws {
		let hello = clientHello("www.example.com", padding: 100)
		XCTAssertEqual(read(try initial([(0, hello)], pn: 0)), "www.example.com")
	}

	/// As Chrome: a ClientHello too long for one packet, its pieces out of order.
	func testTwoPacketsOutOfOrder() throws {
		let hello = clientHello("www.youtube.com", padding: 1500)
		let a = Array(hello[0..<600]), b = Array(hello[600..<1100]), c = Array(hello[1100...])
		let first = try initial([(600, b), (0, a)], pn: 0)
		let second = try initial([(1100, c)], pn: 1)
		XCTAssertNil(read(first), "the name is in the second packet")
		XCTAssertEqual(read(first, second), "www.youtube.com")
	}

	func testNotQUIC() {
		XCTAssertNil(read([UInt8](repeating: 0x55, count: 1250)))
	}
}

final class LaunchJobsTests: XCTestCase {
	func testEntries() {
		let d: [String: Any] = ["Label": "com.apple.netbiosd", "Program": "/usr/sbin/netbiosd",
			"Sockets": ["NS": ["SockServiceName": "netbios-ns", "SockType": "dgram"],
				"Unix": ["SockPathName": "/var/run/x"],
				"Many": [["SockServiceName": "8021"], ["SockServiceName": 8022, "SockPassive": false]]]]
		let e = Dictionary(LaunchJobs.entries(d), uniquingKeysWith: { a, _ in a })
		XCTAssertEqual(Set(e.keys), ["137/udp", "8021/tcp"])
		XCTAssertEqual(e["137/udp"].map(LaunchJobs.name), "netbiosd")
		XCTAssertEqual(LaunchJobs.name(LaunchJob(label: "com.openssh.sshd", program: nil)), "sshd")
	}

	func testThisMac() {
		XCTAssertEqual(LaunchJobs.job(port: 137, proto: "udp")?.label, "com.apple.netbiosd")
	}
}

final class InboundTests: XCTestCase {
	let smb = Waiting(app: "/usr/sbin/smbd", proto: "tcp", port: 445)
	let mdns = Waiting(app: "/usr/sbin/mDNSResponder", proto: "udp", port: 5353)
	let chromeMDNS = Waiting(app: "com.google.Chrome", proto: "udp", port: 5353)
	let dev = Waiting(app: "/usr/bin/python3", proto: "tcp", port: 8000)
	let dhcp = Waiting(app: "/usr/libexec/configd", proto: "udp", port: 68)

	func testTurningOnKeepsWhatIsThereOnTheLAN() {
		let r = Inbound(path: nil)
		XCTAssertTrue(r.adopt([dev]).isEmpty, "off: nothing is taken in")
		r.turn(on: true, waiting: [smb, mdns])
		XCTAssertEqual(r.accept(smb.app), "lan")
		XCTAssertEqual(r.adopt([smb, dev]), [dev.app], "what comes later")
		XCTAssertEqual(r.accept(dev.app), "none")
	}

	func testSharedPortGetsTheMostOpen() {
		let r = Inbound(path: nil)
		r.turn(on: true, waiting: [mdns])
		r.adopt([chromeMDNS, dev, dhcp])
		let p = r.ports([mdns, chromeMDNS, dev, dhcp])
		XCTAssertEqual(p["5353/udp"], "lan")
		XCTAssertEqual(p["8000/tcp"], "none")
		XCTAssertNil(p["68/udp"], "DHCP's answers always pass")
		XCTAssertNil(r.ports([Waiting(app: "/usr/libexec/bootpd", proto: "udp", port: 67)])["67/udp"],
			"the virtual machines' DHCP too")
	}

	func testForAWhile() {
		let r = Inbound(path: nil)
		r.turn(on: true, waiting: [smb])
		r.set(smb.app, accept: "any", minutes: 60, now: 1000)
		XCTAssertEqual(r.services[smb.app], ServiceRule(accept: "any", until: 1000 + 3600, back: "lan"))
		r.set(smb.app, accept: "any", minutes: 10, now: 2000)
		XCTAssertEqual(r.services[smb.app]?.back, "lan", "longer again: still back to what it was")
		XCTAssertFalse(r.expire(now: 2000))
		XCTAssertTrue(r.expire(now: 2600))
		XCTAssertEqual(r.services[smb.app], ServiceRule(accept: "lan"))
	}

	func testSavedAndRead() throws {
		let path = NSTemporaryDirectory() + "wg-rules-\(getpid()).json"
		defer { unlink(path) }
		let r = Inbound(path: path)
		r.turn(on: true, waiting: [smb])
		r.set(dev.app, accept: "none", now: 0)
		try r.save()
		let again = Inbound(path: path)
		XCTAssertTrue(again.on)
		XCTAssertEqual(again.services, r.services)
	}

	func testRuleset() {
		let text = Inbound.ruleset(ports: ["445/tcp": "lan", "8000/tcp": "none", "22/tcp": "none", "137/udp": "lan", "5353/udp": "any"],
			interfaces: ["en0", "awdl0"], lan: ["192.168.0.0/24", "fe80::/10"])
		XCTAssertEqual(text, """
			# WhiteGate Lite: who may connect to the services waiting on this Mac.
			pass in quick on { awdl0 en0 } proto tcp from { 192.168.0.0/24, fe80::/10 } to any port 445 flags S/SA keep state
			block drop in quick on { awdl0 en0 } proto tcp from any to any port { 22 445 8000 } flags S/SA
			pass in quick on { awdl0 en0 } proto udp from { 192.168.0.0/24, fe80::/10 } to any port 137 keep state
			block drop in quick on { awdl0 en0 } proto udp from any to any port 137

			""")
	}

	func testCIDR() {
		XCTAssertEqual(Interfaces.cidr(family: AF_INET, address: [192, 168, 0, 51], mask: [255, 255, 255, 0]), "192.168.0.0/24")
		let (ifs, lan) = Interfaces.forRules()
		XCTAssertFalse(ifs.contains("lo0"))
		XCTAssertTrue(lan.contains("fe80::/10"))
	}
}
