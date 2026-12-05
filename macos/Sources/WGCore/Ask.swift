// "Ask an AI" about a program: the question, with all WhiteGate knows of
// it, for the person to read and send in their browser (as ui/aidialog.cpp
// on Linux). It ends by asking for a short answer in a set form, which
// Note.parse reads back so WhiteGate can remember it.
import Foundation

public enum Ask {
	public static let services: [(name: String, url: String)] = [
		("ChatGPT", "https://chatgpt.com/?q="),
		("Claude", "https://claude.ai/new?q="),
		("Copilot", "https://copilot.microsoft.com/?q="),
		("Gemini", "https://gemini.google.com/app"),
	]

	/// The URL that opens the service with the question (Gemini takes none:
	/// the question is to be pasted).
	public static func url(service: String, question: String) -> URL? {
		guard let s = services.first(where: { $0.name.lowercased() == service.lowercased() }) else { return nil }
		guard s.url.hasSuffix("?q=") else { return URL(string: s.url) }
		var allowed = CharacterSet.urlQueryAllowed
		allowed.remove(charactersIn: "&+=?#")
		return URL(string: s.url + (question.addingPercentEncoding(withAllowedCharacters: allowed) ?? ""))
	}

	static func placeName(_ place: String, ja: Bool) -> String {
		switch place {
		case "internal": return ja ? "Mac の内部の部品（T2 チップなど）" : "a part inside this Mac (the T2 chip)"
		case "local": return ja ? "この Mac の中" : "this Mac itself"
		case "vm": return ja ? "この Mac の仮想マシン" : "a virtual machine on this Mac"
		case "lan": return ja ? "LAN（同じネットワーク）" : "the local network"
		default: return ja ? "インターネット" : "the Internet"
		}
	}

	/// program: a record or socket of it (as the daemon gives them);
	/// records: where it connected; listening: where it waits.
	public static func question(program p: [String: Any], records: [[String: Any]], listening: [[String: Any]],
		ja: Bool) -> String {
		let v = ProcessInfo.processInfo.operatingSystemVersion
		let os = "\(v.majorVersion).\(v.minorVersion).\(v.patchVersion)"
		let name = p["name"] as? String ?? "?"
		var l: [String] = []
		if ja {
			l.append("Mac で、次のプログラムの通信が記録されました。何をするプログラムか、何のための通信か、止めても困らないものかを、初心者にも分かるように教えてください。")
			l.append("")
			l.append("■ プログラム：\(name)")
			if let exe = p["exe"] as? String { l.append("  ・実行ファイル：\(exe)") }
			if let b = p["bundle"] as? String { l.append("  ・アプリ：\(b)") }
			if p["apple"] as? Bool == true {
				l.append("  ・署名：Apple（macOS の一部）")
			} else if let team = p["team"] as? String {
				l.append("  ・署名：Team ID \(team)")
			} else {
				l.append("  ・署名：なし、または開発元の不明な署名")
			}
			if let uid = p["uid"] as? Int { l.append("  ・動かしているユーザー：" + (uid < 500 ? "システム（uid \(uid)）" : "ログインしているユーザー")) }
			if let via = p["via"] as? String { l.append("  ・実際に通信したプロセス：\(via)") }
			if !records.isEmpty {
				l.append("■ 通信先：")
				for r in records.prefix(12) {
					let host = r["host"] as? String ?? (r["ip"] as? String ?? "?")
					let dir = r["dir"] as? String == "in" ? "外から" : "→"
					l.append("  ・\(dir) \(host) \(r["port"] as? Int ?? 0)/\(r["proto"] as? String ?? "?")（\(placeName(r["where"] as? String ?? "internet", ja: true))）\(r["count"] as? Int ?? 0) 回")
				}
				if records.count > 12 { l.append("  ・ほか \(records.count - 12) 件") }
			}
			if !listening.isEmpty {
				l.append("■ 待ち受け：")
				for s in listening.prefix(8) {
					l.append("  ・\(s["local"] as? String ?? "?") \(s["lport"] as? Int ?? 0)/\(s["proto"] as? String ?? "?")")
				}
			}
			l.append("■ OS：macOS \(os)")
			l.append("")
			l.append("最後に、このプログラムの説明を次の形で、2〜3 文の日本語にまとめてください。")
			l.append("名前：（分かりやすい呼び名）")
			l.append("説明：（何をするプログラムか、なぜ通信するのか）")
		} else {
			l.append("My Mac recorded network activity by the program below. Please explain, for a beginner, what the program does, what the connections are for, and whether it is safe to stop them.")
			l.append("")
			l.append("- Program: \(name)")
			if let exe = p["exe"] as? String { l.append("  - Executable: \(exe)") }
			if let b = p["bundle"] as? String { l.append("  - App: \(b)") }
			if p["apple"] as? Bool == true {
				l.append("  - Signed by: Apple (part of macOS)")
			} else if let team = p["team"] as? String {
				l.append("  - Signed by: Team ID \(team)")
			} else {
				l.append("  - Signed by: no one, or an unknown developer")
			}
			if let uid = p["uid"] as? Int { l.append("  - Runs as: " + (uid < 500 ? "the system (uid \(uid))" : "the logged-in user")) }
			if let via = p["via"] as? String { l.append("  - The process that did the connecting: \(via)") }
			if !records.isEmpty {
				l.append("- Connections:")
				for r in records.prefix(12) {
					let host = r["host"] as? String ?? (r["ip"] as? String ?? "?")
					let dir = r["dir"] as? String == "in" ? "from" : "to"
					l.append("  - \(dir) \(host) port \(r["port"] as? Int ?? 0)/\(r["proto"] as? String ?? "?") (\(placeName(r["where"] as? String ?? "internet", ja: false))), \(r["count"] as? Int ?? 0) times")
				}
				if records.count > 12 { l.append("  - and \(records.count - 12) more") }
			}
			if !listening.isEmpty {
				l.append("- Waiting for connections on:")
				for s in listening.prefix(8) {
					l.append("  - \(s["local"] as? String ?? "?") port \(s["lport"] as? Int ?? 0)/\(s["proto"] as? String ?? "?")")
				}
			}
			l.append("- OS: macOS \(os)")
			l.append("")
			l.append("Finally, sum the program up in two or three sentences, in this form:")
			l.append("Name: (a plain name for it)")
			l.append("About: (what it does, and why it connects)")
		}
		return l.joined(separator: "\n")
	}
}
