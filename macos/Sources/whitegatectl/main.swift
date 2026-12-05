// whitegatectl for macOS: asks whitegated (as cli/whitegatectl.c does on
// Linux), and says what macOS's programs are. Japanese when the person's
// language is, else English.
import AppKit
import Foundation
import WGCore

let ja = Locale.preferredLanguages.first?.hasPrefix("ja") ?? false
func T(_ en: String, _ jp: String) -> String { ja ? jp : en }

let usage = T("""
	usage: whitegatectl COMMAND
	  status                 how WhiteGate is
	  apps                   programs and where they connected, by place
	  about PROGRAM          what a program is, where it connects, where it waits
	  ask PROGRAM [AI]       ask an AI what it is (ChatGPT, Claude, Copilot, Gemini)
	  note PROGRAM [AI]      remember the AI's answer (paste it, then Ctrl-D)
	  forget-note PROGRAM    forget it
	  listening              services waiting for connections
	  sockets                every socket, as lsof -i, with what each is
	  log | now              the records / connections open now (JSON)
	  clear                  forget the log (administrators)

	""", """
	使い方: whitegatectl コマンド
	  status                 WhiteGate の状態
	  apps                   プログラムと通信先（相手の場所ごと）
	  about プログラム       何のプログラムか、通信先、待ち受け
	  ask プログラム [AI]    AI にたずねる（ChatGPT、Claude、Copilot、Gemini）
	  note プログラム [AI]   AI の答えを覚える（貼り付けて Ctrl-D）
	  forget-note プログラム 覚えた答えを消す
	  listening              外からの接続を待っているサービス
	  sockets                すべてのソケット（lsof -i と同じ範囲）と、その意味
	  log | now              記録 / いまの通信（JSON）
	  clear                  記録を消す（管理者）

	""")

func fail(_ s: String) -> Never {
	FileHandle.standardError.write("whitegatectl: \(s)\n".data(using: .utf8)!)
	exit(1)
}

func printJSON(_ v: Any) {
	let data = (try? JSONSerialization.data(withJSONObject: v, options: [.prettyPrinted, .sortedKeys, .fragmentsAllowed])) ?? Data()
	print(String(decoding: data, as: UTF8.self))
}

// MARK: - Words

func placeName(_ p: String?) -> String {
	switch p {
	case "internal": return T("Inside this Mac (the T2 chip)", "Mac の内部の部品（T2 チップ）")
	case "local": return T("This Mac", "この Mac の中")
	case "lan": return T("Local network", "LAN")
	default: return T("Internet", "インターネット")
	}
}

func reachName(_ r: String?) -> String {
	switch r {
	case "internal": return T("only the T2 chip inside", "内部の T2 チップだけ")
	case "local": return T("only this Mac", "この Mac の中だけ")
	default: return T("other computers", "ほかのコンピュータから")
	}
}

func statusName(_ o: [String: Any]) -> String {
	switch o["status"] as? String {
	case "listening": return T("waiting for connections", "接続を待っている")
	case "connected": return T("connected", "通信中")
	case "unbound": return T("no port yet (used for settings, or not used yet)", "ポートなし（設定の問い合わせ用か、まだ使っていない）")
	case "open":
		let port = o["lport"] as? Int ?? 0
		return Sockets.ephemeral.contains(port)
			? T("its own end of a conversation", "アプリの通信の自分側の口")
			: T("waiting for messages", "受け取りを待っている")
	default: return (o["state"] as? String ?? "").lowercased()
	}
}

/// The name to show: the plain one in the person's language, with the program's own.
func shownName(_ o: [String: Any]) -> String {
	let name = (ja ? o["name_ja"] as? String : nil) ?? o["name"] as? String ?? "?"
	if let plain = (ja ? o["plain_ja"] : o["plain"]) as? String, !plain.isEmpty, plain != name {
		return "\(plain) — \(name)"
	}
	return name
}

func aboutText(_ o: [String: Any]) -> String? {
	(ja ? o["about_ja"] : o["about"]) as? String
}

func aboutSource(_ o: [String: Any]) -> String {
	switch o["about_from"] as? String {
	case "note":
		let n = o["note"] as? [String: Any] ?? [:]
		let when = Date(timeIntervalSince1970: TimeInterval(n["saved"] as? Int ?? 0))
		let f = DateFormatter()
		f.dateStyle = .short
		return T("(the answer of \(n["source"] as? String ?? "?") you saved, \(f.string(from: when)); not checked by WhiteGate)",
			"（\(n["source"] as? String ?? "?") の答えを \(f.string(from: when)) に保存したもの。WhiteGate では確かめていません）")
	case "none":
		return T("(try: whitegatectl ask \(o["name"] as? String ?? "PROGRAM"))", "（whitegatectl ask \(o["name"] as? String ?? "プログラム") で AI にたずねられます）")
	default:
		return ""
	}
}

func endpoint(_ host: String?, _ port: Int?) -> String {
	guard var h = host else { return "*" }
	if h.contains(":") { h = "[\(h)]" }
	return "\(h):\(port.map(String.init) ?? "*")"
}

// MARK: - Finding a program

/// Records and sockets of the program named: by its file name, its name, its
/// plain name or its record key, else any containing the word.
func matches(_ items: [[String: Any]], _ word: String) -> [[String: Any]] {
	let w = word.lowercased()
	func names(_ o: [String: Any]) -> [String] {
		["name", "name_ja", "plain", "plain_ja", "app", "bundle_id"].compactMap { (o[$0] as? String)?.lowercased() }
			+ [((o["exe"] as? String ?? "") as NSString).lastPathComponent.lowercased()]
	}
	let exact = items.filter { names($0).contains(w) }
	return exact.isEmpty ? items.filter { names($0).contains { $0.contains(w) } } : exact
}

/// The one program meant: its record key, a record or socket of it, and all of its.
func program(_ c: Client, _ word: String) throws -> (app: String, info: [String: Any], records: [[String: Any]], listening: [[String: Any]]) {
	let recs = try c.call("GetLog") as? [[String: Any]] ?? []
	let socks = try c.call("GetSockets") as? [[String: Any]] ?? []
	let found = matches(recs, word) + matches(socks, word)
	let apps = Set(found.compactMap { $0["app"] as? String })
	guard let app = apps.first, let info = found.first else {
		fail(T("no program called \"\(word)\" in the record", "「\(word)」というプログラムは記録にありません"))
	}
	if apps.count > 1 {
		fail(T("\"\(word)\" could be: ", "「\(word)」に当たるものが複数あります: ") + apps.sorted().joined(separator: ", "))
	}
	let listening = try (c.call("GetListeners") as? [[String: Any]] ?? []).filter { $0["app"] as? String == app }
	return (app, info, recs.filter { $0["app"] as? String == app }, listening)
}

// MARK: - Commands

let args = Array(CommandLine.arguments.dropFirst())
guard let command = args.first else {
	print(usage, terminator: "")
	exit(2)
}

do {
	let c = try Client(path: ProcessInfo.processInfo.environment["WHITEGATE_SOCKET"] ?? API.socketPath)
	switch command {
	case "status":
		let s = try c.call("GetStatus") as? [String: Any] ?? [:]
		let since = Date(timeIntervalSince1970: TimeInterval(s["since"] as? Int ?? 0))
		print(T("mode: records only (macOS light version: stops nothing)", "モード：記録だけ（macOS 軽量版：何も止めません）"))
		print(T("version", "版") + ": \(s["version"] ?? "?")  " + T("running since", "起動") + " \(since)")
		print(T("watching with", "通信の見張り") + ": \(s["collecting"] ?? "?")  " + T("open now", "いまの通信")
			+ ": \(s["flows"] ?? 0)  " + T("records", "記録") + ": \(s["records"] ?? 0)")

	case "apps":
		let recs = try c.call("GetLog") as? [[String: Any]] ?? []
		for place in ["internet", "lan", "local", "internal"] {
			let here = recs.filter { ($0["where"] as? String ?? "internet") == place }
			if here.isEmpty { continue }
			print("■ \(placeName(place))")
			let byApp = Dictionary(grouping: here) { $0["app"] as? String ?? "?" }
			for (_, rs) in byApp.sorted(by: { shownName($0.value[0]) < shownName($1.value[0]) }) {
				let o = rs[0]
				let kind = o["kind"] as? String == "system" ? T("system", "OS") : T("app", "アプリ")
				let places = rs.map { r -> String in
					let host = (r["host"] as? String) ?? (r["ip"] as? String ?? "?")
					let udp = r["proto"] as? String == "udp" ? "/udp" : ""
					return "\(r["dir"] as? String == "in" ? "←" : "→")\(endpoint(host, r["port"] as? Int))\(udp)"
				}
				print("  [\(kind)] \(shownName(o))  \(places.prefix(3).joined(separator: " "))\(places.count > 3 ? " … (\(places.count))" : "")")
				if let about = aboutText(o) { print("      \(about)") }
			}
		}

	case "about":
		guard args.count >= 2 else { fail(T("which program?", "どのプログラム？")) }
		let p = try program(c, args[1])
		let o = p.info
		print(shownName(o))
		if let exe = o["exe"] as? String { print("  " + T("program", "実行ファイル") + ": \(exe)") }
		if o["apple"] as? Bool == true {
			print("  " + T("signed by Apple (part of macOS)", "Apple の署名（macOS の一部）"))
		} else if let team = o["team"] as? String {
			print("  " + T("signed by Team ID", "署名：Team ID") + " \(team)")
		}
		if let about = aboutText(o) {
			print("")
			print("  \(about)")
			let src = aboutSource(o)
			if !src.isEmpty { print("  \(src)") }
		} else {
			print("")
			print("  " + T("No explanation yet: whitegatectl ask \(args[1])", "まだ説明がありません。whitegatectl ask \(args[1]) で AI にたずねられます。"))
		}
		if !p.records.isEmpty {
			print("")
			print(T("Connected to:", "通信先:"))
			for r in p.records {
				let host = (r["host"] as? String) ?? (r["ip"] as? String ?? "?")
				print("  \(r["dir"] as? String == "in" ? "←" : "→") \(endpoint(host, r["port"] as? Int))/\(r["proto"] ?? "?")  \(placeName(r["where"] as? String))  \(r["count"] ?? 0)" + T(" times", " 回"))
			}
		}
		if !p.listening.isEmpty {
			print("")
			print(T("Waiting for connections on:", "待ち受け:"))
			for s in p.listening {
				print("  \(endpoint(s["local"] as? String, s["lport"] as? Int))/\(s["proto"] ?? "?")  \(reachName(s["reach"] as? String))")
			}
		}

	case "ask":
		guard args.count >= 2 else { fail(T("which program?", "どのプログラム？")) }
		let service = args.count >= 3 ? args[2] : "Claude"
		let p = try program(c, args[1])
		let q = Ask.question(program: p.info, records: p.records, listening: p.listening, ja: ja)
		print(T("This goes to \(service). Check that it holds nothing you want to keep private:",
			"次の文を \(service) に送ります。知られたくない内容が含まれていないか確かめてください:"))
		print("")
		print(q)
		print("")
		print(T("Open \(service) in the browser with it? [y/N] ", "ブラウザで \(service) を開きますか？ [y/N] "), terminator: "")
		guard readLine()?.lowercased().hasPrefix("y") == true else { exit(0) }
		guard let url = Ask.url(service: service, question: q) else {
			fail(T("no such AI: \(service) (ChatGPT, Claude, Copilot, Gemini)", "その AI はありません: \(service)（ChatGPT、Claude、Copilot、Gemini）"))
		}
		NSPasteboard.general.clearContents()
		NSPasteboard.general.setString(q, forType: .string)
		NSWorkspace.shared.open(url)
		print(T("Opened (the question is also on the clipboard). To remember the answer, copy its last part (Name: … About: …) and run:",
			"開きました（質問はクリップボードにも入れました）。答えを覚えさせるには、最後の「名前：…」「説明：…」の部分をコピーして、次を実行します:"))
		print("  pbpaste | whitegatectl note \(args[1]) \(service)")

	case "note":
		guard args.count >= 2 else { fail(T("which program?", "どのプログラム？")) }
		let p = try program(c, args[1])
		let source = args.count >= 3 ? args[2] : T("me", "自分")
		if isatty(0) != 0 {
			print(T("Paste the answer, then press Ctrl-D:", "答えを貼り付けて、Ctrl-D を押してください:"))
		}
		let answer = String(decoding: FileHandle.standardInput.readDataToEndOfFile(), as: UTF8.self)
		let saved = try c.call("SetNote", [p.app, ["answer": answer, "source": source]]) as? [String: Any] ?? [:]
		print(T("Remembered for", "覚えました:") + " \(shownName(p.info))")
		if let plain = saved["plain"] as? String { print("  " + T("name", "名前") + ": \(plain)") }
		print("  " + T("about", "説明") + ": \(saved["about"] as? String ?? "")")

	case "forget-note":
		guard args.count >= 2 else { fail(T("which program?", "どのプログラム？")) }
		let p = try program(c, args[1])
		_ = try c.call("ForgetNote", [p.app])

	case "listening":
		let ls = try c.call("GetListeners") as? [[String: Any]] ?? []
		for role in ["service", "client"] {
			let here = ls.filter { ($0["role"] as? String ?? "service") == role }
			if here.isEmpty { continue }
			print(role == "service" ? T("■ Waiting for connections", "■ 接続を待っているサービス")
				: T("■ Apps' own ends of UDP conversations (not services)", "■ アプリの UDP の通信の自分側の口（サービスではない）"))
			for s in here.sorted(by: { ($0["lport"] as? Int ?? 0) < ($1["lport"] as? Int ?? 0) }) {
				print("  \(endpoint(s["local"] as? String, s["lport"] as? Int))/\(s["proto"] ?? "?")  \(shownName(s))  (\(reachName(s["reach"] as? String)))")
			}
		}

	case "sockets":
		let socks = try c.call("GetSockets") as? [[String: Any]] ?? []
		let byApp = Dictionary(grouping: socks) { "\($0["pid"] ?? 0)" }
		for (_, ss) in byApp.sorted(by: { ($0.value[0]["pid"] as? Int ?? 0) < ($1.value[0]["pid"] as? Int ?? 0) }) {
			let o = ss[0]
			print("\(o["pid"] ?? "?")  \(shownName(o))")
			if let about = aboutText(o) { print("      \(about)") }
			for s in ss {
				let local = endpoint(s["local"] as? String, s["lport"] as? Int)
				let remote = s["ip"] != nil ? " -> \(endpoint(s["ip"] as? String, s["port"] as? Int))" : ""
				let place = s["where"] != nil ? "  \(placeName(s["where"] as? String))" : ""
				print("    \(s["proto"] ?? "?") \(local)\(remote)  \(statusName(s))\(place)")
			}
		}

	case "log":
		printJSON(try c.call("GetLog"))
	case "now":
		printJSON(try c.call("GetConnections"))
	case "clear":
		_ = try c.call("ClearLog")
	default:
		print(usage, terminator: "")
		exit(2)
	}
} catch {
	fail("\(error)")
}
