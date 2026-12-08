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
	  traffic [1h|24h|7d|30d] [apps|hosts] [--all]
	                         how much each program (or other end) sent and received
	                         (--all: inside this Mac too)
	  log | now              the records / connections open now (JSON)
	  clear [DAYS]           forget the log, or what is older than DAYS (administrators)
	  inbound [on|off]       who may connect to the services here; manage it or not (administrators)
	  accept PROGRAM any|lan|none   who may connect to that service (administrators)
	  allow PROGRAM [TIME]   anyone, for a while (1h if no TIME; 30m, 2h) (administrators)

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
	  traffic [1h|24h|7d|30d] [apps|hosts] [--all]
	                         プログラム（または通信先）ごとの送受信の量
	                         （--all：この Mac の中の通信も含める）
	  log | now              記録 / いまの通信（JSON）
	  clear [日数]           記録を消す。日数を付けるとそれより前のものだけ（管理者）
	  inbound [on|off]       外からの受け付けの設定。管理する・しない（管理者）
	  accept プログラム any|lan|none  そのサービスを誰でも・LAN 内だけ・受け付けない（管理者）
	  allow プログラム [時間] しばらく誰でも受け付ける（省くと 1 時間。30m、2h など）（管理者）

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

/// The service meant, among those waiting and those with a rule: its record key.
func service(_ c: Client, _ word: String) throws -> String {
	// Services others could reach (as the daemon's rules see them), managed or not.
	let ls = (try c.call("GetListeners") as? [[String: Any]] ?? []).filter {
		$0["role"] as? String == "service" && ["any", "network", "vm"].contains($0["reach"] as? String ?? "")
	}
	var apps = Set(matches(ls, word).compactMap { $0["app"] as? String })
	if apps.isEmpty {
		let rules = (try c.call("GetInbound") as? [String: Any])?["services"] as? [String: Any] ?? [:]
		apps = Set(rules.keys.filter { $0 == word || ($0 as NSString).lastPathComponent == word })
	}
	guard let app = apps.first else {
		fail(T("no service called \"\(word)\" is waiting (whitegatectl listening)", "「\(word)」という待ち受け中のサービスはありません（whitegatectl listening）"))
	}
	if apps.count > 1 {
		fail(T("\"\(word)\" could be: ", "「\(word)」に当たるものが複数あります: ") + apps.sorted().joined(separator: ", "))
	}
	return app
}

/// "30m", "2h", "90" (minutes).
func minutes(_ s: String) -> Int? {
	if s.hasSuffix("h"), let n = Int(s.dropLast()) { return n * 60 }
	if s.hasSuffix("m"), let n = Int(s.dropLast()) { return n }
	return Int(s)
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
		let inb = try c.call("GetInbound") as? [String: Any] ?? [:]
		print(inb["on"] as? Bool == true
			? T("WhiteGate Lite: records, and manages who may connect to the services here (whitegatectl listening)",
				"WhiteGate Lite：記録と、外からの受け付けの管理（whitegatectl listening）")
			: T("WhiteGate Lite: records only (stops nothing)", "WhiteGate Lite：記録だけ（何も止めません）"))
		if inb["on"] as? Bool == true, let problem = inb["problem"] as? String {
			print(T("the rules cannot be put in place", "受け付けの規則を入れられません") + ": \(problem)")
		}
		print(T("version", "版") + ": \(s["version"] ?? "?")  " + T("running since", "起動") + " \(since)")
		print(T("watching with", "通信の見張り") + ": \(s["collecting"] ?? "?")  " + T("open now", "いまの通信")
			+ ": \(s["flows"] ?? 0)  " + T("records", "記録") + ": \(s["records"] ?? 0)")
		if s["only_yours"] as? Bool == true {
			print(T("not an administrator: only the programs you run are shown", "管理者ではないので、あなたが動かしているプログラムの通信だけを表示しています"))
		}
		let on = s["reading_names_on"] as? [String] ?? []
		print(T("names read on", "名前を読んでいる所") + ": " + (on.isEmpty ? T("nowhere (needs root)", "なし（root で動かす必要があります）") : on.joined(separator: ", "))
			+ "  " + T("names known", "覚えている名前") + ": \(s["names"] ?? 0)")
		let features = s["features"] as? [String] ?? []
		print(T("traffic kept", "通信量の記録") + ": " + (features.contains("traffic") ? T("yes", "あり") : T("no", "なし")))
		if let u = s["usage"] as? [String: Any], let cpu = u["cpu"] as? Double {
			print(T("whitegated's load", "whitegated の負荷") + String(format: ": CPU %.2f%%  ", cpu)
				+ T("memory", "メモリ") + " " + Words.bytes(u["memory"] as? Int ?? 0))
		}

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
				let accept = s["accept"].map { _ in "  → " + Words.accept(s["accept"] as? String, until: s["until"] as? Int) } ?? ""
				print("  \(endpoint(s["local"] as? String, s["lport"] as? Int))/\(s["proto"] ?? "?")  \(shownName(s))  (\(reachName(s["reach"] as? String)))\(accept)")
			}
		}
		print("")
		let inb = try c.call("GetInbound") as? [String: Any] ?? [:]
		if inb["on"] as? Bool == true {
			print(T("WhiteGate manages who may connect (→). Change it with whitegatectl accept / allow.",
				"外からの受け付けを WhiteGate が管理しています（→ のところ）。whitegatectl accept / allow で変えられます。"))
		} else {
			print(Words.reachNote(firewallOn: Words.firewallOn()))
			print(T("WhiteGate does not manage who may connect: sudo whitegatectl inbound on",
				"外からの受け付けは管理していません。管理するには: sudo whitegatectl inbound on"))
		}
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

	case "traffic":
		let words = args.dropFirst()
		let spans = ["1h": 3600, "24h": 86400, "7d": 7 * 86400, "30d": 30 * 86400]
		let span = words.first { spans[$0] != nil } ?? "1h"
		let byHost = words.contains("hosts")
		var q: [String: Any] = ["since": -spans[span]!, "by": byHost ? "remote" : "app", "top": 3]
		if !words.contains("--all") { q["where"] = ["internet", "lan", "vm", "unknown"] }
		let o = try c.call("GetTraffic", [q]) as? [String: Any] ?? [:]
		let rows = o["rows"] as? [[String: Any]] ?? []
		func amount(_ o: [String: Any]) -> String {
			"↓" + Words.bytes(o["rx"] as? Int ?? 0) + " ↑" + Words.bytes(o["tx"] as? Int ?? 0)
		}
		func share(_ part: [String: Any], of whole: [String: Any]) -> String {
			let all = (whole["rx"] as? Int ?? 0) + (whole["tx"] as? Int ?? 0)
			let n = (part["rx"] as? Int ?? 0) + (part["tx"] as? Int ?? 0)
			return all > 0 ? "\(n * 100 / all)%" : ""
		}
		func remoteName(_ r: [String: Any]) -> String {
			let name = r["remote"] as? String ?? ""
			if name.isEmpty { return T("(not told)", "（相手不明）") }
			if let h = r["host"] as? String, r["host_from"] as? String == "ptr" { return "\(name) (\(h)?)" }
			return name
		}
		print(T("the last \(span)", "直近 \(span)") + "  " + amount(o)
			+ (words.contains("--all") ? "" : "  " + T("(not counting inside this Mac: --all)", "（この Mac の中の通信は除く。--all で含める）")))
		// Columns as the terminal shows them: Japanese takes two places.
		func columns(_ s: String) -> Int { s.unicodeScalars.reduce(0) { $0 + ($1.value >= 0x1100 ? 2 : 1) } }
		func fit(_ s: String, _ w: Int) -> String {
			var out = ""
			for ch in s where columns(out + String(ch)) <= w { out.append(ch) }
			return out + String(repeating: " ", count: w - columns(out))
		}
		let width = min(28, rows.prefix(30).map { columns(byHost ? remoteName($0) : shownName($0)) }.max() ?? 0)
		for r in rows.prefix(30) {
			let padded = fit(byHost ? remoteName(r) : shownName(r), width)
			let parts = (r[byHost ? "apps" : "remotes"] as? [[String: Any]] ?? []).map {
				"\(byHost ? shownName($0) : remoteName($0)) \(share($0, of: r))"
			}
			let more = (r[byHost ? "app_count" : "remote_count"] as? Int ?? 0) - parts.count
			print("  \(padded)  \(amount(r))  " + parts.joined(separator: " · ") + (more > 0 ? T(" · \(more) more", " · 他 \(more)") : ""))
		}
		if rows.count > 30 { print(T("  … and \(rows.count - 30) more", "  …ほか \(rows.count - 30) 件")) }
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
	case "inbound":
		if args.count >= 2 {
			guard ["on", "off"].contains(args[1]) else { fail("inbound on|off") }
			_ = try c.call("SetInbound", [args[1] == "on"])
		}
		let inb = try c.call("GetInbound") as? [String: Any] ?? [:]
		if inb["on"] as? Bool == true {
			print(T("Managed: services waiting when this was turned on are open to the LAN; those that come later are refused until you choose.",
				"管理しています。管理を始めたときに待ち受けていたサービスは LAN 内だけ、後から現れたものは選ぶまで受け付けません。"))
			if let problem = inb["problem"] as? String { print(T("the rules cannot be put in place", "受け付けの規則を入れられません") + ": \(problem)") }
			let rules = inb["services"] as? [String: [String: Any]] ?? [:]
			for (app, r) in rules.sorted(by: { $0.key < $1.key }) {
				print("  \(Words.accept(r["accept"] as? String, until: r["until"] as? Int))\t\(app)")
			}
		} else {
			print(T("Not managed: nothing is refused (the choices made before are kept).",
				"管理していません。何も断りません（前に選んだ設定は覚えています）。"))
		}
	case "accept":
		guard args.count >= 3, Inbound.choices.contains(args[2]) else { fail("accept " + T("PROGRAM", "プログラム") + " any|lan|none") }
		let app = try service(c, args[1])
		_ = try c.call("SetAccept", [app, args[2]])
		print("\(app): \(Words.accept(args[2]))")
	case "allow":
		guard args.count >= 2 else { fail("allow " + T("PROGRAM [TIME]", "プログラム [時間]")) }
		guard let m = args.count >= 3 ? minutes(args[2]) : 60, m > 0 else { fail(T("TIME: 30m, 2h, …", "時間: 30m、2h など")) }
		let app = try service(c, args[1])
		let r = try c.call("SetAccept", [app, "any", m]) as? [String: Any] ?? [:]
		print("\(app): \(Words.accept("any", until: r["until"] as? Int))")
		if (try c.call("GetInbound") as? [String: Any])?["on"] as? Bool != true {
			print(T("(not managed now: it takes effect with whitegatectl inbound on)", "（今は管理していないので、whitegatectl inbound on で効きます）"))
		}
	default:
		print(usage, terminator: "")
		exit(2)
	}
} catch {
	fail("\(error)")
}
