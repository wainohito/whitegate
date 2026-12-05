// The Now and Waiting tabs: connections open now, and what waits for
// connections. Nothing is left out; each says what it is.
import SwiftUI
import WGCore

struct NowView: View {
	@EnvironmentObject var model: Model
	@State private var place = "all"

	var rows: [Row] {
		model.connections
			.filter { place == "all" || ($0.o["where"] as? String) == place }
			.sorted { Words.shown($0.o).localizedStandardCompare(Words.shown($1.o)) == .orderedAscending }
	}

	var body: some View {
		VStack(alignment: .leading, spacing: 8) {
			Picker(T("Place", "場所"), selection: $place) {
				Text(T("All", "すべて")).tag("all")
				ForEach(Words.places, id: \.self) { Text(Words.place($0)).tag($0) }
			}
			.pickerStyle(.segmented)
			.frame(maxWidth: 640)
			Table(rows) {
				TableColumn(T("Program", "プログラム")) { r in
					HStack(spacing: 6) {
						Image(nsImage: model.icon(r.o["bundle"] as? String ?? r.o["exe"] as? String))
							.resizable().frame(width: 16, height: 16)
						Text(Words.shown(r.o)).lineLimit(1)
					}
					.help(Words.about(r.o) ?? "")
				}
				.width(min: 160, ideal: 260)
				TableColumn(T("Place", "場所")) { r in Text(Words.place(r.o["where"] as? String)) }
					.width(min: 90, ideal: 120)
				TableColumn(T("Other end", "相手")) { r in
					Text((r.o["dir"] as? String == "in" ? "← " : "→ ") + Words.endpoint(Words.peer(r.o), r.o["port"] as? Int))
						.textSelection(.enabled)
						.help(r.o["ip"] as? String ?? "")
				}
				.width(min: 160, ideal: 280)
				TableColumn(T("Use", "用途")) { r in
					Text(Words.portUse(r.o["port"] as? Int ?? 0, r.o["proto"] as? String ?? "") ?? (r.o["proto"] as? String ?? ""))
				}
				.width(min: 80, ideal: 140)
				TableColumn(T("State", "状態")) { r in
					Text(r.o["state"] as? String == "connecting" ? T("connecting", "接続中") : T("open", "通信中"))
				}
				.width(min: 60, ideal: 70)
				TableColumn(T("In / out", "受信 / 送信")) { r in
					Text("\(Words.bytes(r.o["rx"] as? Int ?? 0)) / \(Words.bytes(r.o["tx"] as? Int ?? 0))")
				}
				.width(min: 100, ideal: 140)
			}
		}
		.padding(10)
	}
}

struct ListeningView: View {
	@EnvironmentObject var model: Model
	@State private var firewallOn: Bool?

	/// What others could connect to: not the T2 chip's link inside the Mac.
	func rows(_ role: String) -> [Row] {
		model.listeners.filter { ($0.o["role"] as? String ?? "service") == role && $0.o["reach"] as? String != "internal" }
			.sorted { ($0.o["lport"] as? Int ?? 0) < ($1.o["lport"] as? Int ?? 0) }
	}

	var internalCount: Int { model.listeners.filter { $0.o["reach"] as? String == "internal" }.count }

	var body: some View {
		VStack(alignment: .leading, spacing: 8) {
			Text(T("Services waiting for others to connect", "ほかから接続されるのを待っているサービス")).font(.headline)
			table(rows("service"))
			Text(T("Apps' own ends of UDP conversations (not services: they answer only those the app talks to)",
				"アプリの UDP の通信の自分側の口（サービスではありません。アプリが話している相手にだけ答えます）"))
				.font(.headline)
				.padding(.top, 6)
			table(rows("client"))
				.frame(maxHeight: 180)
			VStack(alignment: .leading, spacing: 3) {
				Text(Words.reachNote(firewallOn: firewallOn))
				if internalCount > 0 {
					Text(T("Left out: \(internalCount) waiting only for the T2 chip inside this Mac (whitegatectl sockets shows them).",
						"内部の T2 チップとの連絡用の待ち受け \(internalCount) 件は、外からは届かないので除いています（whitegatectl sockets で見られます）。"))
				}
				Text(T("Accepting or refusing them comes in a later version.", "受け付けるかどうかの設定は、後の版で加えます。"))
			}
			.font(.caption).foregroundStyle(.secondary)
			.fixedSize(horizontal: false, vertical: true)
		}
		.padding(10)
		.onAppear {
			DispatchQueue.global().async {
				let on = Words.firewallOn()
				DispatchQueue.main.async { firewallOn = on }
			}
		}
	}

	func table(_ rows: [Row]) -> some View {
		Table(rows) {
			TableColumn(T("Program", "プログラム")) { r in
				HStack(spacing: 6) {
					Image(nsImage: model.icon(r.o["bundle"] as? String ?? r.o["exe"] as? String))
						.resizable().frame(width: 16, height: 16)
					Text(Words.shown(r.o)).lineLimit(1)
				}
				.help(Words.about(r.o) ?? "")
			}
			.width(min: 160, ideal: 280)
			TableColumn(T("Port", "ポート")) { r in
				let port = r.o["lport"] as? Int ?? 0, proto = r.o["proto"] as? String ?? ""
				Text("\(port)/\(proto)" + (Words.portUse(port, proto).map { " \($0)" } ?? ""))
			}
			.width(min: 90, ideal: 200)
			TableColumn(T("Address", "アドレス")) { r in Text(r.o["local"] as? String ?? "") }
				.width(min: 90, ideal: 160)
			TableColumn(T("Who can connect", "接続できる相手")) { r in Text(Words.reach(r.o["reach"] as? String)) }
				.width(min: 100, ideal: 160)
		}
	}
}
