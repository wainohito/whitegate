// What WhiteGate says, in the person's language (Japanese or English), and
// plain words for the technical things it shows: shared by the app and
// whitegatectl. The words follow the Linux version's (ui/words.cpp).
import Foundation

public let isJapanese = Locale.preferredLanguages.first?.hasPrefix("ja") ?? false

public func T(_ en: String, _ ja: String) -> String { isJapanese ? ja : en }

public enum Words {
	/// The places, in the order the screens show them.
	public static let places = ["internet", "lan", "vm", "local", "internal"]

	/// Where the other end is (Addr.place).
	public static func place(_ p: String?) -> String {
		switch p {
		case "internal": return T("Inside this Mac (the T2 chip)", "Mac の内部の部品（T2 チップ）")
		case "local": return T("This Mac", "この Mac の中")
		case "vm": return T("Virtual machines on this Mac", "この Mac の仮想マシン")
		case "lan": return T("Local network", "LAN")
		default: return T("Internet", "インターネット")
		}
	}

	/// Who can reach a listening socket (Listener.reach).
	public static func reach(_ r: String?) -> String {
		switch r {
		case "internal": return T("only the T2 chip inside", "内部の T2 チップだけ")
		case "local": return T("only this Mac", "この Mac の中だけ")
		case "vm": return T("only virtual machines on this Mac", "この Mac の仮想マシンからだけ")
		case "any": return T("every network (all of this Mac's addresses)", "どのネットワークからも（この Mac のすべてのアドレス）")
		default: return T("the network of that address", "そのアドレスのネットワークから")
		}
	}

	/// What "every network" means, and what else decides whether others get through.
	/// Who may connect to a service (Inbound): "any", "lan", "none", or
	/// "always" (DHCP's, never refused); until: "any" ends then.
	public static func accept(_ a: String?, until: Int? = nil) -> String {
		switch a {
		case "any":
			if let until {
				let t = DateFormatter.localizedString(from: Date(timeIntervalSince1970: TimeInterval(until)), dateStyle: .none, timeStyle: .short)
				return T("anyone, until \(t)", "誰でも（\(t) まで）")
			}
			return T("anyone", "誰でも")
		case "lan": return T("the LAN only", "LAN 内だけ")
		case "none": return T("no one", "受け付けない")
		case "always": return T("always (DHCP: the network's addresses)", "常に（DHCP：ネットワークのアドレス配り）")
		default: return T("not managed", "管理していない")
		}
	}

	public static func reachNote(firewallOn: Bool?) -> String {
		let fw: String
		switch firewallOn {
		case true?: fw = T("The macOS firewall is on: it may refuse some of them.", "macOS のファイアウォールはオンです。ここで一部を断っている場合があります。")
		case false?: fw = T("The macOS firewall is off: devices on the same network can reach those waiting on every network.",
			"macOS のファイアウォールはオフです。「どのネットワークからも」のものには、同じ LAN の機器から接続できます。")
		default: fw = ""
		}
		return T("0.0.0.0 and :: mean all of this Mac's addresses. Whether they can be reached from the Internet depends on your router. ",
			"0.0.0.0 と :: は、この Mac のすべてのアドレスで待つという意味です。インターネットから届くかどうかは、ルーターの設定によります。") + fw
	}

	/// Whether the macOS firewall (the Application Firewall) is on; nil if it can't be told.
	public static func firewallOn() -> Bool? {
		let p = Process()
		p.executableURL = URL(fileURLWithPath: "/usr/libexec/ApplicationFirewall/socketfilterfw")
		p.arguments = ["--getglobalstate"]
		let out = Pipe()
		p.standardOutput = out
		p.standardError = FileHandle.nullDevice
		guard (try? p.run()) != nil else { return nil }
		p.waitUntilExit()
		let s = String(decoding: out.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
		if s.contains("State = 0") { return false }
		if s.contains("State = 1") || s.contains("State = 2") { return true }
		return nil
	}

	/// What a socket is doing (SocketInfo.status).
	public static func status(_ o: [String: Any]) -> String {
		switch o["status"] as? String {
		case "listening": return T("waiting for connections", "接続を待っている")
		case "connected": return T("connected", "通信中")
		case "unbound": return T("no port yet (used for settings, or not used yet)", "ポートなし（設定の問い合わせ用か、まだ使っていない）")
		case "open":
			return Sockets.ephemeral.contains(o["lport"] as? Int ?? 0)
				? T("its own end of a conversation", "アプリの通信の自分側の口")
				: T("waiting for messages", "受け取りを待っている")
		default: return (o["state"] as? String ?? "").lowercased()
		}
	}

	/// "Web pages (encrypted)" for 443/tcp and so on; nil if not known.
	public static func portUse(_ port: Int, _ proto: String) -> String? {
		switch port {
		case 443: return proto == "tcp" ? T("Web pages (encrypted)", "Web ページ（暗号化）") : T("Fast web (QUIC)", "Web ページ（QUIC）")
		case 80: return T("Web pages", "Web ページ")
		case 53: return T("Name lookup", "名前の問い合わせ")
		case 123: return T("Setting the clock", "時刻合わせ")
		case 22: return T("Remote login (SSH)", "リモートログイン（SSH）")
		case 25, 465, 587, 993, 995, 143, 110: return T("Mail", "メール")
		case 5353, 1900, 3702: return T("Finding devices nearby", "近くの機器を探す")
		case 67, 68, 546, 547: return T("Getting a network address", "ネットワークの設定を受け取る")
		case 631, 9100, 515: return T("Printing", "印刷")
		case 445, 139, 548, 2049: return T("File sharing", "ファイル共有")
		case 5900, 3389: return T("Screen sharing", "画面共有")
		case 5223: return T("Apple notifications", "Apple の通知")
		case 137, 138: return T("Windows file sharing names", "Windows のファイル共有の名前")
		default: return nil
		}
	}

	/// The program's own name, in the person's language where the app has one.
	public static func name(_ o: [String: Any]) -> String {
		(isJapanese ? o["name_ja"] as? String : nil) ?? o["name"] as? String ?? "?"
	}

	/// The plain name of a macOS program (or the one saved from an AI), if any.
	public static func plain(_ o: [String: Any]) -> String? {
		guard let p = (isJapanese ? o["plain_ja"] : o["plain"]) as? String, !p.isEmpty, p != name(o) else { return nil }
		return p
	}

	/// "Plain name — program", or the name alone.
	public static func shown(_ o: [String: Any]) -> String {
		plain(o).map { "\($0) — \(name(o))" } ?? name(o)
	}

	public static func about(_ o: [String: Any]) -> String? {
		(isJapanese ? o["about_ja"] : o["about"]) as? String
	}

	/// Where the explanation came from, when it isn't WhiteGate's own.
	public static func aboutSource(_ o: [String: Any]) -> String? {
		switch o["about_from"] as? String {
		case "note":
			let n = o["note"] as? [String: Any] ?? [:]
			let source = n["source"] as? String ?? "?"
			return T("The answer of \(source) you saved \(when(n["saved"] as? Int ?? 0)). WhiteGate hasn't checked it.",
				"\(source) の答えを \(when(n["saved"] as? Int ?? 0)) に保存したもの。WhiteGate では確かめていません。")
		default:
			return nil
		}
	}

	/// The other end: what it is if known, else its host name, else its address.
	public static func peer(_ o: [String: Any]) -> String {
		if let k = o["known"] as? String, let t = known(k, port: o["port"] as? Int ?? 0) { return t }
		if let h = o["host"] as? String, !h.isEmpty {
			return o["host_from"] as? String == "ptr" ? h + T(" (reverse lookup)", "（逆引き）") : h
		}
		return o["ip"] as? String ?? "?"
	}

	/// The other ends that are named without a host name (Known).
	public static func known(_ id: String, port: Int) -> String? {
		let encrypted = port == 443 || port == 853 ? T(" (encrypted DNS)", "（暗号化 DNS）") : ""
		switch id {
		case "dns-network": return T("This network's DNS server", "このネットワークの DNS サーバー")
		case "dns-google": return "Google Public DNS" + encrypted
		case "dns-cloudflare": return "Cloudflare DNS (1.1.1.1)" + encrypted
		case "dns-quad9": return "Quad9 DNS" + encrypted
		case "dns-opendns": return "OpenDNS" + encrypted
		case "dns-adguard": return "AdGuard DNS" + encrypted
		case "apple-relay": return T("Apple's privacy relay (where it goes is hidden)", "Apple のプライバシー中継（行き先は隠されています）")
		default: return nil
		}
	}

	/// host:port, IPv6 in brackets.
	public static func endpoint(_ host: String?, _ port: Int?) -> String {
		guard var h = host else { return "*" }
		if h.contains(":") { h = "[\(h)]" }
		return "\(h):\(port.map(String.init) ?? "*")"
	}

	/// "Today 14:03", "Yesterday 09:12", "11/27 08:00".
	public static func when(_ secs: Int) -> String {
		guard secs > 0 else { return "" }
		let d = Date(timeIntervalSince1970: TimeInterval(secs))
		let cal = Calendar.current
		let hm = DateFormatter()
		hm.dateFormat = "HH:mm"
		if cal.isDateInToday(d) { return T("Today", "今日") + " " + hm.string(from: d) }
		if cal.isDateInYesterday(d) { return T("Yesterday", "昨日") + " " + hm.string(from: d) }
		let md = DateFormatter()
		md.dateFormat = "MM/dd HH:mm"
		return md.string(from: d)
	}

	/// "1.2 MB" for bytes.
	public static func bytes(_ n: Int) -> String {
		ByteCountFormatter.string(fromByteCount: Int64(n), countStyle: .file)
	}
}
