// A little of SQLite (the one in macOS), for Traffic.
import Foundation
import SQLite3

public struct SQLiteError: Error, CustomStringConvertible {
	public var description: String
}

private let transient = unsafeBitCast(-1, to: sqlite3_destructor_type.self)

final class SQLite {
	private var db: OpaquePointer?

	/// path: a file, or ":memory:".
	init(path: String) throws {
		if sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, nil) != SQLITE_OK {
			let why = db.map { String(cString: sqlite3_errmsg($0)) } ?? "cannot open"
			sqlite3_close(db)
			db = nil
			throw SQLiteError(description: "\(path): \(why)")
		}
		sqlite3_busy_timeout(db, 2000)
	}

	deinit {
		sqlite3_close(db)
	}

	private func error() -> SQLiteError {
		SQLiteError(description: String(cString: sqlite3_errmsg(db)))
	}

	func exec(_ sql: String) throws {
		if sqlite3_exec(db, sql, nil, nil, nil) != SQLITE_OK { throw error() }
	}

	/// Runs the statement once for each row of values; with no rows, once.
	func run(_ sql: String, _ rows: [[Any?]] = [[]]) throws {
		let st = try prepare(sql)
		defer { sqlite3_finalize(st) }
		for values in rows {
			sqlite3_reset(st)
			sqlite3_clear_bindings(st)
			try bind(st, values)
			let r = sqlite3_step(st)
			if r != SQLITE_DONE && r != SQLITE_ROW { throw error() }
		}
	}

	/// The rows the query gives, each as its columns' values (Int, Double, String or nil).
	func query(_ sql: String, _ values: [Any?] = []) throws -> [[Any?]] {
		let st = try prepare(sql)
		defer { sqlite3_finalize(st) }
		try bind(st, values)
		var rows: [[Any?]] = []
		while true {
			let r = sqlite3_step(st)
			if r == SQLITE_DONE { break }
			guard r == SQLITE_ROW else { throw error() }
			var row: [Any?] = []
			for i in 0..<sqlite3_column_count(st) {
				switch sqlite3_column_type(st, i) {
				case SQLITE_INTEGER: row.append(Int(sqlite3_column_int64(st, i)))
				case SQLITE_FLOAT: row.append(sqlite3_column_double(st, i))
				case SQLITE_TEXT: row.append(String(cString: sqlite3_column_text(st, i)))
				default: row.append(nil)
				}
			}
			rows.append(row)
		}
		return rows
	}

	func transaction(_ f: () throws -> Void) throws {
		try exec("BEGIN IMMEDIATE")
		do {
			try f()
			try exec("COMMIT")
		} catch {
			try? exec("ROLLBACK")
			throw error
		}
	}

	private func prepare(_ sql: String) throws -> OpaquePointer? {
		var st: OpaquePointer?
		if sqlite3_prepare_v2(db, sql, -1, &st, nil) != SQLITE_OK { throw error() }
		return st
	}

	private func bind(_ st: OpaquePointer?, _ values: [Any?]) throws {
		for (i, v) in values.enumerated() {
			let n = Int32(i + 1)
			let r: Int32
			switch v {
			case nil: r = sqlite3_bind_null(st, n)
			case let x as Int: r = sqlite3_bind_int64(st, n, Int64(x))
			case let x as UInt64: r = sqlite3_bind_int64(st, n, Int64(clamping: x))
			case let x as Bool: r = sqlite3_bind_int64(st, n, x ? 1 : 0)
			case let x as Double: r = sqlite3_bind_double(st, n, x)
			case let x as String: r = sqlite3_bind_text(st, n, x, -1, transient)
			default: throw SQLiteError(description: "cannot bind \(type(of: v as Any))")
			}
			if r != SQLITE_OK { throw error() }
		}
	}
}
