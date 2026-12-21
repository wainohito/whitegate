/* How much each program sent and received, and to where, over time: kept in
 * SQLite (traffic.sqlite) for the screens (Olaireky, and WhiteGate later).
 * The same tables and answers as the macOS version (macos/Sources/WGCore/
 * Traffic.swift), so one screen reads both.
 *
 * Bytes are what TCP and UDP carried, as far as the kernel's connection
 * tracking tells (conntrack.c): its counts less an IP and TCP/UDP header for
 * each packet.
 *
 * Three tables of the same columns, one row per time slot, program (and the
 * user running it), protocol, direction, other end and port:
 *   minutes  60 s slots, kept 2 days
 *   hours    3600 s slots, kept 90 days
 *   days     local days, kept 730 days
 * The other end ("remote") is the name the program asked for where known
 * (DNS), else the address. */
#include "wg.h"

#include <sqlite3.h>
#include <string.h>
#include <time.h>

#define SCHEMA 1
#define KEEP_MINUTES (2 * 86400)
#define KEEP_HOURS (90 * 86400)
#define KEEP_DAYS (730 * 86400)

typedef struct {
	gint64 t;
	char *app;
	gint64 uid;
	char *proto, *dir, *remote;
	int port;
	char *ip, *host, *host_from, *place;
	gint64 rx, tx, flows;
} Sum;

static sqlite3 *db;
static GHashTable *pending;  /* key -> Sum */
static GHashTable *programs; /* "app|uid" -> WgProc (the latest seen) */
static gint64 last_prune;

static void sum_free(gpointer p) {
	Sum *s = p;
	g_free(s->app); g_free(s->proto); g_free(s->dir); g_free(s->remote);
	g_free(s->ip); g_free(s->host); g_free(s->host_from); g_free(s->place);
	g_free(s);
}

static bool exec(const char *sql) {
	char *err = NULL;
	if (sqlite3_exec(db, sql, NULL, NULL, &err) != SQLITE_OK) {
		g_warning("traffic: %s", err ? err : sqlite3_errmsg(db));
		sqlite3_free(err);
		return false;
	}
	return true;
}

static sqlite3_stmt *prepare(const char *sql) {
	sqlite3_stmt *st = NULL;
	if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK) {
		g_warning("traffic: %s", sqlite3_errmsg(db));
		return NULL;
	}
	return st;
}

static void bind_text(sqlite3_stmt *st, int i, const char *v) {
	if (v) {
		sqlite3_bind_text(st, i, v, -1, SQLITE_TRANSIENT);
	} else {
		sqlite3_bind_null(st, i);
	}
}

#define COLUMNS \
	"t INTEGER NOT NULL, app_id INTEGER NOT NULL, proto TEXT NOT NULL, dir TEXT NOT NULL," \
	" remote TEXT NOT NULL, port INTEGER NOT NULL," \
	" ip TEXT, host TEXT, host_from TEXT, place TEXT, known TEXT," \
	" rx INTEGER NOT NULL DEFAULT 0, tx INTEGER NOT NULL DEFAULT 0, flows INTEGER NOT NULL DEFAULT 0," \
	" PRIMARY KEY (t, app_id, proto, dir, remote, port)"

bool wg_traffic_init(const char *path) {
	pending = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, sum_free);
	programs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)wg_proc_free);
	if (sqlite3_open(path, &db) != SQLITE_OK) {
		g_warning("traffic: %s: %s", path, db ? sqlite3_errmsg(db) : "cannot open");
		sqlite3_close(db);
		db = NULL;
		return false;
	}
	sqlite3_busy_timeout(db, 2000);
	if (!exec("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL;"
			"CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT);"
			"CREATE TABLE IF NOT EXISTS apps ("
			" id INTEGER PRIMARY KEY, app TEXT NOT NULL, uid INTEGER NOT NULL,"
			" name TEXT, name_ja TEXT, kind TEXT, exe TEXT, desktop TEXT, icon TEXT, package TEXT, unit TEXT,"
			" first INTEGER, last INTEGER, UNIQUE (app, uid));"
			"CREATE TABLE IF NOT EXISTS minutes (" COLUMNS ") WITHOUT ROWID;"
			"CREATE TABLE IF NOT EXISTS hours (" COLUMNS ") WITHOUT ROWID;"
			"CREATE TABLE IF NOT EXISTS days (" COLUMNS ") WITHOUT ROWID;"
			"CREATE TABLE IF NOT EXISTS usage (t INTEGER PRIMARY KEY, cpu REAL, memory INTEGER, flows INTEGER);"
			"INSERT OR IGNORE INTO meta VALUES ('schema', '1');")) {
		sqlite3_close(db);
		db = NULL;
		return false;
	}
	return true;
}

bool wg_traffic_ready(void) {
	return db != NULL;
}

/* At the end: what is still counted is written, the log of changes (-wal)
 * folded into the database and emptied, so the next start has nothing to
 * read back first. */
void wg_traffic_close(void) {
	if (!db) {
		return;
	}
	wg_traffic_flush();
	exec("PRAGMA wal_checkpoint(TRUNCATE);");
	sqlite3_close(db);
	db = NULL;
}

gint64 wg_traffic_day_start(gint64 t) {
	GDateTime *d = g_date_time_new_from_unix_local(t);
	if (!d) {
		return t - t % 86400;
	}
	GDateTime *s = g_date_time_new_local(g_date_time_get_year(d), g_date_time_get_month(d),
		g_date_time_get_day_of_month(d), 0, 0, 0);
	const gint64 r = s ? g_date_time_to_unix(s) : t - t % 86400;
	if (s) {
		g_date_time_unref(s);
	}
	g_date_time_unref(d);
	return r;
}

/* ---- Counting ---- */

void wg_traffic_add(gint64 t, const WgProc *p, const WgTarget *g, gint64 rx, gint64 tx, bool new_flow) {
	if (!db || (rx <= 0 && tx <= 0 && !new_flow)) {
		return;
	}
	const gint64 uid = p->uid == (uid_t)-1 ? -1 : (gint64)p->uid;
	char *pk = g_strdup_printf("%s|%" G_GINT64_FORMAT, p->app_id, uid);
	g_hash_table_replace(programs, pk, wg_proc_copy(p));
	t -= t % 60;
	char *k = g_strdup_printf("%" G_GINT64_FORMAT "|%s|%" G_GINT64_FORMAT "|%s|%s|%s|%d", t, p->app_id, uid,
		g->proto, g->dir, g->remote, g->port);
	Sum *s = g_hash_table_lookup(pending, k);
	if (s) {
		g_free(k);
	} else {
		s = g_new0(Sum, 1);
		s->t = t;
		s->app = g_strdup(p->app_id);
		s->uid = uid;
		s->proto = g_strdup(g->proto);
		s->dir = g_strdup(g->dir);
		s->remote = g_strdup(g->remote);
		s->port = g->port;
		g_hash_table_insert(pending, k, s);
	}
	/* The latest description of the other end. */
	if (g->ip) { g_free(s->ip); s->ip = g_strdup(g->ip); }
	if (g->host) { g_free(s->host); s->host = g_strdup(g->host); }
	if (g->host_from) { g_free(s->host_from); s->host_from = g_strdup(g->host_from); }
	g_free(s->place);
	s->place = g_strdup(g->place);
	s->rx += MAX(rx, 0);
	s->tx += MAX(tx, 0);
	s->flows += new_flow;
}

static void prune(gint64 now) {
	char *sql = g_strdup_printf(
		"BEGIN;"
		"DELETE FROM minutes WHERE t < %" G_GINT64_FORMAT ";"
		"DELETE FROM hours WHERE t < %" G_GINT64_FORMAT ";"
		"DELETE FROM days WHERE t < %" G_GINT64_FORMAT ";"
		"DELETE FROM usage WHERE t < %" G_GINT64_FORMAT ";"
		"DELETE FROM apps WHERE id NOT IN (SELECT app_id FROM days UNION SELECT app_id FROM hours"
		" UNION SELECT app_id FROM minutes);"
		"COMMIT;",
		now - KEEP_MINUTES, now - KEEP_HOURS, now - KEEP_DAYS, now - KEEP_MINUTES);
	if (!exec(sql)) {
		exec("ROLLBACK");
	}
	g_free(sql);
}

/* Writes what was counted since the last time, in one transaction. Kept
 * for the next time if it cannot be written, rather than lost. */
bool wg_traffic_flush(void) {
	if (!db || g_hash_table_size(pending) == 0) {
		return true;
	}
	const gint64 now = time(NULL);
	bool ok = exec("BEGIN");
	GHashTable *ids = g_hash_table_new(g_str_hash, g_str_equal); /* "app|uid" -> id */
	sqlite3_stmt *app = ok ? prepare(
		"INSERT INTO apps (app, uid, name, name_ja, kind, exe, desktop, icon, package, unit, first, last)"
		" VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"
		" ON CONFLICT (app, uid) DO UPDATE SET name = excluded.name, name_ja = excluded.name_ja,"
		"  kind = excluded.kind, exe = COALESCE(excluded.exe, exe), desktop = COALESCE(excluded.desktop, desktop),"
		"  icon = COALESCE(excluded.icon, icon), package = COALESCE(excluded.package, package),"
		"  unit = COALESCE(excluded.unit, unit), last = excluded.last"
		" RETURNING id") : NULL;
	ok = ok && app;
	GHashTableIter it;
	gpointer key, value;
	g_hash_table_iter_init(&it, programs);
	while (ok && g_hash_table_iter_next(&it, &key, &value)) {
		const WgProc *p = value;
		sqlite3_reset(app);
		bind_text(app, 1, p->app_id);
		sqlite3_bind_int64(app, 2, p->uid == (uid_t)-1 ? -1 : (gint64)p->uid);
		bind_text(app, 3, p->name);
		bind_text(app, 4, p->name_ja);
		bind_text(app, 5, p->kind);
		bind_text(app, 6, p->exe);
		bind_text(app, 7, p->desktop);
		bind_text(app, 8, p->icon);
		bind_text(app, 9, p->package);
		bind_text(app, 10, p->unit);
		sqlite3_bind_int64(app, 11, now);
		sqlite3_bind_int64(app, 12, now);
		if (sqlite3_step(app) == SQLITE_ROW) {
			g_hash_table_insert(ids, key, GINT_TO_POINTER((int)sqlite3_column_int64(app, 0)));
			sqlite3_step(app);
		} else {
			g_warning("traffic: %s", sqlite3_errmsg(db));
			ok = false;
		}
	}
	sqlite3_finalize(app);
	static const char *const tables[] = { "minutes", "hours", "days" };
	for (int i = 0; ok && i < 3; i++) {
		char *sql = g_strdup_printf(
			"INSERT INTO %s (t, app_id, proto, dir, remote, port, ip, host, host_from, place, rx, tx, flows)"
			" VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"
			" ON CONFLICT (t, app_id, proto, dir, remote, port) DO UPDATE SET"
			"  ip = COALESCE(excluded.ip, ip), host = COALESCE(excluded.host, host),"
			"  host_from = COALESCE(excluded.host_from, host_from), place = excluded.place,"
			"  rx = rx + excluded.rx, tx = tx + excluded.tx, flows = flows + excluded.flows", tables[i]);
		sqlite3_stmt *st = prepare(sql);
		g_free(sql);
		ok = st != NULL;
		g_hash_table_iter_init(&it, pending);
		while (ok && g_hash_table_iter_next(&it, &key, &value)) {
			const Sum *s = value;
			char *pk = g_strdup_printf("%s|%" G_GINT64_FORMAT, s->app, s->uid);
			const int id = GPOINTER_TO_INT(g_hash_table_lookup(ids, pk));
			g_free(pk);
			if (!id) {
				continue;
			}
			const gint64 t = i == 0 ? s->t : i == 1 ? s->t - s->t % 3600 : wg_traffic_day_start(s->t);
			sqlite3_reset(st);
			sqlite3_bind_int64(st, 1, t);
			sqlite3_bind_int64(st, 2, id);
			bind_text(st, 3, s->proto);
			bind_text(st, 4, s->dir);
			bind_text(st, 5, s->remote);
			sqlite3_bind_int64(st, 6, s->port);
			bind_text(st, 7, s->ip);
			bind_text(st, 8, s->host);
			bind_text(st, 9, s->host_from);
			bind_text(st, 10, s->place);
			sqlite3_bind_int64(st, 11, s->rx);
			sqlite3_bind_int64(st, 12, s->tx);
			sqlite3_bind_int64(st, 13, s->flows);
			if (sqlite3_step(st) != SQLITE_DONE) {
				g_warning("traffic: %s", sqlite3_errmsg(db));
				ok = false;
			}
		}
		sqlite3_finalize(st);
	}
	g_hash_table_destroy(ids);
	if (ok && exec("COMMIT")) {
		g_hash_table_remove_all(pending);
		g_hash_table_remove_all(programs);
	} else {
		exec("ROLLBACK");
		return false;
	}
	if (now - last_prune >= 3600) {
		last_prune = now;
		prune(now);
	}
	return true;
}

void wg_traffic_clear(void) {
	if (!db) {
		return;
	}
	g_hash_table_remove_all(pending);
	g_hash_table_remove_all(programs);
	exec("BEGIN; DELETE FROM minutes; DELETE FROM hours; DELETE FROM days; DELETE FROM usage;"
		" DELETE FROM apps; COMMIT;");
}

void wg_traffic_usage(gint64 t, double cpu, gint64 memory, gint64 flows) {
	if (!db) {
		return;
	}
	sqlite3_stmt *st = prepare("INSERT OR REPLACE INTO usage VALUES (?, ?, ?, ?)");
	if (st) {
		sqlite3_bind_int64(st, 1, t - t % 60);
		sqlite3_bind_double(st, 2, cpu);
		sqlite3_bind_int64(st, 3, memory);
		sqlite3_bind_int64(st, 4, flows);
		sqlite3_step(st);
		sqlite3_finalize(st);
	}
}

/* ---- Reading ---- */

typedef struct {
	gint64 since, until, top, step;
	char *by, *app, *places; /* places: "|internet|lan|", or NULL for all */
	const char *table;
	gint64 table_step, from;
	uid_t uid;
	bool admin;
} Query;

static void query_free(Query *q) {
	g_free(q->by);
	g_free(q->app);
	g_free(q->places);
}

static bool query_parse(const char *args, Query *q, bool series, char **error) {
	const gint64 now = time(NULL);
	q->since = -3600;
	q->until = now;
	q->top = 3;
	JsonParser *parser = json_parser_new();
	JsonObject *o = NULL;
	if (args && *args && json_parser_load_from_data(parser, args, -1, NULL)) {
		JsonNode *root = json_parser_get_root(parser);
		o = root && JSON_NODE_HOLDS_OBJECT(root) ? json_node_get_object(root) : NULL;
	}
	if (args && *args && strcmp(args, "{}") != 0 && !o) {
		*error = g_strdup("The question isn't a JSON object.");
		g_object_unref(parser);
		return false;
	}
	if (o) {
		q->since = json_object_get_int_member_with_default(o, "since", -3600);
		q->until = json_object_get_int_member_with_default(o, "until", now);
		q->top = json_object_get_int_member_with_default(o, "top", 3);
		q->step = json_object_get_int_member_with_default(o, "step", 0);
		q->by = g_strdup(json_object_get_string_member_with_default(o, "by", NULL));
		q->app = g_strdup(json_object_get_string_member_with_default(o, "app", NULL));
		JsonArray *w = json_object_has_member(o, "where") ? json_object_get_array_member(o, "where") : NULL;
		if (w) {
			GString *s = g_string_new("|");
			for (guint i = 0; i < json_array_get_length(w); i++) {
				const char *p = json_array_get_string_element(w, i);
				if (p) {
					g_string_append_printf(s, "%s|", p);
				}
			}
			q->places = g_string_free(s, FALSE);
		}
	}
	g_object_unref(parser);
	if (q->since < 0) {
		q->since += now;
	}
	if (!q->by) {
		q->by = g_strdup("app");
	}
	const bool by_ok = strcmp(q->by, "app") == 0 || strcmp(q->by, "remote") == 0 ||
		(series && strcmp(q->by, "total") == 0);
	if (!by_ok) {
		*error = g_strdup(series ? "by: app, remote or total" : "by: app or remote");
		return false;
	}
	/* The finest table that still holds since. */
	if (q->since >= now - KEEP_MINUTES) {
		q->table = "minutes";
		q->table_step = 60;
	} else if (q->since >= now - KEEP_HOURS) {
		q->table = "hours";
		q->table_step = 3600;
	} else {
		q->table = "days";
		q->table_step = 86400;
	}
	q->from = q->table_step == 86400 ? wg_traffic_day_start(q->since) : q->since - q->since % q->table_step;
	return true;
}

/* The rows a query looks at: its time, program, user and places. */
#define WHERE " WHERE s.t >= ?1 AND s.t < ?2 AND (?3 IS NULL OR a.app = ?3) AND (?4 OR a.uid = ?5)" \
	" AND (?6 IS NULL OR instr(?6, '|' || s.place || '|') > 0)"
#define APP_COLUMNS "a.app, a.uid, a.name, a.name_ja, a.kind, a.exe, a.desktop, a.icon, a.package, a.unit"
#define APP_COUNT 10

static sqlite3_stmt *select_rows(const Query *q, const char *columns, const char *rest) {
	char *sql = g_strdup_printf("SELECT %s FROM %s s JOIN apps a ON a.id = s.app_id" WHERE " %s",
		columns, q->table, rest);
	sqlite3_stmt *st = prepare(sql);
	g_free(sql);
	if (st) {
		sqlite3_bind_int64(st, 1, q->from);
		sqlite3_bind_int64(st, 2, q->until);
		bind_text(st, 3, q->app);
		sqlite3_bind_int(st, 4, q->admin);
		sqlite3_bind_int64(st, 5, q->uid);
		bind_text(st, 6, q->places);
	}
	return st;
}

static const char *col(sqlite3_stmt *st, int i) {
	return (const char *)sqlite3_column_text(st, i);
}

static void set_str(JsonObject *o, const char *k, const char *v) {
	if (v) {
		json_object_set_string_member(o, k, v);
	}
}

/* The program in columns from..from+APP_COUNT-1, as the other answers give it. */
static JsonObject *app_json(sqlite3_stmt *st, int from) {
	JsonObject *o = json_object_new();
	static const char *const names[] = { "app", NULL, "name", "name_ja", "kind", "exe", "desktop", "icon",
		"package", "unit" };
	for (int i = 0; i < APP_COUNT; i++) {
		if (names[i]) {
			set_str(o, names[i], col(st, from + i));
		}
	}
	if (!json_object_has_member(o, "name")) {
		json_object_set_string_member(o, "name", json_object_get_string_member_with_default(o, "app", "?"));
	}
	if (!json_object_has_member(o, "kind")) {
		json_object_set_string_member(o, "kind", "unknown");
	}
	const gint64 uid = sqlite3_column_int64(st, from + 1);
	if (uid >= 0) {
		json_object_set_int_member(o, "uid", uid);
	}
	return o;
}

/* The other end in columns from..from+4: remote, place, ip, host, host_from. */
static JsonObject *remote_json(sqlite3_stmt *st, int from) {
	JsonObject *o = json_object_new();
	json_object_set_string_member(o, "remote", col(st, from) ? col(st, from) : "");
	json_object_set_string_member(o, "where", col(st, from + 1) ? col(st, from + 1) : "unknown");
	set_str(o, "ip", col(st, from + 2));
	set_str(o, "host", col(st, from + 3));
	set_str(o, "host_from", col(st, from + 4));
	return o;
}

static char *object_finish(JsonObject *o) {
	JsonNode *n = json_node_new(JSON_NODE_OBJECT);
	json_node_take_object(n, o);
	char *s = json_to_string(n, FALSE);
	json_node_unref(n);
	return s;
}

#define REMOTE_COLUMNS "s.remote, s.place, MAX(s.ip), MAX(s.host), MAX(s.host_from)"
#define SUMS "SUM(s.rx), SUM(s.tx)"
#define ORDER "ORDER BY SUM(s.rx) + SUM(s.tx) DESC"

/* The totals from since to until, by "app" (each with its top other ends)
 * or by "remote" (each with the programs that talked to it), most bytes
 * first. A program run by two users is two programs here. */
char *wg_traffic_totals(const char *args, uid_t uid, bool admin, char **error) {
	Query q = { 0 };
	if (!db) {
		*error = g_strdup("The traffic is not kept (see whitegated's log).");
		return NULL;
	}
	if (!query_parse(args, &q, false, error)) {
		query_free(&q);
		return NULL;
	}
	q.uid = uid;
	q.admin = admin;
	wg_traffic_flush();
	const bool by_app = strcmp(q.by, "app") == 0;
	GPtrArray *rows = g_ptr_array_new();
	GHashTable *groups = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	gint64 rx = 0, tx = 0;
	/* The groups. */
	sqlite3_stmt *st = by_app
		? select_rows(&q, "a.id, " APP_COLUMNS ", " SUMS ", SUM(s.flows), COUNT(DISTINCT s.remote || '|' || s.place)",
			"GROUP BY a.id " ORDER)
		: select_rows(&q, "s.remote || '|' || s.place, " REMOTE_COLUMNS ", " SUMS ", SUM(s.flows), COUNT(DISTINCT a.id)",
			"GROUP BY s.remote, s.place " ORDER);
	const int n = by_app ? 1 + APP_COUNT : 6;
	while (st && sqlite3_step(st) == SQLITE_ROW) {
		JsonObject *o = by_app ? app_json(st, 1) : remote_json(st, 1);
		const gint64 r = sqlite3_column_int64(st, n), t = sqlite3_column_int64(st, n + 1);
		rx += r;
		tx += t;
		json_object_set_int_member(o, "rx", r);
		json_object_set_int_member(o, "tx", t);
		json_object_set_int_member(o, "flows", sqlite3_column_int64(st, n + 2));
		json_object_set_int_member(o, by_app ? "remote_count" : "app_count", sqlite3_column_int64(st, n + 3));
		json_object_set_array_member(o, by_app ? "remotes" : "apps", json_array_new());
		json_object_set_array_member(o, "ports", json_array_new());
		g_hash_table_insert(groups, g_strdup(col(st, 0)), o);
		g_ptr_array_add(rows, o);
	}
	sqlite3_finalize(st);
	/* Each group's parts: its top other ends (or programs), most first. */
	st = by_app
		? select_rows(&q, "a.id, " REMOTE_COLUMNS ", " SUMS, "GROUP BY a.id, s.remote, s.place ORDER BY a.id, "
			"SUM(s.rx) + SUM(s.tx) DESC")
		: select_rows(&q, "s.remote || '|' || s.place, " APP_COLUMNS ", " SUMS,
			"GROUP BY s.remote, s.place, a.id ORDER BY s.remote, s.place, SUM(s.rx) + SUM(s.tx) DESC");
	const int m = by_app ? 6 : 1 + APP_COUNT;
	while (st && sqlite3_step(st) == SQLITE_ROW) {
		JsonObject *g = g_hash_table_lookup(groups, col(st, 0));
		JsonArray *parts = g ? json_object_get_array_member(g, by_app ? "remotes" : "apps") : NULL;
		if (parts && (gint64)json_array_get_length(parts) < q.top) {
			JsonObject *o = by_app ? remote_json(st, 1) : app_json(st, 1);
			json_object_set_int_member(o, "rx", sqlite3_column_int64(st, m));
			json_object_set_int_member(o, "tx", sqlite3_column_int64(st, m + 1));
			json_array_add_object_element(parts, o);
		}
	}
	sqlite3_finalize(st);
	/* And its ports. */
	st = select_rows(&q, by_app ? "a.id, s.proto, s.dir, s.port, " SUMS : "s.remote || '|' || s.place, s.proto, s.dir, s.port, " SUMS,
		by_app ? "GROUP BY a.id, s.proto, s.dir, s.port ORDER BY a.id, SUM(s.rx) + SUM(s.tx) DESC"
			: "GROUP BY s.remote, s.place, s.proto, s.dir, s.port ORDER BY s.remote, s.place, SUM(s.rx) + SUM(s.tx) DESC");
	while (st && sqlite3_step(st) == SQLITE_ROW) {
		JsonObject *g = g_hash_table_lookup(groups, col(st, 0));
		JsonArray *ports = g ? json_object_get_array_member(g, "ports") : NULL;
		if (ports && (gint64)json_array_get_length(ports) < q.top) {
			JsonObject *o = json_object_new();
			json_object_set_string_member(o, "proto", col(st, 1) ? col(st, 1) : "");
			json_object_set_string_member(o, "dir", col(st, 2) ? col(st, 2) : "");
			json_object_set_int_member(o, "port", sqlite3_column_int64(st, 3));
			json_object_set_int_member(o, "rx", sqlite3_column_int64(st, 4));
			json_object_set_int_member(o, "tx", sqlite3_column_int64(st, 5));
			json_array_add_object_element(ports, o);
		}
	}
	sqlite3_finalize(st);
	JsonObject *out = json_object_new();
	json_object_set_int_member(out, "since", q.since);
	json_object_set_int_member(out, "until", q.until);
	json_object_set_int_member(out, "step", q.table_step);
	json_object_set_string_member(out, "by", q.by);
	json_object_set_int_member(out, "rx", rx);
	json_object_set_int_member(out, "tx", tx);
	if (!admin) {
		json_object_set_boolean_member(out, "only_yours", TRUE);
	}
	JsonArray *list = json_array_new();
	for (guint i = 0; i < rows->len; i++) {
		json_array_add_object_element(list, g_ptr_array_index(rows, i));
	}
	json_object_set_array_member(out, "rows", list);
	g_ptr_array_free(rows, TRUE);
	g_hash_table_destroy(groups);
	query_free(&q);
	return object_finish(out);
}

typedef struct {
	JsonObject *info;
	JsonArray *points;
	gint64 slot, rx, tx; /* the last point, not yet added */
	bool open;
} Line;

static void line_close(Line *l) {
	if (l->open) {
		JsonArray *p = json_array_new();
		json_array_add_int_element(p, l->slot);
		json_array_add_int_element(p, l->rx);
		json_array_add_int_element(p, l->tx);
		json_array_add_array_element(l->points, p);
		l->open = false;
	}
}

/* The bytes over time, slot by slot (step seconds, at least the table's),
 * by "app", by "remote" (and place) or as one "total"; app: only that
 * program. Slots with nothing are left out. */
char *wg_traffic_series(const char *args, uid_t uid, bool admin, char **error) {
	Query q = { 0 };
	if (!db) {
		*error = g_strdup("The traffic is not kept (see whitegated's log).");
		return NULL;
	}
	if (!query_parse(args, &q, true, error)) {
		query_free(&q);
		return NULL;
	}
	q.uid = uid;
	q.admin = admin;
	wg_traffic_flush();
	const gint64 step = MAX(q.step, q.table_step);
	const bool days = q.table_step == 86400 && step == 86400;
	const int by = strcmp(q.by, "app") == 0 ? 0 : strcmp(q.by, "remote") == 0 ? 1 : 2;
	sqlite3_stmt *st = by == 0
		? select_rows(&q, "s.t, a.id, " APP_COLUMNS ", " SUMS, "GROUP BY s.t, a.id ORDER BY s.t")
		: by == 1 ? select_rows(&q, "s.t, s.remote || '|' || s.place, " REMOTE_COLUMNS ", " SUMS,
			"GROUP BY s.t, s.remote, s.place ORDER BY s.t")
		: select_rows(&q, "s.t, '', " SUMS, "GROUP BY s.t ORDER BY s.t");
	const int n = by == 0 ? 2 + APP_COUNT : by == 1 ? 7 : 2;
	GPtrArray *order = g_ptr_array_new();
	GHashTable *lines = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
	while (st && sqlite3_step(st) == SQLITE_ROW) {
		const char *key = col(st, 1) ? col(st, 1) : "";
		Line *l = g_hash_table_lookup(lines, key);
		if (!l) {
			l = g_new0(Line, 1);
			l->info = by == 0 ? app_json(st, 2) : by == 1 ? remote_json(st, 2) : json_object_new();
			l->points = json_array_new();
			g_hash_table_insert(lines, g_strdup(key), l);
			g_ptr_array_add(order, l);
		}
		const gint64 t = sqlite3_column_int64(st, 0);
		/* Days are slots of their own (local days are not all 86400 s long). */
		const gint64 slot = days ? t : t - t % step;
		if (!l->open || l->slot != slot) {
			line_close(l);
			l->slot = slot;
			l->rx = l->tx = 0;
			l->open = true;
		}
		l->rx += sqlite3_column_int64(st, n);
		l->tx += sqlite3_column_int64(st, n + 1);
	}
	sqlite3_finalize(st);
	JsonArray *series = json_array_new();
	for (guint i = 0; i < order->len; i++) {
		Line *l = g_ptr_array_index(order, i);
		line_close(l);
		json_object_set_array_member(l->info, "points", l->points);
		json_array_add_object_element(series, l->info);
	}
	g_ptr_array_free(order, TRUE);
	g_hash_table_destroy(lines);
	JsonObject *out = json_object_new();
	json_object_set_int_member(out, "since", q.since);
	json_object_set_int_member(out, "until", q.until);
	json_object_set_int_member(out, "step", step);
	json_object_set_array_member(out, "series", series);
	query_free(&q);
	return object_finish(out);
}
