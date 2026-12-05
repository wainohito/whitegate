// WhiteGate Lite, the light version for macOS, the window: what programs
// connected where, what is open now, what waits for connections
// (docs/macos-lite.md, L1). It reads from whitegated; it stops nothing.
import SwiftUI
import WGCore

@main
struct WhiteGateApp: App {
	@StateObject private var model = Model()

	var body: some Scene {
		Window("WhiteGate Lite", id: "main") {
			ContentView()
				.environmentObject(model)
				.frame(minWidth: 860, minHeight: 520)
		}
		.defaultSize(width: 1040, height: 680)
	}
}

struct ContentView: View {
	@EnvironmentObject var model: Model
	@State private var tab = "apps"
	private let timer = Timer.publish(every: 3, on: .main, in: .common).autoconnect()

	var body: some View {
		VStack(spacing: 0) {
			StatusBar()
			Divider()
			TabView(selection: $tab) {
				ProgramsView(kind: "app").tabItem { Text(T("Apps", "アプリ")) }.tag("apps")
				ProgramsView(kind: "system").tabItem { Text(T("macOS", "OS（システム）")) }.tag("system")
				NowView().tabItem { Text(T("Now", "いまの通信")) }.tag("now")
				ListeningView().tabItem { Text(T("Waiting for connections", "外からの受け付け")) }.tag("listening")
			}
			.padding(.top, 8)
		}
		.onAppear { model.refresh() }
		.onReceive(timer) { _ in model.refresh() }
	}
}

/// The mode, and whether whitegated is there at all.
struct StatusBar: View {
	@EnvironmentObject var model: Model
	@State private var clearing: Int?? = nil // days, or nil for all, while asking
	@State private var cleared: String?

	var body: some View {
		HStack(spacing: 10) {
			if let problem = model.problem {
				Image(systemName: "exclamationmark.triangle.fill").foregroundStyle(.orange)
				VStack(alignment: .leading, spacing: 2) {
					Text(T("WhiteGate's service isn't running.", "WhiteGate のサービスが動いていません。")).bold()
					Text(T("Install it: cd macos && make && sudo make install", "入れるには：cd macos && make && sudo make install"))
						.font(.caption).foregroundStyle(.secondary)
					Text(problem).font(.caption2).foregroundStyle(.tertiary).lineLimit(1)
				}
			} else {
				Image(systemName: "eye.circle.fill").foregroundStyle(.blue).font(.title2)
				VStack(alignment: .leading, spacing: 2) {
					Text(T("Recording only", "記録だけ")).bold()
					Text(T("This version notes which program connects where. It stops nothing.",
						"この版は、どのプログラムがどこと通信したかを記録します。何も止めません。"))
						.font(.caption).foregroundStyle(.secondary)
					if model.status["only_yours"] as? Bool == true {
						Text(T("You are not an administrator: only the programs you run are shown, not macOS's nor other people's.",
							"管理者ではないので、あなたが動かしているプログラムの通信だけを表示しています（OS やほかの人の分は出ません）。"))
							.font(.caption).foregroundStyle(.orange)
					}
				}
			}
			Spacer()
			if model.problem == nil {
				VStack(alignment: .trailing, spacing: 4) {
					Text(T("\(model.programs.count) programs · \(model.connections.count) open now",
						"プログラム \(model.programs.count) 件・いまの通信 \(model.connections.count) 件"))
						.font(.caption).foregroundStyle(.secondary)
					if let cleared {
						Text(cleared).font(.caption).foregroundStyle(.secondary)
					}
				}
				Menu(T("Clear the log", "記録を消す")) {
					Button(T("Older than a day", "1 日より前のもの")) { clearing = .some(1) }
					Button(T("Older than a week", "1 週間より前のもの")) { clearing = .some(7) }
					Button(T("Older than 30 days", "30 日より前のもの")) { clearing = .some(30) }
					Divider()
					Button(T("All of it", "すべて")) { clearing = .some(nil) }
				}
				.fixedSize()
				.disabled(model.status["only_yours"] as? Bool == true)
				.help(model.status["only_yours"] as? Bool == true
					? T("Only administrators can clear the log.", "記録を消せるのは管理者だけです。") : "")
			}
		}
		.confirmationDialog(clearQuestion, isPresented: Binding(get: { clearing != nil }, set: { if !$0 { clearing = nil } })) {
			Button(T("Clear", "消す"), role: .destructive) {
				if case .some(let days) = clearing {
					model.clearLog(days: days) { cleared = $0 }
				}
				clearing = nil
			}
		} message: {
			Text(T("The records are gone for good. Connections from now on are recorded as before.",
				"消した記録は元に戻せません。これからの通信は、今までどおり記録します。"))
		}
		.padding(.horizontal, 14)
		.padding(.vertical, 10)
	}

	var clearQuestion: String {
		switch clearing {
		case .some(.some(let d)) where d == 1: return T("Clear what was last seen more than a day ago?", "1 日より前に最後に通信した記録を消しますか？")
		case .some(.some(let d)): return T("Clear what was last seen more than \(d) days ago?", "\(d) 日より前に最後に通信した記録を消しますか？")
		default: return T("Clear the whole log?", "記録をすべて消しますか？")
		}
	}
}
