// whitegatectl for macOS: asks whitegated (as cli/whitegatectl.c does on
// Linux), and says what macOS's programs are. Japanese when the person's
// language is, else English.
import AppKit
import Foundation
import WGCore

let ja = isJapanese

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
	  clear [DAYS]           forget the log, or what is older than DAYS (administrators)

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
	  clear [日数]           記録を消す。日数を付けるとそれより前のものだけ（管理者）

	""")

func fail(_ s: String) -> Never {
	FileHandle.standardError.write("whitegatectl: \(s)\n".data(using: .utf8)!)
	exit(1)
}

func printJSON(_ v: Any) {
	let data = (try? JSONSerialization.data(withJSONObject: v, options: [.prettyPrinted, .sortedKeys, .fragmentsAllowed])) ?? Data()
	print(String(decoding: data, as: UTF8.self))
}

// MARK: - Words (Words.swift, shared with the app)

func placeName(_ p: String?) -> String { Words.place(p) }
func reachName(_ r: String?) -> String { Words.reach(r) }
func statusName(_ o: [String: Any]) -> String { Words.status(o) }
func shownName(_ o: [String: Any]) -> String { Words.shown(o) }
func aboutText(_ o: [String: Any]) -> String? { Words.about(o) }
func endpoint(_ host: String?, _ port: Int?) -> String { Words.endpoint(host, port) }

func aboutSource(_ o: [String: Any]) -> String {
	if o["about_from"] as? String == "none" {
		return T("(try: whitegatectl ask \(o["name"] as? String ?? "PROGRAM"))", "（whitegatectl ask \(o["name"] as? String ?? "プログラム") で AI にたずねられます）")
	}
	return Words.aboutSource(o).map { "(\($0))" } ?? ""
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
		print(T("WhiteGate Lite: records only (stops nothing)", "WhiteGate Lite：記録だけ（何も止めません）"))
		print(T("version", "版") + ": \(s["version"] ?? "?")  " + T("running since", "起動") + " \(since)")
		print(T("watching with", "通信の見張り") + ": \(s["collecting"] ?? "?")  " + T("open now", "いまの通信")
			+ ": \(s["flows"] ?? 0)  " + T("records", "記録") + ": \(s["records"] ?? 0)")
		if s["only_yours"] as? Bool == true {
			print(T("not an administrator: only the programs you run are shown", "管理者ではないので、あなたが動かしているプログラムの通信だけを表示しています"))
		}
		let on = s["reading_names_on"] as? [String] ?? []
		print(T("names read on", "名前を読んでいる所") + ": " + (on.isEmpty ? T("nowhere (needs root)", "なし（root で動かす必要があります）") : on.joined(separator: ", "))
			+ "  " + T("names known", "覚えている名前") + ": \(s["names"] ?? 0)")

	case "apps":
		let recs = try c.call("GetLog") as? [[String: Any]] ?? []
		for place in Words.places {
			let here = recs.filter { ($0["where"] as? String ?? "internet") == place }
			if here.isEmpty { continue }
			print("■ \(placeName(place))")
			let byApp = Dictionary(grouping: here) { $0["app"] as? String ?? "?" }
			for (_, rs) in byApp.sorted(by: { shownName($0.value[0]) < shownName($1.value[0]) }) {
				let o = rs[0]
				let kind = o["kind"] as? String == "system" ? T("system", "OS") : T("app", "アプリ")
				let places = rs.map { r -> String in
					let host = Words.peer(r)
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
				let host = Words.peer(r)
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
		let all = try c.call("GetListeners") as? [[String: Any]] ?? []
		let ls = all.filter { $0["reach"] as? String != "internal" }
		for role in ["service", "client"] {
			let here = ls.filter { ($0["role"] as? String ?? "service") == role }
			if here.isEmpty { continue }
			print(role == "service" ? T("■ Waiting for connections", "■ 接続を待っているサービス")
				: T("■ Apps' own ends of UDP conversations (not services)", "■ アプリの UDP の通信の自分側の口（サービスではない）"))
			for s in here.sorted(by: { ($0["lport"] as? Int ?? 0) < ($1["lport"] as? Int ?? 0) }) {
				print("  \(endpoint(s["local"] as? String, s["lport"] as? Int))/\(s["proto"] ?? "?")  \(shownName(s))  (\(reachName(s["reach"] as? String)))")
			}
		}
		print("")
		print(Words.reachNote(firewallOn: Words.firewallOn()))
		let inside = all.count - ls.count
		if inside > 0 {
			print(T("Left out: \(inside) waiting only for the T2 chip inside this Mac (whitegatectl sockets shows them).",
				"内部の T2 チップとの連絡用の待ち受け \(inside) 件は、外からは届かないので除いています（whitegatectl sockets で見られます）。"))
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
		var args: [Any] = []
		if let d = CommandLine.arguments.dropFirst(2).first {
			guard let days = Int(d), days > 0 else { fail(T("clear DAYS: a number of days", "clear 日数：日数を数字で")) }
			args = [Int(Date().timeIntervalSince1970) - days * 86400]
		}
		let n = try c.call("ClearLog", args) as? Int ?? 0
		print(T("forgot \(n) records", "記録を \(n) 件消しました"))
	default:
		print(usage, terminator: "")
		exit(2)
	}
} catch {
	fail("\(error)")
}
