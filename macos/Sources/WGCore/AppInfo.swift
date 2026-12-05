// Who a process is: its program, the app it belongs to, whether it is part
// of macOS. The macOS counterpart of daemon/proc.c and appinfo.c.
import Darwin
import Foundation
import Security

public struct ProcInfo: Sendable {
	public var app: String        // what records are grouped by: the bundle ID, or the program's path
	public var kind: String       // "app", "system" or "unknown"
	public var name: String
	public var nameJa: String?
	public var bundle: String?    // the .app's path (the UI takes the icon from it)
	public var bundleID: String?
	public var exe: String?       // the program
	public var team: String?      // code signing Team ID
	public var apple = false      // signed by Apple as part of macOS
	public var uid: Int?
	public var pid: Int
	public var via: String?       // the process that did the work for it, when not itself
	public var developer: String? = nil // who signed it (Developer ID): "Anthropic PBC"

	public func json() -> [String: Any] {
		var o: [String: Any] = ["app": app, "kind": kind, "name": name, "pid": pid]
		o["name_ja"] = nameJa
		o["bundle"] = bundle
		o["bundle_id"] = bundleID
		o["icon"] = bundle
		o["exe"] = exe
		o["team"] = team
		if apple { o["apple"] = true }
		o["uid"] = uid
		o["via"] = via
		o["developer"] = developer
		return o
	}
}

/// Turns pids into ProcInfo. What doesn't change for a program (its bundle,
/// name, signature) is kept by path.
public final class AppInfoResolver {
	struct Static {
		var app: String
		var name: String
		var nameJa: String?
		var bundle: String?
		var bundleID: String?
		var team: String?
		var developer: String?
		var apple: Bool
		var inApplications: Bool
		var systemPath: Bool
	}

	private var cache: [String: Static] = [:]
	private let responsible: (@convention(c) (pid_t) -> pid_t)?

	public init() {
		// Private, in libsystem: the app an XPC service or helper works for
		// (WebKit's networking process for Safari).
		if let p = dlsym(UnsafeMutableRawPointer(bitPattern: -2), "responsibility_get_pid_responsible_for_pid") {
			responsible = unsafeBitCast(p, to: (@convention(c) (pid_t) -> pid_t).self)
		} else {
			responsible = nil
		}
	}

	/// pid: the process that owns the socket; epid: the one it works for
	/// (0 if itself); name: its short name, used when it is already gone.
	public func resolve(pid: Int, epid: Int = 0, name: String) -> ProcInfo {
		var target = epid > 0 && epid != pid ? epid : pid
		var via: String? = target != pid ? name : nil
		// An XPC service counts as the app it works for. Only those: a command
		// run in Terminal is "responsible" to Terminal, but is itself.
		if let responsible, target > 0, let tpath = Self.path(of: target), Self.isXPCService(tpath) {
			let r = Int(responsible(pid_t(target)))
			if r > 0, r != target, let rpath = Self.path(of: r), Self.outermostApp(rpath) != nil {
				via = via ?? (tpath as NSString).lastPathComponent
				target = r
			}
		}
		let uid = Self.uid(of: target)
		guard let exe = Self.path(of: target) else {
			return ProcInfo(app: name.isEmpty ? "?" : name, kind: uid.map { $0 < 500 ? "system" : "unknown" } ?? "unknown",
				name: name.isEmpty ? "?" : name, uid: uid, pid: target, via: via)
		}
		let s = staticInfo(exe)
		let kind: String
		// The parts of macOS (and whatever runs as a system user) are "system";
		// apps, and commands a person runs (curl in Terminal), are "app".
		if s.inApplications {
			kind = "app"
		} else if s.systemPath {
			kind = "system"
		} else if let uid, uid < 500 {
			kind = "system"
		} else {
			kind = "app"
		}
		return ProcInfo(app: s.app, kind: kind, name: s.name, nameJa: s.nameJa, bundle: s.bundle,
			bundleID: s.bundleID, exe: exe, team: s.team, apple: s.apple, uid: uid, pid: target, via: via,
			developer: s.developer)
	}

	/// A program that is not running (a launchd job waiting for a connection).
	public func program(exe: String, uid: Int?) -> ProcInfo {
		let s = staticInfo(exe)
		let kind = s.inApplications ? "app" : (s.systemPath || (uid ?? 0) < 500) ? "system" : "app"
		return ProcInfo(app: s.app, kind: kind, name: s.name, nameJa: s.nameJa, bundle: s.bundle,
			bundleID: s.bundleID, exe: exe, team: s.team, apple: s.apple, uid: uid, pid: 0, via: nil,
			developer: s.developer)
	}

	func staticInfo(_ exe: String) -> Static {
		if let s = cache[exe] { return s }
		var s = Static(app: exe, name: (exe as NSString).lastPathComponent, team: nil, apple: false,
			inApplications: false, systemPath: Self.isSystemPath(exe))
		if let appPath = Self.outermostApp(exe) {
			s.bundle = appPath
			s.inApplications = Self.isApplicationsPath(appPath)
			let b = Bundle(path: appPath)
			let info = b?.infoDictionary ?? [:]
			s.bundleID = info["CFBundleIdentifier"] as? String
			if let id = s.bundleID { s.app = id }
			s.name = (info["CFBundleDisplayName"] as? String) ?? (info["CFBundleName"] as? String)
				?? ((appPath as NSString).lastPathComponent as NSString).deletingPathExtension
			s.nameJa = Self.japaneseName(appPath)
			(s.team, s.apple, s.developer) = Self.signature(appPath)
		} else {
			(s.team, s.apple, s.developer) = Self.signature(exe)
			// A program named for its version (…/claude/versions/2.1.337):
			// its signing identifier names it, and keeps its records
			// together when it is updated (a new path each time).
			if Self.looksLikeVersion(s.name), let id = Self.signingIdentifier(exe) {
				s.app = id
				s.name = Self.nameFromIdentifier(id)
			}
		}
		cache[exe] = s
		return s
	}

	// MARK: - Pieces, kept apart for the tests

	/// The outermost .app around a program: a browser's helpers count as the browser.
	public static func outermostApp(_ path: String) -> String? {
		var parts = path.split(separator: "/", omittingEmptySubsequences: false)
		// Xcode's developer tools (Contents/Developer: python3, git, clang)
		// are themselves, not Xcode: the app inside, if any (Python.app).
		if let d = parts.firstIndex(of: "Developer"), d >= 2, parts[d - 1] == "Contents", parts[d - 2].hasSuffix(".app") {
			parts = Array(parts[(d + 1)...])
			guard let i = parts.firstIndex(where: { $0.hasSuffix(".app") }) else { return nil }
			let head = path.split(separator: "/", omittingEmptySubsequences: false)
			return (head[...d] + parts[...i]).joined(separator: "/")
		}
		guard let i = parts.firstIndex(where: { $0.hasSuffix(".app") }) else { return nil }
		return parts[...i].joined(separator: "/")
	}

	public static func isXPCService(_ exe: String) -> Bool {
		exe.contains(".xpc/Contents/MacOS/")
	}

	public static func isApplicationsPath(_ app: String) -> Bool {
		app.hasPrefix("/Applications/") || app.hasPrefix("/System/Applications/") ||
			app.hasPrefix("/System/Volumes/Preboot/Cryptexes/App/System/Applications/") ||
			(app.hasPrefix("/Users/") && app.contains("/Applications/"))
	}

	/// Where macOS keeps its own services. Not /usr/bin and /bin: commands
	/// there are what a person runs, and count as theirs when they do.
	public static func isSystemPath(_ exe: String) -> Bool {
		for p in ["/System/", "/usr/libexec/", "/usr/sbin/", "/sbin/", "/Library/Apple/"]
		where exe.hasPrefix(p) {
			return true
		}
		return false
	}

	static func path(of pid: Int) -> String? {
		var buf = [CChar](repeating: 0, count: Int(MAXPATHLEN) * 4)
		return proc_pidpath(Int32(pid), &buf, UInt32(buf.count)) > 0 ? String(cString: buf) : nil
	}

	static func uid(of pid: Int) -> Int? {
		var info = proc_bsdinfo()
		let size = Int32(MemoryLayout<proc_bsdinfo>.size)
		return proc_pidinfo(Int32(pid), PROC_PIDTBSDINFO, 0, &info, size) == size ? Int(info.pbi_uid) : nil
	}

	/// The app's name in Japanese, from its ja (or Japanese) InfoPlist.
	static func japaneseName(_ app: String) -> String? {
		let res = (app as NSString).appendingPathComponent("Contents/Resources")
		for dir in ["ja.lproj", "Japanese.lproj"] {
			let file = ((res as NSString).appendingPathComponent(dir) as NSString).appendingPathComponent("InfoPlist.strings")
			if let d = NSDictionary(contentsOfFile: file) {
				if let n = (d["CFBundleDisplayName"] ?? d["CFBundleName"]) as? String { return n }
			}
		}
		let table = (res as NSString).appendingPathComponent("InfoPlist.loctable")
		if let d = NSDictionary(contentsOfFile: table), let ja = d["ja"] as? [String: Any] {
			return (ja["CFBundleDisplayName"] ?? ja["CFBundleName"]) as? String
		}
		return nil
	}

	public static func looksLikeVersion(_ name: String) -> Bool {
		!name.isEmpty && name.first!.isNumber && name.allSatisfy { $0.isNumber || $0 == "." || $0 == "-" }
	}

	/// The identifier it was signed with (com.anthropic.claude-code), if not one
	/// made up from a hash by an ad hoc signature.
	static func signingIdentifier(_ path: String) -> String? {
		var code: SecStaticCode?
		var info: CFDictionary?
		guard SecStaticCodeCreateWithPath(URL(fileURLWithPath: path) as CFURL, [], &code) == errSecSuccess, let code,
			SecCodeCopySigningInformation(code, SecCSFlags(rawValue: kSecCSSigningInformation), &info) == errSecSuccess,
			let d = info as? [String: Any], d[kSecCodeInfoTeamIdentifier as String] != nil else { return nil }
		return d[kSecCodeInfoIdentifier as String] as? String
	}

	/// The Team ID, whether Apple signed it as part of macOS, and the
	/// developer's name from its Developer ID certificate.
	static func signature(_ path: String) -> (String?, Bool, String?) {
		var code: SecStaticCode?
		guard SecStaticCodeCreateWithPath(URL(fileURLWithPath: path) as CFURL, [], &code) == errSecSuccess,
			let code else { return (nil, false, nil) }
		var info: CFDictionary?
		guard SecCodeCopySigningInformation(code, SecCSFlags(rawValue: kSecCSSigningInformation), &info) == errSecSuccess,
			let d = info as? [String: Any] else { return (nil, false, nil) }
		let team = d[kSecCodeInfoTeamIdentifier as String] as? String
		let platform = (d[kSecCodeInfoPlatformIdentifier as String] as? NSNumber)?.intValue ?? 0
		var developer: String?
		if let certs = d[kSecCodeInfoCertificates as String] as? [SecCertificate], let leaf = certs.first,
			let summary = SecCertificateCopySubjectSummary(leaf) as String? {
			developer = developerName(summary, team: team)
		}
		return (team, platform != 0, developer)
	}

	/// "Developer ID Application: Anthropic PBC (Q6L2SF6YDW)" → "Anthropic PBC";
	/// nil for Apple's own certificates (the App Store's, macOS's).
	public static func developerName(_ summary: String, team: String?) -> String? {
		guard let colon = summary.range(of: ": "), summary.hasPrefix("Developer ID") || summary.hasPrefix("Apple Development")
			|| summary.hasPrefix("Apple Distribution") else { return nil }
		var name = String(summary[colon.upperBound...])
		if let team, name.hasSuffix(" (\(team))") { name.removeLast(team.count + 3) }
		name = name.trimmingCharacters(in: .whitespaces)
		return name.isEmpty ? nil : name
	}

	/// com.anthropic.claude-code → Claude Code.
	public static func nameFromIdentifier(_ id: String) -> String {
		let last = id.split(separator: ".").last.map(String.init) ?? id
		let words = last.split(whereSeparator: { $0 == "-" || $0 == "_" }).map { $0.prefix(1).uppercased() + $0.dropFirst() }
		return words.isEmpty ? id : words.joined(separator: " ")
	}
}
