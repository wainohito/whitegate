/* What is allowed: the mode, and a rule per program (outgoing) and per
 * service (incoming), kept in rules.json in the state directory.
 *
 *   { "mode": "off" | "log" | "inbound" | "normal" | "hard",
 *     "last_mode": the mode to go back to when turned on again,
 *     "apps": { APP: { "net": "internet" | "lan" | "none",
 *                      "ask": false,          // each new place asked
 *                      "hosts": { HOST: "allow" | "deny" } } },
 *     "services": { SERVICE: { "accept": "any" | "lan" | "ask" | "none",
 *                              "peers": { IP: EXPIRES } } } }
 *
 * A peer's EXPIRES is a Unix time, 0 for always, -1 for refused.
 *
 * APP and SERVICE are what records group by (a program's path, a systemd
 * unit, "package:apt"); a rule may also name a Debian package
 * ("package:firefox-esr"), which then covers every program in it.
 *
 * The first start (no rules.json) begins protecting at once, with the
 * rules the system ships: every *.json in DEFAULTS_DIR (the base system's
 * from WhiteGate, the desktop's own apps from the desktop's package), then
 * /etc/whitegate/defaults.d, in name order, the same form as rules.json
 * (a "mode" there is the one to begin with, "normal" without one).
 *
 * "inbound": everything may go out (recorded), and what comes in is decided
 * by the services' rules, without asking.
 *
 * Not kept: allowances for a while ("whitegatectl allow firefox 30m"), a
 * pause, and whether anyone is at the desktop to be asked. In normal mode,
 * with no desktop session (before login, a console only), nothing is
 * stopped, only recorded: no one could answer a question. */
#include "wg.h"

#include <string.h>
#include <time.h>

#ifndef WG_LOCAL_DEFAULTS_DIR
#define WG_LOCAL_DEFAULTS_DIR "/etc/whitegate/defaults.d"
#endif

static char *path;
static JsonObject *root;
static GHashTable *temporary; /* name -> Unix time it ends */
static gint64 paused_until;
static guint agents;          /* desktop sessions able to ask */

static JsonObject *member_object(JsonObject *o, const char *name) {
	if (!json_object_has_member(o, name) ||
			!JSON_NODE_HOLDS_OBJECT(json_object_get_member(o, name))) {
		json_object_set_object_member(o, name, json_object_new());
	}
	return json_object_get_object_member(o, name);
}

/* g_ptr_array_sort's compare gets pointers to the elements (GLib 2.74,
 * Debian 12, has no g_ptr_array_sort_values). */
static gint compare_names(gconstpointer a, gconstpointer b) {
	return g_strcmp0(*(const char *const *)a, *(const char *const *)b);
}

bool wg_rules_valid_mode(const char *m) {
	return strcmp(m, "off") == 0 || strcmp(m, "log") == 0 || strcmp(m, "inbound") == 0 ||
		strcmp(m, "normal") == 0 || strcmp(m, "hard") == 0;
}

/* Each file's rules over the ones before (a later file may change one). */
static void load_defaults(const char *dir) {
	GDir *d = g_dir_open(dir, 0, NULL);
	if (!d) {
		return;
	}
	GPtrArray *names = g_ptr_array_new_with_free_func(g_free);
	const char *f;
	while ((f = g_dir_read_name(d))) {
		if (g_str_has_suffix(f, ".json")) {
			g_ptr_array_add(names, g_strdup(f));
		}
	}
	g_dir_close(d);
	g_ptr_array_sort(names, compare_names);
	for (guint i = 0; i < names->len; i++) {
		char *file = g_build_filename(dir, names->pdata[i], NULL);
		JsonParser *parser = json_parser_new();
		GError *err = NULL;
		if (json_parser_load_from_file(parser, file, &err) && JSON_NODE_HOLDS_OBJECT(json_parser_get_root(parser))) {
			JsonObject *o = json_node_get_object(json_parser_get_root(parser));
			const char *mode = json_object_get_string_member_with_default(o, "mode", "");
			if (wg_rules_valid_mode(mode)) {
				json_object_set_string_member(root, "mode", mode);
			}
			const char *kinds[] = { "apps", "services" };
			for (int k = 0; k < 2; k++) {
				if (!json_object_has_member(o, kinds[k])) {
					continue;
				}
				JsonObject *from = json_object_get_object_member(o, kinds[k]);
				JsonObject *to = member_object(root, kinds[k]);
				GList *members = json_object_get_members(from);
				for (GList *m = members; m; m = m->next) {
					json_object_set_member(to, m->data, json_node_copy(json_object_get_member(from, m->data)));
				}
				g_list_free(members);
			}
		} else {
			g_warning("default rules %s: %s", file, err ? err->message : "not an object");
		}
		g_clear_error(&err);
		g_object_unref(parser);
		g_free(file);
	}
	g_ptr_array_free(names, TRUE);
}

void wg_rules_init(const char *dir) {
	path = g_build_filename(dir, "rules.json", NULL);
	JsonParser *parser = json_parser_new();
	if (json_parser_load_from_file(parser, path, NULL)) {
		JsonNode *n = json_parser_get_root(parser);
		if (n && JSON_NODE_HOLDS_OBJECT(n)) {
			root = json_object_ref(json_node_get_object(n));
		}
	}
	g_object_unref(parser);
	temporary = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	if (!root) {
		/* The first start: protecting, with the shipped rules. */
		root = json_object_new();
		json_object_set_string_member(root, "mode", "normal");
		load_defaults(WG_DEFAULTS_DIR);
		load_defaults(WG_LOCAL_DEFAULTS_DIR);
		member_object(root, "apps");
		member_object(root, "services");
		wg_rules_save();
		g_message("first start: %s mode with the shipped rules", wg_rules_mode());
	}
	if (!json_object_has_member(root, "mode")) {
		json_object_set_string_member(root, "mode", "log");
	}
	member_object(root, "apps");
	member_object(root, "services");
}

void wg_rules_save(void) {
	JsonNode *n = json_node_new(JSON_NODE_OBJECT);
	json_node_set_object(n, root);
	JsonGenerator *g = json_generator_new();
	json_generator_set_pretty(g, TRUE);
	json_generator_set_root(g, n);
	char *s = json_generator_to_data(g, NULL);
	GError *err = NULL;
	if (!g_file_set_contents_full(path, s, -1, G_FILE_SET_CONTENTS_CONSISTENT, 0600, &err)) {
		g_warning("could not save %s: %s", path, err->message);
		g_error_free(err);
	}
	g_free(s);
	g_object_unref(g);
	json_node_free(n);
}

const char *wg_rules_mode(void) {
	return json_object_get_string_member_with_default(root, "mode", "log");
}

void wg_rules_set_mode(const char *mode) {
	const char *was = wg_rules_mode();
	if (strcmp(mode, "off") == 0 && strcmp(was, "off") != 0) {
		json_object_set_string_member(root, "last_mode", was);
	}
	json_object_set_string_member(root, "mode", mode);
}

/* Turned on again: the mode it had (protecting, if it never had one). */
const char *wg_rules_last_mode(void) {
	return json_object_get_string_member_with_default(root, "last_mode", "normal");
}

void wg_rules_set_agents(guint n) {
	agents = n;
}

guint wg_rules_agents(void) {
	return agents;
}

void wg_rules_pause(guint seconds) {
	paused_until = seconds ? (gint64)time(NULL) + seconds : 0;
}

gint64 wg_rules_paused_until(void) {
	return paused_until > (gint64)time(NULL) ? paused_until : 0;
}

/* "firefox", "/usr/bin/curl", "package:wget", "ssh.service": allowed
 * (outgoing, or incoming for a service) for a while; 0 seconds ends it. */
void wg_rules_allow_for(const char *name, guint seconds) {
	if (seconds) {
		g_hash_table_replace(temporary, g_strdup(name), GSIZE_TO_POINTER((gsize)time(NULL) + seconds));
	} else {
		g_hash_table_remove(temporary, name);
	}
}

/* What is allowed for a while, as JSON: {name: ends}. */
char *wg_rules_temporary_json(void) {
	JsonBuilder *b = json_builder_new();
	json_builder_begin_object(b);
	GHashTableIter it;
	gpointer k, v;
	g_hash_table_iter_init(&it, temporary);
	while (g_hash_table_iter_next(&it, &k, &v)) {
		if (GPOINTER_TO_SIZE(v) > (gsize)time(NULL)) {
			json_builder_set_member_name(b, k);
			json_builder_add_int_value(b, (gint64)GPOINTER_TO_SIZE(v));
		}
	}
	json_builder_end_object(b);
	return wg_json_finish(b);
}

static bool temporarily(const WgProc *p) {
	if (!p || g_hash_table_size(temporary) == 0) {
		return false;
	}
	char *base = p->exe ? g_path_get_basename(p->exe) : NULL;
	char *pkg = p->package ? g_strdup_printf("package:%s", p->package) : NULL;
	const char *names[] = { p->app_id, p->exe, base, p->comm, p->unit, p->package, pkg, p->desktop };
	bool hit = false;
	for (guint i = 0; i < G_N_ELEMENTS(names) && !hit; i++) {
		gpointer until = names[i] ? g_hash_table_lookup(temporary, names[i]) : NULL;
		hit = until && GPOINTER_TO_SIZE(until) > (gsize)time(NULL);
	}
	g_free(base);
	g_free(pkg);
	return hit;
}

/* Not stopping anything now: off or log mode, or paused. (Normal mode with
 * no one at a desktop to ask, before login or on a console only, decides
 * like strict mode: what the rules allow passes, the rest is stopped.) */
static bool resting(void) {
	const char *mode = wg_rules_mode();
	return strcmp(mode, "off") == 0 || strcmp(mode, "log") == 0 || wg_rules_paused_until();
}

bool wg_rules_resting(void) {
	return resting();
}

char *wg_rules_json(void) {
	JsonNode *n = json_node_new(JSON_NODE_OBJECT);
	json_node_set_object(n, root);
	JsonGenerator *g = json_generator_new();
	json_generator_set_root(g, n);
	char *s = json_generator_to_data(g, NULL);
	g_object_unref(g);
	json_node_free(n);
	return s;
}

JsonObject *wg_rules_app(const char *app, bool create) {
	JsonObject *apps = member_object(root, "apps");
	if (!json_object_has_member(apps, app)) {
		if (!create) {
			return NULL;
		}
		JsonObject *o = json_object_new();
		json_object_set_string_member(o, "net", "internet");
		json_object_set_boolean_member(o, "ask", FALSE);
		json_object_set_object_member(apps, app, o);
	}
	return json_object_get_object_member(apps, app);
}

/* A program's rule: by what it is grouped by, else by its package. */
static JsonObject *find(const char *kind, const WgProc *p) {
	JsonObject *all = member_object(root, kind);
	if (json_object_has_member(all, p->app_id)) {
		return json_object_get_object_member(all, p->app_id);
	}
	if (p->package) {
		char *k = g_strdup_printf("package:%s", p->package);
		JsonObject *r = json_object_has_member(all, k) ? json_object_get_object_member(all, k) : NULL;
		g_free(k);
		return r;
	}
	return NULL;
}

JsonObject *wg_rules_find_app(const WgProc *p) {
	return find("apps", p);
}

JsonObject *wg_rules_service(const char *service, bool create) {
	JsonObject *services = member_object(root, "services");
	if (!json_object_has_member(services, service)) {
		if (!create) {
			return NULL;
		}
		JsonObject *o = json_object_new();
		json_object_set_string_member(o, "accept", "none");
		json_object_set_object_member(services, service, o);
	}
	return json_object_get_object_member(services, service);
}

void wg_rules_set_host(const char *app, const char *host, const char *verdict) {
	JsonObject *hosts = member_object(wg_rules_app(app, true), "hosts");
	if (!verdict || !*verdict) {
		json_object_remove_member(hosts, host);
	} else {
		json_object_set_string_member(hosts, host, verdict);
	}
}

void wg_rules_set_peer(const char *service, const char *ip, gint64 expires) {
	JsonObject *peers = member_object(wg_rules_service(service, true), "peers");
	json_object_set_int_member(peers, ip, expires);
}

void wg_rules_forget(const char *app) {
	json_object_remove_member(member_object(root, "apps"), app);
	json_object_remove_member(member_object(root, "services"), app);
}

/* ---- deciding ----------------------------------------------------------- */

/* Only what comes in is looked at. */
static bool inbound_only(void) {
	return strcmp(wg_rules_mode(), "inbound") == 0;
}

/* Refuse instead of asking: strict mode, only what comes in looked at, or
 * no desktop session to ask on */
static bool hard(void) {
	return strcmp(wg_rules_mode(), "hard") == 0 || inbound_only() || agents == 0;
}

WgVerdict wg_decide_out(const WgProc *p, const WgTuple *t, const char *host) {
	if (resting() || inbound_only() || temporarily(p)) {
		return WG_ALLOW;
	}
	JsonObject *rule = find("apps", p);
	if (!rule) {
		/* A program never allowed: asked about, or refused in strict mode. */
		return hard() ? WG_REJECT : WG_ASK;
	}
	const char *net = json_object_get_string_member_with_default(rule, "net", "internet");
	const bool lan = wg_addr_is_lan(t->family, t->remote);
	if (strcmp(net, "none") == 0) {
		return WG_REJECT;
	}
	if (strcmp(net, "lan") == 0) {
		return lan ? WG_ALLOW : WG_REJECT;
	}
	if (!json_object_get_boolean_member_with_default(rule, "ask", FALSE) || lan) {
		return WG_ALLOW;
	}
	/* Each new place on the Internet asked about. */
	char *ip = wg_addr_str(t->family, t->remote);
	const char *key = host && *host ? host : ip;
	JsonObject *hosts = json_object_has_member(rule, "hosts")
		? json_object_get_object_member(rule, "hosts") : NULL;
	const char *v = hosts && json_object_has_member(hosts, key)
		? json_object_get_string_member_with_default(hosts, key, "") : "";
	if (!*v && hosts) {
		/* A browser's answer covers the whole site: *.yahoo.co.jp. */
		char *site = wg_place_rule(p, host, ip);
		if (json_object_has_member(hosts, site)) {
			v = json_object_get_string_member_with_default(hosts, site, "");
		}
		g_free(site);
	}
	g_free(ip);
	if (strcmp(v, "allow") == 0) {
		return WG_ALLOW;
	}
	if (strcmp(v, "deny") == 0) {
		return WG_REJECT;
	}
	return hard() ? WG_REJECT : WG_ASK;
}

WgVerdict wg_decide_in(const WgProc *service, const WgTuple *t) {
	if (resting() || !service || temporarily(service)) {
		return WG_ALLOW; /* (nothing listening: the system answers as usual) */
	}
	JsonObject *rule = find("services", service);
	if (!rule) {
		/* A service that started waiting after protection began: refused,
		 * until it is allowed in WhiteGate. */
		rule = wg_rules_service(service->app_id, true);
		wg_rules_save();
		wg_dbus_changed("rules");
	}
	const char *accept = json_object_get_string_member_with_default(rule, "accept", "none");
	const bool lan = wg_addr_is_lan(t->family, t->remote);
	if (strcmp(accept, "any") == 0) {
		return WG_ALLOW;
	}
	if (strcmp(accept, "lan") == 0) {
		return lan ? WG_ALLOW : WG_REJECT;
	}
	if (strcmp(accept, "ask") != 0) {
		return WG_REJECT;
	}
	char *ip = wg_addr_str(t->family, t->remote);
	JsonObject *peers = json_object_has_member(rule, "peers")
		? json_object_get_object_member(rule, "peers") : NULL;
	WgVerdict v = hard() ? WG_REJECT : WG_ASK;
	if (peers && json_object_has_member(peers, ip)) {
		const gint64 expires = json_object_get_int_member(peers, ip);
		if (expires == 0 || expires > (gint64)time(NULL)) {
			v = WG_ALLOW;
		} else if (expires < 0) {
			v = WG_REJECT;
		}
	}
	g_free(ip);
	return v;
}
