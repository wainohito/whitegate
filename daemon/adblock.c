/* Ad and tracker blocking, if the person turns it on: connections to the
 * places on the chosen filter lists (AdGuard, StevenBlack and the like) are
 * refused without asking. Only a list's whole-site entries are used
 * (||example.com^, hosts lines, plain names): the encrypted pages
 * themselves aren't seen, so rules about parts of pages can't apply.
 *
 * adblock.json keeps the choices and the counts; lists/<id>.txt the lists
 * as downloaded. They are fetched by whitegated itself, and again when
 * older than UPDATE_DAYS. */
#include "wg.h"

#include <glib/gstdio.h>
#include <libsoup/soup.h>
#include <string.h>
#include <time.h>

#define UPDATE_DAYS 3
#define MAX_SITES 3000

typedef struct {
	const char *id, *name, *url;
} Known;

/* The lists offered (the person picks; none is on until they do). */
static const Known KNOWN[] = {
	{ "adguard-dns", "AdGuard DNS filter",
	  "https://adguardteam.github.io/AdGuardSDNSFilter/Filters/filter.txt" },
	{ "hagezi-pro", "HaGeZi Pro",
	  "https://raw.githubusercontent.com/hagezi/dns-blocklists/main/adblock/pro.txt" },
	{ "adguard-ja", "AdGuard Japanese filter",
	  "https://filters.adtidy.org/extension/ublock/filters/7.txt" },
	{ "peter-lowe", "Peter Lowe's list",
	  "https://pgl.yoyo.org/adservers/serverlist.php?hostformat=hosts&showintro=0&mimetype=plaintext" },
	{ "stevenblack", "StevenBlack hosts (ads and malware)",
	  "https://raw.githubusercontent.com/StevenBlack/hosts/master/hosts" },
};

static char *dir, *path;
static JsonObject *conf;          /* enabled, lists[], allow[], total, sites{} */
static GHashTable *blocked;       /* name -> list id (interned) */
static GHashTable *excepted;      /* name -> 1: never blocked */
static SoupSession *session;
static guint fetching;
static bool again; /* asked to fetch while fetching: once more after */
static bool dirty;

static JsonObject *obj(JsonObject *o, const char *k) {
	if (!json_object_has_member(o, k) || !JSON_NODE_HOLDS_OBJECT(json_object_get_member(o, k))) {
		json_object_set_object_member(o, k, json_object_new());
	}
	return json_object_get_object_member(o, k);
}

static JsonArray *arr(JsonObject *o, const char *k) {
	if (!json_object_has_member(o, k) || !JSON_NODE_HOLDS_ARRAY(json_object_get_member(o, k))) {
		json_object_set_array_member(o, k, json_array_new());
	}
	return json_object_get_array_member(o, k);
}

static JsonObject *list_by_id(const char *id) {
	JsonArray *lists = arr(conf, "lists");
	for (guint i = 0; i < json_array_get_length(lists); i++) {
		JsonObject *l = json_array_get_object_element(lists, i);
		if (g_strcmp0(json_object_get_string_member_with_default(l, "id", ""), id) == 0) {
			return l;
		}
	}
	return NULL;
}

static char *list_file(const char *id) {
	char *name = g_strdup_printf("%s.txt", id);
	char *f = g_build_filename(dir, "lists", name, NULL);
	g_free(name);
	return f;
}

void wg_adblock_save(void) {
	if (!dirty || !conf) {
		return;
	}
	JsonNode *n = json_node_new(JSON_NODE_OBJECT);
	json_node_set_object(n, conf);
	JsonGenerator *g = json_generator_new();
	json_generator_set_root(g, n);
	char *tmp = g_strconcat(path, ".new", NULL);
	if (json_generator_to_file(g, tmp, NULL)) {
		g_rename(tmp, path);
	}
	g_free(tmp);
	g_object_unref(g);
	json_node_free(n);
	dirty = false;
}

/* One line of a list: the site it names, or NULL. *exception: an
 * "@@||name^" line, which says never to block it. */
static char *parse_line(char *line, bool *exception) {
	*exception = false;
	g_strstrip(line);
	if (!*line || *line == '!' || *line == '#' || *line == '[') {
		return NULL;
	}
	char *hash = strchr(line, '#');
	if (hash) {
		*hash = 0;
		g_strstrip(line);
	}
	if (g_str_has_prefix(line, "@@||")) {
		*exception = true;
		line += 4;
	} else if (g_str_has_prefix(line, "||")) {
		line += 2;
	} else if (g_str_has_prefix(line, "0.0.0.0 ") || g_str_has_prefix(line, "127.0.0.1 ")
			|| g_str_has_prefix(line, "0.0.0.0\t") || g_str_has_prefix(line, "127.0.0.1\t")) {
		line = strpbrk(line, " \t");
		while (*line == ' ' || *line == '\t') {
			line++;
		}
	} else if (strchr(line, ' ') || strchr(line, '/') || strchr(line, '$')) {
		return NULL; /* a rule about parts of pages */
	}
	/* "||name^" and "||name^$important": the name, nothing else. */
	char *end = line + strcspn(line, "^$ \t");
	if (*end == '$' || (*end == '^' && end[1] && end[1] != '$')) {
		return NULL; /* with conditions (only some pages): not for us */
	}
	if (*end == '^' && end[1] == '$' && strcmp(end + 2, "important") != 0) {
		return NULL;
	}
	*end = 0;
	if (!*line || !strchr(line, '.') || strpbrk(line, "*/|:") ||
			strcmp(line, "localhost") == 0 || strcmp(line, "0.0.0.0") == 0 ||
			g_hostname_is_ip_address(line)) {
		return NULL;
	}
	return g_ascii_strdown(line, -1);
}

/* Reads the chosen lists into the tables, and counts each list's names. */
static void rebuild(void) {
	g_hash_table_remove_all(blocked);
	g_hash_table_remove_all(excepted);
	JsonArray *lists = arr(conf, "lists");
	for (guint i = 0; i < json_array_get_length(lists); i++) {
		JsonObject *l = json_array_get_object_element(lists, i);
		const char *id = json_object_get_string_member_with_default(l, "id", "");
		char *f = list_file(id);
		char *text = NULL;
		gint64 count = 0;
		if (g_file_get_contents(f, &text, NULL, NULL)) {
			const bool on = json_object_get_boolean_member_with_default(l, "enabled", FALSE);
			const char *interned = g_intern_string(id);
			char **lines = g_strsplit(text, "\n", -1);
			for (char **p = lines; *p; p++) {
				bool exception;
				char *name = parse_line(*p, &exception);
				if (!name) {
					continue;
				}
				if (exception) {
					if (on) {
						g_hash_table_replace(excepted, name, GINT_TO_POINTER(1));
					} else {
						g_free(name);
					}
					continue;
				}
				count++;
				if (on && !g_hash_table_contains(blocked, name)) {
					g_hash_table_insert(blocked, name, (gpointer)interned);
				} else {
					g_free(name);
				}
			}
			g_strfreev(lines);
			g_free(text);
		}
		g_free(f);
		json_object_set_int_member(l, "domains", count);
	}
	/* The person's own: "never block this site". */
	JsonArray *allow = arr(conf, "allow");
	for (guint i = 0; i < json_array_get_length(allow); i++) {
		g_hash_table_replace(excepted, g_strdup(json_array_get_string_element(allow, i)), GINT_TO_POINTER(1));
	}
	dirty = true;
	g_message("ad blocking: %u places from the chosen lists", g_hash_table_size(blocked));
}

/* The list that names this host or a site it is part of
 * (ads.example.com is blocked by example.com), or NULL. */
const char *wg_adblock_match(const char *host) {
	if (!conf || !host || !*host || !json_object_get_boolean_member_with_default(conf, "enabled", FALSE)) {
		return NULL;
	}
	char *h = g_ascii_strdown(host, -1);
	const char *hit = NULL;
	for (const char *p = h; p && *p && !hit; p = strchr(p, '.') ? strchr(p, '.') + 1 : NULL) {
		if (g_hash_table_contains(excepted, p)) {
			break;
		}
		hit = g_hash_table_lookup(blocked, p);
	}
	g_free(h);
	return hit;
}

/* Counted: by list, and by place (with the programs that tried it). */
void wg_adblock_count(const char *host, const char *list, const char *program) {
	const gint64 now = (gint64)time(NULL);
	json_object_set_int_member(conf, "total", json_object_get_int_member_with_default(conf, "total", 0) + 1);
	JsonObject *l = list_by_id(list);
	if (l) {
		json_object_set_int_member(l, "blocked", json_object_get_int_member_with_default(l, "blocked", 0) + 1);
	}
	JsonObject *sites = obj(conf, "sites");
	if (!json_object_has_member(sites, host) && json_object_get_size(sites) >= MAX_SITES) {
		/* Full: the one blocked least drops out. */
		GList *names = json_object_get_members(sites);
		const char *least = NULL;
		gint64 min = G_MAXINT64;
		for (GList *n = names; n; n = n->next) {
			const gint64 c = json_object_get_int_member_with_default(json_object_get_object_member(sites, n->data), "count", 0);
			if (c < min) {
				min = c;
				least = n->data;
			}
		}
		if (least) {
			json_object_remove_member(sites, least);
		}
		g_list_free(names);
	}
	JsonObject *s = obj(sites, host);
	json_object_set_int_member(s, "count", json_object_get_int_member_with_default(s, "count", 0) + 1);
	json_object_set_int_member(s, "last", now);
	json_object_set_string_member(s, "list", list);
	JsonArray *apps = arr(s, "apps");
	bool known = false;
	for (guint i = 0; i < json_array_get_length(apps) && !known; i++) {
		known = g_strcmp0(json_array_get_string_element(apps, i), program) == 0;
	}
	if (!known && program && json_array_get_length(apps) < 5) {
		json_array_add_string_element(apps, program);
	}
	dirty = true;
}

static void fetched(GObject *src, GAsyncResult *res, gpointer data) {
	char *id = data;
	GError *err = NULL;
	GBytes *bytes = soup_session_send_and_read_finish(SOUP_SESSION(src), res, &err);
	SoupMessage *msg = soup_session_get_async_result_message(SOUP_SESSION(src), res);
	JsonObject *l = list_by_id(id);
	const guint status = msg ? soup_message_get_status(msg) : 0;
	if (l) {
		if (bytes && status == 200 && g_bytes_get_size(bytes) > 0) {
			char *f = list_file(id);
			gsize n = 0;
			const char *d = g_bytes_get_data(bytes, &n);
			if (g_file_set_contents(f, d, n, &err)) {
				json_object_set_int_member(l, "updated", (gint64)time(NULL));
				json_object_remove_member(l, "error");
			}
			g_free(f);
		} else {
			char *why = err ? g_strdup(err->message) : g_strdup_printf("HTTP %u", status);
			json_object_set_string_member(l, "error", why);
			g_warning("filter list %s: %s", id, why);
			g_free(why);
		}
		dirty = true;
	}
	g_clear_error(&err);
	if (bytes) {
		g_bytes_unref(bytes);
	}
	g_free(id);
	if (--fetching == 0) {
		rebuild();
		wg_adblock_save();
		wg_dbus_changed("adblock");
		if (again) {
			again = false;
			wg_adblock_update(false);
		}
	}
}

/* Fetches the chosen lists: all of them (now), or those out of date. */
void wg_adblock_update(bool all) {
	if (!json_object_get_boolean_member_with_default(conf, "enabled", FALSE)) {
		return;
	}
	if (fetching) {
		again = true;
		return;
	}
	if (!session) {
		session = soup_session_new_with_options("user-agent", "WhiteGate/" WG_VERSION, "timeout", 60, NULL);
	}
	const gint64 now = (gint64)time(NULL);
	JsonArray *lists = arr(conf, "lists");
	for (guint i = 0; i < json_array_get_length(lists); i++) {
		JsonObject *l = json_array_get_object_element(lists, i);
		const char *id = json_object_get_string_member_with_default(l, "id", "");
		const char *url = json_object_get_string_member_with_default(l, "url", "");
		char *f = list_file(id);
		const bool have = g_file_test(f, G_FILE_TEST_EXISTS);
		g_free(f);
		const bool old = now - json_object_get_int_member_with_default(l, "updated", 0) > UPDATE_DAYS * 86400;
		if (!json_object_get_boolean_member_with_default(l, "enabled", FALSE) || (!all && have && !old)) {
			continue;
		}
		SoupMessage *msg = soup_message_new("GET", url);
		if (!msg) {
			json_object_set_string_member(l, "error", "Not a web address.");
			continue;
		}
		fetching++;
		soup_session_send_and_read_async(session, msg, G_PRIORITY_LOW, NULL, fetched, g_strdup(id));
		g_object_unref(msg);
	}
	if (fetching) {
		json_object_set_boolean_member(conf, "updating", TRUE);
		wg_dbus_changed("adblock");
	}
}

char *wg_adblock_json(void) {
	json_object_set_boolean_member(conf, "updating", fetching > 0);
	JsonNode *n = json_node_new(JSON_NODE_OBJECT);
	json_node_set_object(n, conf);
	char *s = json_to_string(n, FALSE);
	json_node_free(n);
	return s;
}

/* A change from the window: {"enabled": b}, {"list": id, "enabled": b},
 * {"add": url, "name": text}, {"remove": id}, {"allow": site},
 * {"unallow": site}, {"reset": true} (the counts). */
bool wg_adblock_set(const char *json, char **error) {
	JsonParser *p = json_parser_new();
	if (!json_parser_load_from_data(p, json, -1, NULL) || !JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))) {
		g_object_unref(p);
		*error = g_strdup("The change isn't JSON.");
		return false;
	}
	JsonObject *o = json_node_get_object(json_parser_get_root(p));
	bool lists_changed = false;
	if (json_object_has_member(o, "list")) {
		JsonObject *l = list_by_id(json_object_get_string_member(o, "list"));
		if (l) {
			json_object_set_boolean_member(l, "enabled", json_object_get_boolean_member_with_default(o, "enabled", FALSE));
			lists_changed = true;
		}
	} else if (json_object_has_member(o, "enabled")) {
		json_object_set_boolean_member(conf, "enabled", json_object_get_boolean_member(o, "enabled"));
		lists_changed = true;
	}
	if (json_object_has_member(o, "add")) {
		const char *url = json_object_get_string_member(o, "add");
		if (!g_str_has_prefix(url, "https://") && !g_str_has_prefix(url, "http://")) {
			g_object_unref(p);
			*error = g_strdup("Not a web address.");
			return false;
		}
		JsonObject *l = json_object_new();
		char *id = g_strdup_printf("custom-%" G_GINT64_FORMAT, g_get_real_time());
		json_object_set_string_member(l, "id", id);
		json_object_set_string_member(l, "name", json_object_get_string_member_with_default(o, "name", url));
		json_object_set_string_member(l, "url", url);
		json_object_set_boolean_member(l, "custom", TRUE);
		json_object_set_boolean_member(l, "enabled", TRUE);
		json_array_add_object_element(arr(conf, "lists"), l);
		g_free(id);
		lists_changed = true;
	}
	if (json_object_has_member(o, "remove")) {
		const char *id = json_object_get_string_member(o, "remove");
		JsonArray *lists = arr(conf, "lists");
		for (guint i = 0; i < json_array_get_length(lists); i++) {
			JsonObject *l = json_array_get_object_element(lists, i);
			if (json_object_get_boolean_member_with_default(l, "custom", FALSE) &&
					g_strcmp0(json_object_get_string_member_with_default(l, "id", ""), id) == 0) {
				char *f = list_file(id);
				g_unlink(f);
				g_free(f);
				json_array_remove_element(lists, i);
				lists_changed = true;
				break;
			}
		}
	}
	if (json_object_has_member(o, "allow") || json_object_has_member(o, "unallow")) {
		const bool add = json_object_has_member(o, "allow");
		const char *site = json_object_get_string_member(o, add ? "allow" : "unallow");
		JsonArray *allow = arr(conf, "allow");
		for (guint i = 0; i < json_array_get_length(allow); i++) {
			if (g_strcmp0(json_array_get_string_element(allow, i), site) == 0) {
				json_array_remove_element(allow, i);
				break;
			}
		}
		if (add) {
			json_array_add_string_element(allow, site);
		}
		lists_changed = true;
	}
	if (json_object_get_boolean_member_with_default(o, "reset", FALSE)) {
		json_object_set_int_member(conf, "total", 0);
		json_object_set_object_member(conf, "sites", json_object_new());
		JsonArray *lists = arr(conf, "lists");
		for (guint i = 0; i < json_array_get_length(lists); i++) {
			json_object_remove_member(json_array_get_object_element(lists, i), "blocked");
		}
	}
	g_object_unref(p);
	dirty = true;
	if (lists_changed) {
		rebuild();
		wg_adblock_update(false); /* a list just chosen and not yet fetched */
	}
	wg_adblock_save();
	wg_dbus_changed("adblock");
	return true;
}

static gboolean on_check(gpointer data) {
	wg_adblock_update(false);
	return G_SOURCE_CONTINUE;
}

void wg_adblock_init(const char *state) {
	dir = g_strdup(state);
	path = g_build_filename(state, "adblock.json", NULL);
	char *lists = g_build_filename(state, "lists", NULL);
	g_mkdir_with_parents(lists, 0700);
	g_free(lists);
	blocked = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	excepted = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	JsonParser *p = json_parser_new();
	if (json_parser_load_from_file(p, path, NULL) && JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))) {
		conf = json_object_ref(json_node_get_object(json_parser_get_root(p)));
	} else {
		conf = json_object_new();
		json_object_set_boolean_member(conf, "enabled", FALSE);
	}
	g_object_unref(p);
	/* The known lists, each once; the AdGuard DNS filter chosen at first
	 * (few mistakes, made for blocking by name). */
	for (guint i = 0; i < G_N_ELEMENTS(KNOWN); i++) {
		JsonObject *l = list_by_id(KNOWN[i].id);
		if (!l) {
			l = json_object_new();
			json_object_set_string_member(l, "id", KNOWN[i].id);
			json_object_set_boolean_member(l, "enabled", i == 0);
			json_array_add_object_element(arr(conf, "lists"), l);
		}
		json_object_set_string_member(l, "name", KNOWN[i].name);
		json_object_set_string_member(l, "url", KNOWN[i].url);
	}
	rebuild();
	wg_adblock_save();
	g_timeout_add_seconds(20, on_check, NULL); /* once the network is up */
	g_timeout_add_seconds(6 * 3600, on_check, NULL);
}
