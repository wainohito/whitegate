// The Now and Waiting tabs: connections open now, and what waits for
// connections. Nothing is left out; each says what it is.
import SwiftUI
import WGCore

/// Opening a row's program: its details on double-click, or Ask an AI,
/// from the menu of the row (right click).
struct RowActions: ViewModifier {
	@EnvironmentObject var model: Model
	let rows: [Row]
	@Binding var shown: Program?
	@Binding var asking: Program?

	func body(content: Content) -> some View {
		content
			.contextMenu(forSelectionType: Row.ID.self) { ids in
				if let o = rows.first(where: { ids.contains($0.id) })?.o {
					Button(T("Show details", "詳しく見る")) { shown = model.program(for: o) }
					Button(T("Ask an AI…", "AI に聞く…")) { asking = model.program(for: o) }
				}
			} primaryAction: { ids in
				if let o = rows.first(where: { ids.contains($0.id) })?.o { shown = model.program(for: o) }
			}
			.sheet(item: $shown) { p in ProgramSheet(program: p) }
			.sheet(item: $asking) { p in AskSheet(program: p, listening: model.listening(of: p.id)) }
	}
}

/// A program's details (as in the Apps and macOS tabs), over another tab.
struct ProgramSheet: View {
	@EnvironmentObject var model: Model
	@Environment(\.dismiss) private var dismiss
	let program: Program

	var body: some View {
		VStack(spacing: 0) {
			ProgramDetail(program: model.programs.first { $0.id == program.id } ?? program)
			Divider()
			HStack {
				Spacer()
				Button(T("Close", "閉じる")) { dismiss() }
					.keyboardShortcut(.cancelAction)
			}
			.padding(10)
		}
		.frame(width: 780, height: 600)
	}
}

struct NowView: View {
	@EnvironmentObject var model: Model
	@State private var place = "all"
	@State private var selection: Set<Row.ID> = []
	@State private var shown: Program?
	@State private var asking: Program?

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
			Table(rows, selection: $selection) {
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
			.modifier(RowActions(rows: rows, shown: $shown, asking: $asking))
			Text(T("Double-click a row for what the program is; right-click to ask an AI.",
				"行をダブルクリックすると、プログラムの説明と通信先が開きます。右クリックで AI に聞けます。"))
				.font(.caption).foregroundStyle(.secondary)
		}
		.padding(10)
	}
}

struct ListeningView: View {
	@EnvironmentObject var model: Model
	@State private var firewallOn: Bool?
	@State private var services: Set<Row.ID> = []
	@State private var clients: Set<Row.ID> = []
	@State private var shown: Program?
	@State private var asking: Program?
	@State private var askingOn = false
	@State private var said: String?

	/// What others could connect to: not the T2 chip's link inside the Mac.
	func rows(_ role: String) -> [Row] {
		model.listeners.filter { ($0.o["role"] as? String ?? "service") == role && $0.o["reach"] as? String != "internal" }
			.sorted { ($0.o["lport"] as? Int ?? 0) < ($1.o["lport"] as? Int ?? 0) }
	}

	var internalCount: Int { model.listeners.filter { $0.o["reach"] as? String == "internal" }.count }

	var body: some View {
		VStack(alignment: .leading, spacing: 8) {
			managing
			Text(T("Services waiting for others to connect", "ほかから接続されるのを待っているサービス")).font(.headline)
			table(rows("service"), selection: $services)
			Text(T("Apps' own ends of UDP conversations (not services: they answer only those the app talks to)",
				"アプリの UDP の通信の自分側の口（サービスではありません。アプリが話している相手にだけ答えます）"))
				.font(.headline)
				.padding(.top, 6)
			table(rows("client"), selection: $clients)
				.frame(maxHeight: 180)
			VStack(alignment: .leading, spacing: 3) {
				if model.inboundOn {
					Text(T("0.0.0.0 and :: wait on all of this Mac's addresses. WhiteGate decides who may connect to them (Accepts); connections from this Mac itself always pass.",
						"0.0.0.0 と :: は、この Mac のすべてのアドレスで待つという意味です。誰が接続できるかは、WhiteGate が「受け付け」の欄のとおりに決めています。この Mac の中からの接続は、いつも通します。"))
				} else {
					Text(Words.reachNote(firewallOn: firewallOn))
				}
				if internalCount > 0 {
					Text(T("Left out: \(internalCount) waiting only for the T2 chip inside this Mac (whitegatectl sockets shows them).",
						"内部の T2 チップとの連絡用の待ち受け \(internalCount) 件は、外からは届かないので除いています（whitegatectl sockets で見られます）。"))
				}
				Text(T("Double-click a row for what the program is; right-click to ask an AI.",
					"行をダブルクリックすると、プログラムの説明が開きます。右クリックで AI に聞けます。"))
			}
			.font(.caption).foregroundStyle(.secondary)
			.fixedSize(horizontal: false, vertical: true)
		}
		.padding(10)
		.confirmationDialog(T("Manage who may connect?", "外からの受け付けを管理しますか？"), isPresented: $askingOn) {
			Button(T("Manage", "管理する")) {
				model.setInbound(on: true) { said = $0 }
			}
		} message: {
			Text(T("The services waiting now stay open to the LAN (AirPlay, AirDrop and the like keep working); those that start waiting later are refused until you choose. Connections from this Mac itself are never refused.",
				"いま待ち受けているサービスは、LAN 内からだけ受け付けます（AirPlay や AirDrop などはそのまま使えます）。これから待ち受けを始めるものは、選ぶまで受け付けません。この Mac の中からの接続は、いつも通します。"))
		}
		.onAppear {
			DispatchQueue.global().async {
				let on = Words.firewallOn()
				DispatchQueue.main.async { firewallOn = on }
			}
		}
	}

	/// Whether WhiteGate manages who may connect, and turning it on or off.
	var managing: some View {
		GroupBox {
			VStack(alignment: .leading, spacing: 4) {
				HStack {
					Image(systemName: model.inboundOn ? "lock.shield.fill" : "lock.open")
						.foregroundStyle(model.inboundOn ? .green : .secondary)
					Text(model.inboundOn
						? T("WhiteGate decides who may connect to the services below.", "下のサービスに誰が接続できるかを、WhiteGate が決めています。")
						: T("WhiteGate does not decide who may connect: it only shows them.", "外からの受け付けは管理していません（見せるだけです）。"))
					Spacer()
					Button(model.inboundOn ? T("Stop managing", "管理をやめる") : T("Manage…", "管理する…")) {
						if model.inboundOn {
							model.setInbound(on: false) { said = $0 }
						} else {
							askingOn = true
						}
					}
					.disabled(!model.admin || model.problem != nil)
				}
				if let p = model.inbound["problem"] as? String, model.inboundOn {
					Text(T("The rules cannot be put in place: ", "受け付けの規則を入れられません: ") + p).foregroundStyle(.red)
				}
				if !model.admin {
					Text(T("Only administrators can change it.", "変えられるのは管理者だけです。")).foregroundStyle(.orange)
				}
				if let said { Text(said).foregroundStyle(.red) }
			}
			.font(.callout)
			.padding(2)
		}
	}

	/// One row a program, its ports and addresses folded under it: who may
	/// connect is chosen per program (pf is given its ports, whichever they
	/// are now), so a row per port repeated the same choice.
	struct Group: Identifiable {
		let id: String
		let parent: Row
		let children: [Row]
	}

	func groups(_ rows: [Row]) -> [Group] {
		var order: [String] = []
		var byApp: [String: [Row]] = [:]
		for r in rows {
			let app = r.o["app"] as? String ?? r.id
			if byApp[app] == nil { order.append(app) }
			byApp[app, default: []].append(r)
		}
		let wide = ["internal": 0, "local": 0, "vm": 1, "any": 3]
		return order.map { app in
			let kids = byApp[app]!
			var o = kids[0].o
			var ports: [String] = []
			for k in kids {
				let port = k.o["lport"] as? Int ?? 0, proto = k.o["proto"] as? String ?? ""
				// The bare port: its use is in the rows under it, and the
				// Accepts column must stay in sight.
				let p = "\(port)/\(proto)"
				if !ports.contains(p) { ports.append(p) }
			}
			let widest = kids.max { (wide[$0.o["reach"] as? String ?? ""] ?? 2) < (wide[$1.o["reach"] as? String ?? ""] ?? 2) }!
			o["reach"] = widest.o["reach"]
			o["ports"] = ports.joined(separator: ", ")
			let accepts = kids.compactMap { $0.o["accept"] as? String }
			o["accept"] = accepts.first { $0 != "always" } ?? accepts.first
			o["until"] = kids.compactMap { $0.o["until"] as? Int }.first
			o["group"] = kids.count
			return Group(id: "app|" + app, parent: Row(id: "app|" + app, o: o), children: kids)
		}
	}

	func table(_ rows: [Row], selection: Binding<Set<Row.ID>>) -> some View {
		let gs = groups(rows)
		return Table(of: Row.self, selection: selection) {
			TableColumn(T("Program", "プログラム")) { r in
				if r.o["group"] != nil {
					HStack(spacing: 6) {
						Image(nsImage: model.icon(r.o["bundle"] as? String ?? r.o["exe"] as? String))
							.resizable().frame(width: 16, height: 16)
						Text(Words.shown(r.o)).lineLimit(1)
					}
					.help(Words.about(r.o) ?? "")
				}
			}
			.width(min: 160, ideal: 260)
			TableColumn(T("Port", "ポート")) { r in
				if let ports = r.o["ports"] as? String {
					Text(ports).lineLimit(1)
				} else {
					let port = r.o["lport"] as? Int ?? 0, proto = r.o["proto"] as? String ?? ""
					Text("\(port)/\(proto)" + (Words.portUse(port, proto).map { " \($0)" } ?? "")).foregroundStyle(.secondary)
				}
			}
			.width(min: 90, ideal: 220)
			TableColumn(T("Address", "アドレス")) { r in
				Text(r.o["group"] != nil ? "" : r.o["local"] as? String ?? "").foregroundStyle(.secondary)
			}
				.width(min: 90, ideal: 160)
			TableColumn(T("Who can connect", "接続できる相手")) { r in
				Text(Words.reach(r.o["reach"] as? String)).foregroundStyle(r.o["group"] != nil ? .primary : .secondary)
			}
				.width(min: 100, ideal: 160)
			TableColumn(T("Accepts", "受け付け")) { r in
				if r.o["group"] != nil { AcceptMenu(o: r.o) }
			}
				.width(min: 110, ideal: 150)
		} rows: {
			ForEach(gs) { g in
				DisclosureTableRow(g.parent) {
					ForEach(g.children) { c in TableRow(c) }
				}
			}
		}
		.modifier(RowActions(rows: gs.map(\.parent) + rows, shown: $shown, asking: $asking))
	}
}

/// Who may connect to one service: a menu, for administrators while managed.
struct AcceptMenu: View {
	// Not from the environment: a table's cell may be drawn again after its
	// row is gone (a service stopped), without it.
	private var model: Model { Model.shared }
	let o: [String: Any]

	var body: some View {
		let accept = o["accept"] as? String
		let app = o["app"] as? String ?? ""
		if accept == nil || accept == "always" {
			Text(accept == nil ? "—" : Words.accept(accept)).foregroundStyle(.secondary)
				.help(accept == nil ? T("Not managed (Manage… above), or reachable from this Mac only.", "管理していないか、この Mac の中からしか届かないものです。") : "")
		} else {
			Menu {
				ForEach(Inbound.choices, id: \.self) { a in
					Button(Words.accept(a)) { model.setAccept(app: app, accept: a) }
				}
				Divider()
				Button(T("Anyone, for an hour", "1 時間だけ誰でも")) { model.setAccept(app: app, accept: "any", minutes: 60) }
			} label: {
				Label(Words.accept(accept, until: o["until"] as? Int), systemImage: icon(accept))
			}
			.menuStyle(.borderlessButton)
			.fixedSize()
			.disabled(!model.admin)
		}
	}

	func icon(_ a: String?) -> String {
		switch a {
		case "any": return "globe"
		case "lan": return "house"
		default: return "nosign"
		}
	}
}
