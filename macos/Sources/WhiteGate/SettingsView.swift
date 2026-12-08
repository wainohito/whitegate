// Settings: turning the service on and off, and clearing the log.
import SwiftUI
import WGCore

struct SettingsView: View {
	@EnvironmentObject var model: Model
	@State private var days = 7       // 0: all of it
	@State private var askingClear = false
	@State private var serviceSaid: String?
	@State private var clearSaid: String?
	@State private var working = false
	@State private var atLogin = LoginItem.on
	@State private var loginSaid: String?
	@State private var askingRemove = false
	@State private var keepLog = false
	@State private var removeSaid: String?
	@AppStorage(Notifier.appsKey) private var notifyApps = true
	@AppStorage(Notifier.systemKey) private var notifySystem = false

	var running: Bool { model.service == "running" }
	var admin: Bool { model.status["only_yours"] as? Bool != true }

	var body: some View {
		Form {
			Section(T("Service", "サービス")) {
				HStack {
					Image(systemName: running ? "circle.fill" : "circle")
						.foregroundStyle(running ? .green : .secondary)
					Text(serviceText)
					Spacer()
					if model.service != "missing" {
						Button(running ? T("Stop…", "止める…") : T("Start…", "動かす…")) {
							working = true
							serviceSaid = nil
							model.setService(on: !running) { failure in
								working = false
								serviceSaid = failure
							}
						}
						.disabled(working)
					}
				}
				Text(T("The service (whitegated) records which program connects where. Stopped, it records nothing, and stays stopped after the Mac restarts. Starting or stopping it asks for an administrator's password.",
					"サービス（whitegated）が、どのプログラムがどこと通信したかを記録しています。止めると何も記録しません。Mac を再起動しても止めたままです。動かすにも止めるにも、管理者のパスワードが要ります。"))
					.font(.caption).foregroundStyle(.secondary)
					.fixedSize(horizontal: false, vertical: true)
				if let serviceSaid {
					Text(serviceSaid).font(.caption).foregroundStyle(.red)
				}
			}

			Section(T("Menu bar", "メニューバー")) {
				Toggle(T("Open at login, in the menu bar", "ログイン時に開いて、メニューバーに置く"), isOn: $atLogin)
					.onChange(of: atLogin) { _, on in
						guard on != LoginItem.on else { return }
						loginSaid = LoginItem.set(on)
						atLogin = LoginItem.on
					}
				Text(T("The window can be closed: WhiteGate Lite stays in the menu bar. Quit it from its menu there.",
					"ウインドウを閉じても、メニューバーに残ります。終了するときは、メニューバーのメニューから選びます。"))
					.font(.caption).foregroundStyle(.secondary)
					.fixedSize(horizontal: false, vertical: true)
				if let loginSaid {
					Text(loginSaid).font(.caption).foregroundStyle(.red)
				}
			}

			Section(T("Notifications", "通知")) {
				Toggle(T("Tell me when an app connects for the first time", "新しいアプリがはじめて通信したら知らせる"), isOn: $notifyApps)
					.onChange(of: notifyApps) { _, on in if on { Notifier.shared.askPermission() } }
				Toggle(T("Also macOS's programs", "OS のプログラムも知らせる"), isOn: $notifySystem)
					.disabled(!notifyApps)
				Text(T("Each program is told of once. How they look is set in System Settings > Notifications.",
					"知らせるのはプログラムごとに一度だけです。表示のしかたは、システム設定の「通知」で変えられます。"))
					.font(.caption).foregroundStyle(.secondary)
					.fixedSize(horizontal: false, vertical: true)
			}

			Section(T("Remove", "取り除く")) {
				Toggle(T("Keep the log, notes and rules", "記録・覚えた説明・受け付けの設定は残す"), isOn: $keepLog)
				HStack(alignment: .firstTextBaseline) {
					Text(FileManager.default.fileExists(atPath: "/Applications/Olaireky.app")
						? T("Removes the app. The service (whitegated) stays: Olaireky uses it.",
							"アプリを取り除きます。サービス（whitegated）は Olaireky が使っているので残します。")
						: T("Stops the service, takes its rules away, and removes the app and the command.",
							"サービスを止め、受け付けの規則を外し、アプリとコマンドを取り除きます。"))
						.font(.caption).foregroundStyle(.secondary)
						.fixedSize(horizontal: false, vertical: true)
					Spacer()
					Button(T("Remove WhiteGate Lite…", "WhiteGate Lite を取り除く…")) { askingRemove = true }
						.disabled(!FileManager.default.fileExists(atPath: Model.uninstaller))
				}
				if let removeSaid { Text(removeSaid).font(.caption).foregroundStyle(.red) }
			}
			.confirmationDialog(T("Remove WhiteGate Lite?", "WhiteGate Lite を取り除きますか？"), isPresented: $askingRemove) {
				Button(T("Remove", "取り除く"), role: .destructive) {
					model.uninstall(keepLog: keepLog) { removeSaid = $0 }
				}
			} message: {
				Text(keepLog ? T("The log stays in /Library/Application Support/WhiteGate.", "記録は /Library/Application Support/WhiteGate に残ります。")
					: T("The log is removed too, for good.", "記録も消えて、元に戻せません。"))
			}

			Section(T("Log", "記録")) {
				Picker(T("What to clear", "消す範囲"), selection: $days) {
					Text(T("Older than a day", "1 日より前のもの")).tag(1)
					Text(T("Older than a week", "1 週間より前のもの")).tag(7)
					Text(T("Older than 30 days", "30 日より前のもの")).tag(30)
					Divider()
					Text(T("All of it", "すべて")).tag(0)
				}
				HStack(alignment: .firstTextBaseline) {
					Text(T("By when each was last seen: what still connects stays.",
						"最後に通信した日時で選びます。今も通信している相手の記録は残ります。"))
						.font(.caption).foregroundStyle(.secondary)
						.fixedSize(horizontal: false, vertical: true)
					Spacer()
					Button(T("Clear…", "消す…")) { askingClear = true }
						.disabled(!running || model.problem != nil || !admin)
				}
				if !admin {
					Text(T("Only administrators can clear the log.", "記録を消せるのは管理者だけです。"))
						.font(.caption).foregroundStyle(.orange)
				}
				if let clearSaid {
					Text(clearSaid).font(.caption).foregroundStyle(.secondary)
				}
			}
		}
		.formStyle(.grouped)
		.frame(width: 560, height: 640)
		.onAppear { model.checkService() }
		.confirmationDialog(clearQuestion, isPresented: $askingClear) {
			Button(T("Clear", "消す"), role: .destructive) {
				model.clearLog(days: days == 0 ? nil : days) { clearSaid = $0 }
			}
		} message: {
			Text(T("The records are gone for good. Connections from now on are recorded as before.",
				"消した記録は元に戻せません。これからの通信は、今までどおり記録します。"))
		}
	}

	var serviceText: String {
		switch model.service {
		case "running": return T("Running: recording", "動いています（記録中）")
		case "missing": return T("Not installed (cd macos && sudo make install)", "入っていません（cd macos && sudo make install）")
		default: return T("Stopped: not recording", "止めています（記録していません）")
		}
	}

	var clearQuestion: String {
		switch days {
		case 0: return T("Clear the whole log?", "記録をすべて消しますか？")
		case 1: return T("Clear what was last seen more than a day ago?", "1 日より前に最後に通信した記録を消しますか？")
		default: return T("Clear what was last seen more than \(days) days ago?", "\(days) 日より前に最後に通信した記録を消しますか？")
		}
	}
}
