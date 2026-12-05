// WhiteGate Lite, the light version for macOS, the window: what programs
// connected where, what is open now, what waits for connections
// (docs/macos-lite.md). It reads from whitegated, and asks it to change things.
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
	/// The tab last open, kept for next time (open … --args -tab listening also chooses it).
	@AppStorage("tab") private var tab = "apps"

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
			// open … --args -focus com.apple.weather: that program, as a notification would.
			if let app = UserDefaults.standard.string(forKey: "focus"), model.focus == nil {
				model.focus = (app, UserDefaults.standard.string(forKey: "focusKind") ?? "app")
			}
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
				Image(systemName: model.inboundOn ? "lock.shield.fill" : "eye.circle.fill")
					.foregroundStyle(model.inboundOn ? .green : .blue).font(.title2)
				VStack(alignment: .leading, spacing: 2) {
					if model.inboundOn {
						Text(T("Recording, and deciding who may connect from outside", "記録と、外からの受け付けの管理")).bold()
						Text(T("It notes which program connects where, and lets others reach only the services you allow. Outgoing connections are not stopped.",
							"どのプログラムがどこと通信したかを記録し、外からは許可したサービスにだけ接続させます。外への通信は止めません。"))
							.font(.caption).foregroundStyle(.secondary)
					} else {
						Text(T("Recording only", "記録だけ")).bold()
						Text(T("This version notes which program connects where. It stops nothing.",
							"この版は、どのプログラムがどこと通信したかを記録します。何も止めません。"))
							.font(.caption).foregroundStyle(.secondary)
					}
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
