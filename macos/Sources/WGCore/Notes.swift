// What the person has had explained about a program (from "Ask an AI"),
// kept so the list can show it next time. Saved apart from the built-in
// explanations (Programs.swift), and always shown as someone's answer.
import Foundation

public struct Note: Sendable {
	public var plain: String?  // a plain name for it, if the answer gave one
	public var about: String
	public var source: String  // where the answer came from: "Claude", "ChatGPT", "me"…
	public var saved: Int      // when, in seconds since 1970

	public init(plain: String?, about: String, source: String, saved: Int = Int(Date().timeIntervalSince1970)) {
		self.plain = plain
		self.about = about
		self.source = source
		self.saved = saved
	}

	public func json() -> [String: Any] {
		var o: [String: Any] = ["about": about, "source": source, "saved": saved]
		o["plain"] = plain
		return o
	}

	public init?(json o: [String: Any]) {
		guard let about = o["about"] as? String else { return nil }
		self.about = about
		plain = o["plain"] as? String
		source = o["source"] as? String ?? "?"
		saved = o["saved"] as? Int ?? 0
	}

	/// Reads an answer given in the form the question asks for:
	///   名前：…  /  Name: …
	///   説明：…  /  About: …
	/// Anything else is taken whole as the explanation.
	public static func parse(_ text: String, source: String) -> Note? {
		let lines = text.split(whereSeparator: \.isNewline).map { $0.trimmingCharacters(in: .whitespaces) }
		var plain: String?
		var about: [String] = []
		var inAbout = false
		func value(_ line: String, _ labels: [String]) -> String? {
			for l in labels {
				for sep in ["：", ":"] where line.hasPrefix(l + sep) {
					return String(line.dropFirst(l.count + sep.count)).trimmingCharacters(in: .whitespaces)
				}
			}
			return nil
		}
		for line in lines {
			if let v = value(line, ["名前", "Name"]) {
				plain = v.isEmpty ? nil : v
				inAbout = false
			} else if let v = value(line, ["説明", "About"]) {
				about = v.isEmpty ? [] : [v]
				inAbout = true
			} else if inAbout, !line.isEmpty {
				about.append(line)
			}
		}
		let joined = about.joined(separator: " ")
		if !joined.isEmpty { return Note(plain: plain, about: joined, source: source) }
		let whole = text.trimmingCharacters(in: .whitespacesAndNewlines)
		return whole.isEmpty ? nil : Note(plain: plain, about: whole, source: source)
	}
}

public final class Notes {
	public private(set) var notes: [String: Note] = [:] // by the program's record key ("app")
	private let path: String?

	public init(path: String?) {
		self.path = path
		guard let path, let data = FileManager.default.contents(atPath: path),
			let o = try? JSONSerialization.jsonObject(with: data) as? [String: [String: Any]] else { return }
		for (k, v) in o {
			if let n = Note(json: v) { notes[k] = n }
		}
	}

	public func set(_ app: String, _ note: Note?) throws {
		notes[app] = note
		guard let path else { return }
		let data = try JSONSerialization.data(withJSONObject: notes.mapValues { $0.json() }, options: [.prettyPrinted, .sortedKeys])
		try FileManager.default.createDirectory(atPath: (path as NSString).deletingLastPathComponent,
			withIntermediateDirectories: true)
		try data.write(to: URL(fileURLWithPath: path), options: .atomic)
	}
}
