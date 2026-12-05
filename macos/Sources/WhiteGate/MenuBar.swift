// The menu bar: WhiteGate's shield, and a menu with what it does now.
import AppKit
import ServiceManagement
import SwiftUI
import WGCore

struct MenuBarLabel: View {
	@ObservedObject var model: Model
	@Environment(\.openWindow) private var openWindow

	var body: some View {
		Image(nsImage: Mark.menuBar(on: model.problem == nil))
			.onAppear { model.openMain = { openWindow(id: "main") } }
	}
}

struct MenuBarMenu: View {
	@EnvironmentObject var model: Model
	@Environment(\.openWindow) private var openWindow

	var body: some View {
		if model.problem == nil {
			Text(model.inboundOn ? T("Recording; deciding who may connect from outside", "記録中・外からの受け付けを管理中")
				: T("Recording (stops nothing)", "記録中（何も止めません）"))
			Text(T("\(model.status["flows"] as? Int ?? 0) connections open now", "いまの通信 \(model.status["flows"] as? Int ?? 0) 件"))
		} else if model.service == "stopped" {
			Text(T("The service is off: nothing is recorded", "サービスを止めています（記録していません）"))
		} else if model.service == "missing" {
			Text(T("The service isn't installed", "サービスが入っていません"))
		} else {
			Text(T("Cannot reach the service", "サービスとやりとりできません"))
		}
		Divider()
		Button(T("Open WhiteGate Lite", "WhiteGate Lite を開く")) {
			openWindow(id: "main")
			NSApp.activate(ignoringOtherApps: true)
		}
		SettingsLink {
			Text(T("Settings…", "設定…"))
		}
		.keyboardShortcut(",")
		Divider()
		Button(T("Quit WhiteGate Lite", "WhiteGate Lite を終了")) { NSApp.terminate(nil) }
			.keyboardShortcut("q")
	}
}

/// Started at login (System Settings > General > Login Items), it stays in
/// the menu bar without opening its window.
final class AppDelegate: NSObject, NSApplicationDelegate {
	func applicationDidFinishLaunching(_ note: Notification) {
		MainActor.assumeIsolated { Notifier.shared.setUp() }
		let event = NSAppleEventManager.shared().currentAppleEvent
		let atLogin = event?.eventID == kAEOpenApplication &&
			event?.paramDescriptor(forKeyword: keyAEPropData)?.enumCodeValue == keyAELaunchedAsLogInItem
		if atLogin {
			DispatchQueue.main.async {
				for w in NSApp.windows where w.identifier?.rawValue.hasPrefix("main") == true { w.close() }
				NSApp.setActivationPolicy(.accessory)
			}
		}
	}

	/// Closing the window leaves it in the menu bar.
	func applicationShouldTerminateAfterLastWindowClosed(_ app: NSApplication) -> Bool { false }
}

enum LoginItem {
	static var on: Bool { SMAppService.mainApp.status == .enabled }

	/// Returns what went wrong, if anything.
	static func set(_ on: Bool) -> String? {
		do {
			if on { try SMAppService.mainApp.register() } else { try SMAppService.mainApp.unregister() }
			return nil
		} catch {
			return "\(error.localizedDescription)"
		}
	}
}
