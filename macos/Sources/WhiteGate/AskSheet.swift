// "Ask an AI": shows what will be sent, opens the AI in the browser, and
// takes the answer back for WhiteGate to remember (Note.parse).
import AppKit
import SwiftUI
import WGCore

struct AskSheet: View {
	@EnvironmentObject var model: Model
	@Environment(\.dismiss) private var dismiss
	let program: Program
	let listening: [[String: Any]]

	@State private var question = ""
	@State private var service = "Claude"
	@State private var answer = ""
	@State private var saving = false
	@State private var problem: String?

	var body: some View {
		VStack(alignment: .leading, spacing: 10) {
			Text(T("Ask an AI about \(Words.shown(program.info))", "\(Words.shown(program.info)) について AI に聞く"))
				.font(.headline)
			Text(T("This text will be sent to the service you choose. Check that it contains nothing you want to keep private.",
				"この文を、選んだサービスに送ります。知られたくない内容が含まれていないか確かめてください。"))
				.font(.callout).foregroundStyle(.secondary)
			TextEditor(text: $question)
				.font(.system(.callout, design: .monospaced))
				.frame(minHeight: 200)
				.border(Color.secondary.opacity(0.3))
			HStack {
				Picker(T("Ask:", "たずねる先："), selection: $service) {
					ForEach(Ask.services, id: \.name) { Text($0.name).tag($0.name) }
				}
				.frame(width: 240)
				Spacer()
				Button(T("Open in browser", "ブラウザで開く")) { open() }
					.keyboardShortcut(.defaultAction)
			}

			Divider().padding(.vertical, 4)

			Text(T("Then paste the answer's last part (Name: … About: …) here, and WhiteGate will remember it:",
				"答えの最後の「名前：…」「説明：…」の部分をここに貼り付けると、WhiteGate が覚えます："))
				.font(.callout)
			TextEditor(text: $answer)
				.frame(minHeight: 80)
				.border(Color.secondary.opacity(0.3))
			if let problem {
				Text(problem).font(.caption).foregroundStyle(.red)
			}
			HStack {
				Text(T("It is shown as \(service)'s answer, apart from WhiteGate's own explanations.",
					"\(service) の答えとして、WhiteGate 自身の説明とは分けて表示します。"))
					.font(.caption).foregroundStyle(.secondary)
				Spacer()
				Button(T("Close", "閉じる")) { dismiss() }
				Button(T("Remember", "覚える")) { remember() }
					.disabled(answer.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty || saving)
			}
		}
		.padding(16)
		.frame(width: 640)
		.onAppear {
			question = Ask.question(program: program.info, records: program.destinations.map(\.o),
				listening: listening, ja: isJapanese)
		}
	}

	func open() {
		NSPasteboard.general.clearContents()
		NSPasteboard.general.setString(question, forType: .string)
		if let url = Ask.url(service: service, question: question) {
			NSWorkspace.shared.open(url)
		}
	}

	func remember() {
		saving = true
		problem = nil
		model.saveNote(app: program.id, answer: answer, source: service) { error in
			saving = false
			if let error {
				problem = error
			} else {
				dismiss()
			}
		}
	}
}
