// WhiteGate Lite, the light version for macOS, the window: what programs
// connected where, what is open now, what waits for connections
// (docs/macos-lite.md, L1). It reads from whitegated; it stops nothing.
import SwiftUI
import WGCore

@main
struct WhiteGateApp: App {
	// Not a @StateObject: the App would then be built again each time the
	// model changes (every 3 seconds), and with it the menu bar, losing the
	// items macOS adds to the Window menu. Only the views watch the model.
	private let model = Model.shared
	@NSApplicationDelegateAdaptor(AppDelegate.self) private var delegate

	var body: some Scene {
		Window("WhiteGate Lite", id: "main") {
			ContentView()
				.environmentObject(model)
				.frame(minWidth: 860, minHeight: 520)
		}
		.defaultSize(width: 1040, height: 680)

		Settings {
			SettingsView()
				.environmentObject(model)
		}

		MenuBarExtra {
			MenuBarMenu()
				.environmentObject(model)
		} label: {
			MenuBarLabel(model: model)
		}
	}
}

struct ContentView: View {
	@EnvironmentObject var model: Model
	@State private var tab = "apps"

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
		.onChange(of: model.focus?.app) { _, app in
			guard app != nil, let kind = model.focus?.kind else { return }
			if kind == "listening" {
				tab = "listening"
				model.focus = nil // that tab shows them all
			} else {
				tab = kind == "app" ? "apps" : "system"
			}
		}
		// While the window is open: everything, every 3 seconds, and in the
		// Dock. Closed: only the state, for the menu bar, and not in the Dock.
		.onAppear {
			model.windowOpen = true
			model.refresh()
			NSApp.setActivationPolicy(.regular)
		}
		.onDisappear {
			model.windowOpen = false
			NSApp.setActivationPolicy(.accessory)
		}
	}
}

/// The mode, and whether whitegated is there at all.
struct StatusBar: View {
	@EnvironmentObject var model: Model
	@State private var failure: String?

	var body: some View {
		HStack(spacing: 10) {
			if model.problem != nil {
				Image(systemName: "exclamationmark.triangle.fill").foregroundStyle(.orange)
				VStack(alignment: .leading, spacing: 2) {
					switch model.service {
					case "missing":
						Text(T("WhiteGate Lite's service isn't installed.", "WhiteGate Lite のサービスが入っていません。")).bold()
						Text(T("Install it: cd macos && make && sudo make install", "入れるには：cd macos && make && sudo make install"))
							.font(.caption).foregroundStyle(.secondary)
					case "stopped":
						Text(T("The service is off: nothing is recorded.", "サービスを止めています。今は何も記録していません。")).bold()
						Text(T("Start it here, or in Settings.", "ここか、設定で動かせます。"))
							.font(.caption).foregroundStyle(.secondary)
					default:
						Text(T("Cannot reach the service.", "サービスとやりとりできません。")).bold()
						Text(model.problem ?? "").font(.caption2).foregroundStyle(.tertiary).lineLimit(1)
					}
					if let failure {
						Text(failure).font(.caption).foregroundStyle(.red).lineLimit(2)
					}
				}
				if model.service == "stopped" {
					Button(T("Start…", "動かす…")) {
						model.setService(on: true) { failure = $0 }
					}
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
				Text(T("\(model.programs.count) programs · \(model.connections.count) open now",
					"プログラム \(model.programs.count) 件・いまの通信 \(model.connections.count) 件"))
					.font(.caption).foregroundStyle(.secondary)
			}
			SettingsLink {
				Image(systemName: "gearshape")
			}
			.help(T("Settings", "設定"))
		}
		.padding(.horizontal, 14)
		.padding(.vertical, 10)
	}
}
