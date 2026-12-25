/* What was seen: one record per program, direction, protocol, other end
 * (by name where known) and port, with how often and when. Kept in memory
 * and saved as JSON in the state directory.
 *
 * Read when the main loop has nothing else to do, not at start: some 200 KB
 * of JSON, 0.15 s on a VAIO P, while the network waits for whitegated.
 * Anything that needs the records reads them first if that has not
 * happened yet. */
#include "wg.h"

#include <arpa/inet.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>

typedef struct {
	char *app, *kind, *name, *name_ja, *desktop, *icon, *exe, *unit, *package;
	gint64 uid;
	char *dir, *proto, *host, *ip;
	gint64 port;
	gboolean lan;
	gint64 count, first, last;
	gint64 blocked, last_blocked; /* refused: how often, and when last */
} Rec;

static GHashTable *recs; /* key -> Rec */
static char *path;
static guint generation;
static bool loaded;
static const guint MAX_RECS = 5000;

static void rec_free(gpointer p) {
	Rec *r = p;
	g_free(r->app); g_free(r->kind); g_free(r->name); g_free(r->name_ja); g_free(r->desktop);
	g_free(r->icon); g_free(r->exe); g_free(r->unit); g_free(r->package);
	g_free(r->dir); g_free(r->proto); g_free(r->host); g_free(r->ip);
	g_free(r);
}

static char *rec_key(const Rec *r) {
	return g_strdup_printf("%s|%s|%s|%s|%" G_GINT64_FORMAT, r->app, r->dir, r->proto,
		r->host && *r->host ? r->host : r->ip, r->port);
}

static const char *str(JsonObject *o, const char *k) {
	return json_object_has_member(o, k) ? json_object_get_string_member_with_default(o, k, NULL) : NULL;
}

static gint64 num(JsonObject *o, const char *k, gint64 def) {
	return json_object_has_member(o, k) ? json_object_get_int_member_with_default(o, k, def) : def;
}

static void load(void) {
	if (loaded) {
		return;
	}
	loaded = true;
	JsonParser *parser = json_parser_new();
	if (json_parser_load_from_file(parser, path, NULL)) {
		JsonNode *root = json_parser_get_root(parser);
		JsonArray *a = root && JSON_NODE_HOLDS_ARRAY(root) ? json_node_get_array(root) : NULL;
		for (guint i = 0; a && i < json_array_get_length(a); i++) {
			JsonObject *o = json_array_get_object_element(a, i);
			if (!o || !str(o, "app")) {
				continue;
			}
			Rec *r = g_new0(Rec, 1);
			r->app = g_strdup(str(o, "app"));
			r->kind = g_strdup(str(o, "kind"));
			r->name = g_strdup(str(o, "name"));
			r->name_ja = g_strdup(str(o, "name_ja"));
			r->desktop = g_strdup(str(o, "desktop"));
			r->icon = g_strdup(str(o, "icon"));
			r->exe = g_strdup(str(o, "exe"));
			r->unit = g_strdup(str(o, "unit"));
			r->package = g_strdup(str(o, "package"));
			r->uid = num(o, "uid", -1);
			r->dir = g_strdup(str(o, "dir") ? str(o, "dir") : "out");
			r->proto = g_strdup(str(o, "proto") ? str(o, "proto") : "tcp");
			r->host = g_strdup(str(o, "host"));
			r->ip = g_strdup(str(o, "ip") ? str(o, "ip") : "");
			r->port = num(o, "port", 0);
			r->lan = json_object_get_boolean_member_with_default(o, "lan", FALSE);
			r->count = num(o, "count", 1);
			r->first = num(o, "first", 0);
			r->last = num(o, "last", 0);
			r->blocked = num(o, "blocked", 0);
			r->last_blocked = num(o, "last_blocked", 0);
			if (r->host && *r->ip) {
				wg_dns_remember(strchr(r->ip, ':') ? AF_INET6 : AF_INET, r->ip, r->host);
			}
			g_hash_table_replace(recs, rec_key(r), r);
		}
	}
	g_object_unref(parser);
}

static gboolean load_idle(gpointer data) {
	load();
	return G_SOURCE_REMOVE;
}

void wg_store_init(const char *dir) {
	recs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, rec_free);
	path = g_build_filename(dir, "log.json", NULL);
	loaded = false;
	g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, load_idle, NULL, NULL);
}

guint wg_store_generation(void) {
	return generation;
}

/* The least recently seen, when there are too many. */
static void trim(void) {
	if (g_hash_table_size(recs) <= MAX_RECS) {
		return;
	}
	GHashTableIter it;
	gpointer k, v;
	const char *oldest = NULL;
	gint64 when = G_MAXINT64;
	g_hash_table_iter_init(&it, recs);
	while (g_hash_table_iter_next(&it, &k, &v)) {
		if (((Rec *)v)->last < when) {
			when = ((Rec *)v)->last;
			oldest = k;
		}
	}
	if (oldest) {
		g_hash_table_remove(recs, oldest);
	}
}

void wg_store_add(const WgProc *p, const char *dir, const WgTuple *t, const char *host, bool blocked) {
	load();
	const bool out = strcmp(dir, "out") == 0;
	if (!blocked) {
		wg_ct_note(p, dir, t, host); /* whose its bytes are (conntrack.c) */
	}
	Rec probe = { 0 };
	probe.app = p->app_id;
	probe.dir = (char *)dir;
	probe.proto = (char *)wg_proto_name(t->proto);
	probe.host = (char *)host;
	char *ip = wg_addr_str(t->family, t->remote);
	probe.ip = ip;
	probe.port = out ? t->rport : t->lport;
	char *k = rec_key(&probe);
	const gint64 now = time(NULL);
	Rec *r = g_hash_table_lookup(recs, k);
	if (r) {
		g_free(r->ip);
		r->ip = ip;
		g_free(k);
	} else {
		r = g_new0(Rec, 1);
		r->app = g_strdup(p->app_id);
		r->kind = g_strdup(p->kind);
		r->name = g_strdup(p->name);
		r->name_ja = g_strdup(p->name_ja);
		r->desktop = g_strdup(p->desktop);
		r->icon = g_strdup(p->icon);
		r->exe = g_strdup(p->exe);
		r->unit = g_strdup(p->unit);
		r->package = g_strdup(p->package);
		r->uid = p->uid == (uid_t)-1 ? -1 : (gint64)p->uid;
		r->dir = g_strdup(dir);
		r->proto = g_strdup(probe.proto);
		r->host = g_strdup(host);
		r->ip = ip;
		r->port = probe.port;
		r->lan = wg_addr_is_lan(t->family, t->remote);
		r->first = now;
		g_hash_table_replace(recs, k, r);
		trim();
	}
	if (blocked) {
		r->blocked++;
		r->last_blocked = now;
	} else {
		r->count++;
		r->last = now;
	}
	generation++;
}

static void add_str(JsonBuilder *b, const char *k, const char *v) {
	if (v) {
		json_builder_set_member_name(b, k);
		json_builder_add_string_value(b, v);
	}
}

static void add_int(JsonBuilder *b, const char *k, gint64 v) {
	json_builder_set_member_name(b, k);
	json_builder_add_int_value(b, v);
}

char *wg_store_json(void) {
	load();
	JsonBuilder *b = json_builder_new();
	json_builder_begin_array(b);
	GHashTableIter it;
	gpointer k, v;
	g_hash_table_iter_init(&it, recs);
	while (g_hash_table_iter_next(&it, &k, &v)) {
		const Rec *r = v;
		json_builder_begin_object(b);
		add_str(b, "app", r->app);
		add_str(b, "kind", r->kind);
		add_str(b, "name", r->name);
		add_str(b, "name_ja", r->name_ja);
		add_str(b, "desktop", r->desktop);
		add_str(b, "icon", r->icon);
		add_str(b, "exe", r->exe);
		add_str(b, "unit", r->unit);
		add_str(b, "package", r->package);
		if (r->uid >= 0) {
			add_int(b, "uid", r->uid);
		}
		add_str(b, "dir", r->dir);
		add_str(b, "proto", r->proto);
		if (r->host && *r->host) {
			add_str(b, "host", r->host);
		} else if (r->ip) {
			/* The answer may have come after the connection was noted. */
			uint8_t a[16];
			const int family = strchr(r->ip, ':') ? AF_INET6 : AF_INET;
			const char *later = inet_pton(family, r->ip, a) == 1 ? wg_dns_name(family, a) : NULL;
			add_str(b, "host", later);
		}
		add_str(b, "ip", r->ip);
		add_int(b, "port", r->port);
		json_builder_set_member_name(b, "lan");
		json_builder_add_boolean_value(b, r->lan);
		add_int(b, "count", r->count);
		add_int(b, "first", r->first);
		add_int(b, "last", r->last);
		if (r->blocked) {
			add_int(b, "blocked", r->blocked);
			add_int(b, "last_blocked", r->last_blocked);
		}
		json_builder_end_object(b);
	}
	json_builder_end_array(b);
	return wg_json_finish(b);
}

void wg_store_clear(void) {
	load();
	g_hash_table_remove_all(recs);
	generation++;
	wg_store_save();
}

/* Every 30 seconds, and at the end: written only when a record changed
 * since it was last written (some 200 KB, flushed to the disk). */
void wg_store_save(void) {
	static guint saved = 0;
	if (generation == saved) {
		return;
	}
	load();
	char *s = wg_store_json();
	GError *err = NULL;
	if (!g_file_set_contents_full(path, s, -1, G_FILE_SET_CONTENTS_CONSISTENT, 0600, &err)) {
		g_warning("could not save %s: %s", path, err->message);
		g_error_free(err);
	} else {
		saved = generation;
	}
	g_free(s);
}
