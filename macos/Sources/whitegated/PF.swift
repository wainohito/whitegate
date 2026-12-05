// pf, for the inbound rules: an anchor under com.apple, which the standard
// /etc/pf.conf already reads (anchor "com.apple/*"), so no system file is
// changed. pf is turned on with a reference (pfctl -E) and given back
// (pfctl -X) when the rules are no longer wanted: other users of pf (Apple's
// own, a VPN) keep it on if they need it.
import Foundation

enum PF {
	static let anchor = "com.apple/150.WhiteGate"
	static let pfctl = "/sbin/pfctl"

	@discardableResult
	static func run(_ args: [String], input: String? = nil) -> (status: Int32, out: String, err: String) {
		let p = Process()
		p.executableURL = URL(fileURLWithPath: pfctl)
		p.arguments = args
		let out = Pipe(), err = Pipe(), inp = Pipe()
		p.standardOutput = out
		p.standardError = err
		p.standardInput = inp
		guard (try? p.run()) != nil else { return (-1, "", "cannot run pfctl") }
		if let input { inp.fileHandleForWriting.write(Data(input.utf8)) }
		try? inp.fileHandleForWriting.close()
		let o = out.fileHandleForReading.readDataToEndOfFile()
		let e = err.fileHandleForReading.readDataToEndOfFile()
		p.waitUntilExit()
		return (p.terminationStatus, String(decoding: o, as: UTF8.self), String(decoding: e, as: UTF8.self))
	}

	static var enabled: Bool { run(["-s", "info"]).out.contains("Status: Enabled") }

	/// Turns pf on with a reference; its token, to give it back.
	static func enable() -> String? {
		let r = run(["-E"])
		for line in (r.err + r.out).split(separator: "\n") where line.hasPrefix("Token") {
			return line.split(separator: ":").last.map { $0.trimmingCharacters(in: .whitespaces) }
		}
		return nil
	}

	static func release(_ token: String) {
		run(["-X", token])
	}

	/// Whether the main ruleset reads the com.apple anchors; when not (pf.conf
	/// not loaded since the Mac started), the standard pf.conf is loaded.
	static func ensureAnchorPoint() {
		if !run(["-s", "Anchors"]).out.contains("com.apple") {
			run(["-f", "/etc/pf.conf"])
		}
	}

	/// Loads the anchor's rules; nil when it worked, else what pfctl said.
	static func load(_ rules: String) -> String? {
		let r = run(["-a", anchor, "-f", "-"], input: rules)
		return r.status == 0 ? nil : r.err.trimmingCharacters(in: .whitespacesAndNewlines)
	}

	static var loadedRules: String { run(["-a", anchor, "-s", "rules"]).out }

	static func flush() {
		run(["-a", anchor, "-F", "all"])
	}
}
