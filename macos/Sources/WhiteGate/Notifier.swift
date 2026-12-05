// Notifications: a program connected for the first time (GetNews).
// The programs it told of are kept here, per person: clearing the log
// doesn't bring them again.
import AppKit
import UserNotifications
import WGCore

@MainActor
final class Notifier: NSObject, UNUserNotificationCenterDelegate {
	static let shared = Notifier()
	static let appsKey = "notifyApps"     // tell of new apps (on at first)
	static let systemKey = "notifySystem" // and of macOS's programs (off at first)

	private let defaults = UserDefaults.standard

	func setUp() {
		defaults.register(defaults: [Self.appsKey: true, Self.systemKey: false])
		UNUserNotificationCenter.current().delegate = self
		if defaults.bool(forKey: Self.appsKey) { askPermission() }
	}

	func askPermission() {
		UNUserNotificationCenter.current().requestAuthorization(options: [.alert, .sound]) { _, _ in }
	}

	/// The number to ask GetNews for news after: what was seen last, if
	/// from the same run of whitegated (since: when it started).
	func after(since: Int) -> Int {
		defaults.integer(forKey: "newsSince") == since ? defaults.integer(forKey: "newsSeq") : 0
	}

	func receive(_ r: [String: Any]) {
		guard let since = r["since"] as? Int, let seq = r["seq"] as? Int else { return }
		// The first time ever: what is there now is known, not news.
		let firstTime = defaults.integer(forKey: "newsSince") == 0
		defaults.set(since, forKey: "newsSince")
		defaults.set(seq, forKey: "newsSeq")
		var told = Set(defaults.stringArray(forKey: "notified") ?? [])
		let items = r["news"] as? [[String: Any]] ?? []
		let system = defaults.bool(forKey: Self.systemKey)
		var fresh: [[String: Any]] = []
		for o in items where o["refused"] as? Bool == true {
			// A service that started waiting and is refused: told always (also
			// macOS's), each time a program is new to the rules.
			guard !firstTime, defaults.bool(forKey: Self.appsKey) else { continue }
			let c = UNMutableNotificationContent()
			let name = Words.plain(o) ?? Words.name(o)
			let port = "\(o["lport"] as? Int ?? 0)/\(o["proto"] as? String ?? "")"
			c.title = T("\(name) waits for connections: refused", "\(name) が外からの接続を待っています（受け付けていません）")
			c.body = T("Port \(port). To let others connect, choose in “Waiting for connections”.",
				"ポート \(port)。ほかの機器から使うときは、「外からの受け付け」で選んでください。")
			c.userInfo = ["app": o["app"] as? String ?? "", "kind": "listening"]
			post(c, id: "refused-\(o["app"] as? String ?? "")")
		}
		for o in items where o["refused"] as? Bool != true {
			guard let app = o["app"] as? String, !told.contains(app) else { continue }
			told.insert(app)
			if o["kind"] as? String == "app" || system { fresh.append(o) }
		}
		defaults.set(Array(told), forKey: "notified")
		guard !firstTime, defaults.bool(forKey: Self.appsKey), !fresh.isEmpty else { return }

		let content = UNMutableNotificationContent()
		if fresh.count > 3 {
			content.title = T("\(fresh.count) programs connected for the first time", "\(fresh.count) 個のプログラムがはじめて通信しました")
			content.body = fresh.prefix(5).map { Words.plain($0) ?? Words.name($0) }.joined(separator: "、")
			post(content, id: "new-many-\(seq)")
			return
		}
		for o in fresh {
			let c = UNMutableNotificationContent()
			c.title = T("\(Words.plain(o) ?? Words.name(o)) connected for the first time",
				"\(Words.plain(o) ?? Words.name(o)) がはじめて通信しました")
			c.body = T("To: \(Words.peer(o)) (\(Words.place(o["where"] as? String)))",
				"相手：\(Words.peer(o))（\(Words.place(o["where"] as? String))）")
			c.userInfo = ["app": o["app"] as? String ?? "", "kind": o["kind"] as? String ?? ""]
			post(c, id: "new-\(o["app"] as? String ?? "")")
		}
	}

	private func post(_ c: UNMutableNotificationContent, id: String) {
		UNUserNotificationCenter.current().add(UNNotificationRequest(identifier: id, content: c, trigger: nil))
	}

	/// Shown also while WhiteGate Lite is in front.
	nonisolated func userNotificationCenter(_ center: UNUserNotificationCenter, willPresent n: UNNotification,
		withCompletionHandler done: @escaping (UNNotificationPresentationOptions) -> Void) {
		done([.banner, .list])
	}

	/// Clicked: the window, with that program.
	nonisolated func userNotificationCenter(_ center: UNUserNotificationCenter, didReceive response: UNNotificationResponse,
		withCompletionHandler done: @escaping () -> Void) {
		let info = response.notification.request.content.userInfo
		let app = info["app"] as? String
		let kind = info["kind"] as? String
		DispatchQueue.main.async {
			MainActor.assumeIsolated {
				let m = Model.shared
				if let app, !app.isEmpty { m.focus = (app, kind ?? "app") }
				m.openMain?()
				NSApp.activate(ignoringOtherApps: true)
			}
			done()
		}
	}
}
