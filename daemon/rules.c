/* What is allowed: the mode, and a rule per program (outgoing) and per
 * service (incoming), kept in rules.json in the state directory.
 *
 *   { "mode": "log" | "normal" | "hard",
 *     "apps": { APP: { "net": "internet" | "lan" | "none",
 *                      "ask": false,          // each new place asked
 *                      "hosts": { HOST: "allow" | "deny" } } },
 *     "services": { SERVICE: { "accept": "any" | "lan" | "ask" | "none",
 *                              "peers": { IP: EXPIRES } } } }
 *
 * A peer's EXPIRES is a Unix time, 0 for always, -1 for refused. */
#include "wg.h"

#include <string.h>
#include <time.h>

static char *path;
static JsonObject *root;

static JsonObject *member_object(JsonObject *o, const char *name) {
	if (!json_object_has_member(o, name) ||
			!JSON_NODE_HOLDS_OBJECT(json_object_get_member(o, name))) {
		json_object_set_object_member(o, name, json_object_new());
	}
	return json_object_get_object_member(o, name);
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
	if (!root) {
		root = json_object_new(); /* the first start: log mode */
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
	json_object_set_string_member(root, "mode", mode);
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

static bool hard(void) {
	return strcmp(wg_rules_mode(), "hard") == 0;
}

WgVerdict wg_decide_out(const WgProc *p, const WgTuple *t, const char *host) {
	if (strcmp(wg_rules_mode(), "log") == 0) {
		return WG_ALLOW;
	}
	JsonObject *rule = wg_rules_app(p->app_id, false);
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
	if (strcmp(wg_rules_mode(), "log") == 0 || !service) {
		return WG_ALLOW; /* nothing listens: the system answers as usual */
	}
	JsonObject *rule = wg_rules_service(service->app_id, false);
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
