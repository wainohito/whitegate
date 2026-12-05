// The Apps and macOS tabs: programs on the left, the one chosen on the right
// with what it is and where it connected.
import SwiftUI
import WGCore

struct ProgramsView: View {
	@EnvironmentObject var model: Model
	let kind: String // "app" or "system" (with the unknown ones)
	@State private var selection: String?
	@State private var search = ""

	var programs: [Program] {
		model.programs.filter { p in
			(kind == "app" ? p.kind == "app" : p.kind != "app") &&
				(search.isEmpty || Words.shown(p.info).localizedCaseInsensitiveContains(search) ||
					p.id.localizedCaseInsensitiveContains(search))
		}
	}

	var body: some View {
		HSplitView {
			VStack(spacing: 0) {
				TextField(T("Search", "検索"), text: $search)
					.textFieldStyle(.roundedBorder)
					.padding(8)
				List(programs, selection: $selection) { p in
					ProgramRow(program: p).tag(p.id)
				}
				.listStyle(.inset)
			}
			.frame(minWidth: 300, idealWidth: 360, maxWidth: 480)

			Group {
				if let id = selection, let p = model.programs.first(where: { $0.id == id }) {
					ProgramDetail(program: p)
				} else {
					Text(kind == "app" ? T("Choose an app.", "アプリを選んでください。")
						: T("Choose a program of macOS.", "OS のプログラムを選んでください。"))
						.foregroundStyle(.secondary)
						.frame(maxWidth: .infinity, maxHeight: .infinity)
				}
			}
			.frame(minWidth: 420, maxWidth: .infinity, maxHeight: .infinity)
		}
		.onAppear(perform: showFocus)
		.onChange(of: model.focus?.app) { _, _ in showFocus() }
		.onChange(of: model.programs.count) { _, _ in showFocus() }
	}

	/// The program a notification was about, once it is in the list.
	func showFocus() {
		guard let f = model.focus, programs.contains(where: { $0.id == f.app }) else { return }
		search = ""
		selection = f.app
		model.focus = nil
	}
}

struct ProgramRow: View {
	@EnvironmentObject var model: Model
	let program: Program

	var body: some View {
		HStack(spacing: 8) {
			Image(nsImage: model.icon(program.iconPath))
				.resizable()
				.frame(width: 28, height: 28)
			VStack(alignment: .leading, spacing: 2) {
				Text(Words.plain(program.info) ?? Words.name(program.info)).lineLimit(1)
				Text(Words.plain(program.info) != nil ? Words.name(program.info) : placesSummary)
					.font(.caption).foregroundStyle(.secondary).lineLimit(1)
			}
			Spacer()
			Text(Words.when(program.last)).font(.caption).foregroundStyle(.secondary)
		}
		.padding(.vertical, 2)
	}

	var placesSummary: String {
		Words.places.compactMap { p in
			program.places[p].map { "\(Words.place(p)) \($0)" }
		}.joined(separator: "・")
	}
}

struct ProgramDetail: View {
	@EnvironmentObject var model: Model
	let program: Program
	@State private var asking = false

	var info: [String: Any] { program.info }

	var body: some View {
		VStack(alignment: .leading, spacing: 12) {
			HStack(alignment: .top, spacing: 12) {
				Image(nsImage: model.icon(program.iconPath))
					.resizable()
					.frame(width: 48, height: 48)
				VStack(alignment: .leading, spacing: 4) {
					Text(Words.plain(info) ?? Words.name(info)).font(.title2).bold()
					if Words.plain(info) != nil {
						Text(Words.name(info)).foregroundStyle(.secondary)
					}
					Text(signature).font(.caption).foregroundStyle(.secondary)
				}
				Spacer()
				Button(T("Ask an AI…", "AI に聞く…")) { asking = true }
			}

			GroupBox {
				VStack(alignment: .leading, spacing: 6) {
					if let about = Words.about(info), info["about_from"] as? String != "none" {
						Text(about).fixedSize(horizontal: false, vertical: true)
						if let src = Words.aboutSource(info) {
							HStack {
								Image(systemName: "sparkles").foregroundStyle(.secondary)
								Text(src).font(.caption).foregroundStyle(.secondary)
								Spacer()
								Button(T("Forget", "消す")) { model.forgetNote(app: program.id) }
									.buttonStyle(.link).font(.caption)
							}
						}
					} else {
						Text(info["apple"] as? Bool == true
							? T("Part of macOS, signed by Apple. There is no explanation of it here yet.",
								"macOS の一部です（Apple の署名あり）。ここにはまだ説明がありません。")
							: T("There is no explanation of it here yet.", "ここにはまだ説明がありません。"))
						Text(T("\"Ask an AI…\" asks what it is; you can then have WhiteGate remember the answer.",
							"「AI に聞く…」でたずねて、その答えを WhiteGate に覚えさせられます。"))
							.font(.caption).foregroundStyle(.secondary)
					}
				}
				.frame(maxWidth: .infinity, alignment: .leading)
				.padding(4)
			}

			VStack(alignment: .leading, spacing: 3) {
				if let exe = info["exe"] as? String { detail(T("Program", "実行ファイル"), exe) }
				if let via = info["via"] as? String { detail(T("Connected through", "実際に通信したもの"), via) }
				if let uid = info["uid"] as? Int {
					detail(T("Runs as", "動かしているユーザー"), uid < 500 ? T("the system", "システム") + " (uid \(uid))"
						: T("a person who logged in", "ログインしているユーザー"))
				}
			}

			Text(T("Where it connected", "通信先")).font(.headline)
			Table(program.destinations) {
				TableColumn(T("Place", "場所")) { d in Text(Words.place(d.place)) }
					.width(min: 90, ideal: 120)
				TableColumn(T("Other end", "相手")) { d in
					Text((d.incoming ? "← " : "→ ") + Words.peer(d.o)).textSelection(.enabled)
						.help(d.o["ip"] as? String ?? "")
				}
				.width(min: 160, ideal: 260)
				TableColumn(T("Port", "ポート")) { d in
					Text("\(d.port)/\(d.proto)" + (Words.portUse(d.port, d.proto).map { " \($0)" } ?? ""))
				}
				.width(min: 90, ideal: 170)
				TableColumn(T("Times", "回数")) { d in Text("\(d.count)") }
					.width(min: 40, ideal: 50)
				TableColumn(T("Last", "最後")) { d in Text(Words.when(d.last)) }
					.width(min: 80, ideal: 100)
			}
		}
		.padding(14)
		.sheet(isPresented: $asking) {
			AskSheet(program: program, listening: model.listening(of: program.id))
		}
	}

	var signature: String {
		if info["apple"] as? Bool == true { return T("Signed by Apple (part of macOS)", "Apple の署名（macOS の一部）") }
		if let team = info["team"] as? String {
			if let dev = info["developer"] as? String {
				return T("Signed by \(dev) (Team ID \(team))", "署名：\(dev)（Team ID \(team)）")
			}
			return T("Signed by Team ID \(team)", "署名：Team ID \(team)")
		}
		return T("Not signed by a known developer", "開発元の分かる署名なし")
	}

	func detail(_ label: String, _ value: String) -> some View {
		HStack(alignment: .firstTextBaseline) {
			Text(label).foregroundStyle(.secondary).frame(width: 130, alignment: .leading)
			Text(value).textSelection(.enabled).lineLimit(2)
		}
		.font(.callout)
	}
}
