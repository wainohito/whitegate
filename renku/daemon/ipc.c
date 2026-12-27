/* whitegated's interface on RenkuOS: the methods and signals of the Debian
 * version's D-Bus interface (dbus.c), over ports (renku/common/wgipc.h).
 *
 * Who may change WhiteGate: every program runs as root on RenkuOS, so
 * being root says nothing. A change is taken only from WhiteGate's own
 * programs (its window, the Deskbar icon, whitegatectl), told apart by the
 * file the asking team runs, and from programs listed one path a line in
 * trusted-programs in the settings directory. A program that wants to can
 * still stop whitegated, or the kernel module: WhiteGate on RenkuOS keeps
 * an eye on programs, it doesn't hold off malware. */
#include "wg.h"

#include "../common/wgipc.h"

#include <image.h>
#include <net_stat.h>
#include <string.h>
#include <time.h>

typedef struct {
	int32 code;
	ssize_t size;
	char data[];
} PortMessage;

typedef struct {
	port_id port;
	bool agent;
} Watcher;

static port_id daemon_port = -1;
static GHashTable *watchers; /* port -> Watcher */
static gint64 started;
static char *trusted_file;

const char *wg_mode(void) {
	return wg_rules_mode();
}

/* ---- replies and events ---------------------------------------------- */

/* A whole reply: cut into pieces, the last one marked. A client that
 * doesn't read is given up on after a second. */
static void reply(port_id to, int32 last_code, const char *text) {
	size_t len = text ? strlen(text) : 0;
	size_t off = 0;
	while (len - off > WG_MSG_CHUNK) {
		if (write_port_etc(to, WG_MSG_PART, text + off, WG_MSG_CHUNK, B_RELATIVE_TIMEOUT, 1000000) != B_OK) {
			return;
		}
		off += WG_MSG_CHUNK;
	}
	write_port_etc(to, last_code, text ? text + off : "", len - off, B_RELATIVE_TIMEOUT, 1000000);
}

static void reply_error(port_id to, const char *error, const char *message) {
	JsonBuilder *b = json_builder_new();
	json_builder_begin_object(b);
	json_builder_set_member_name(b, "error");
	json_builder_add_string_value(b, error);
	json_builder_set_member_name(b, "message");
	json_builder_add_string_value(b, message);
	json_builder_end_object(b);
	char *s = wg_json_finish(b);
	reply(to, WG_MSG_ERROR, s);
	g_free(s);
}

static void count_agents(void) {
	guint n = 0;
	GHashTableIter it;
	gpointer k, v;
	g_hash_table_iter_init(&it, watchers);
	while (g_hash_table_iter_next(&it, &k, &v)) {
		n += ((Watcher *)v)->agent;
	}
	if (n != wg_rules_agents()) {
		wg_rules_set_agents(n);
		g_message("%u desktop agent(s)", n);
		wg_dbus_changed("mode");
	}
}

static void emit(const char *signal, JsonNode *arg) {
	JsonBuilder *b = json_builder_new();
	json_builder_begin_object(b);
	json_builder_set_member_name(b, "signal");
	json_builder_add_string_value(b, signal);
	json_builder_set_member_name(b, "arg");
	json_builder_add_value(b, arg);
	json_builder_end_object(b);
	char *s = wg_json_finish(b);
	bool gone = false;
	GHashTableIter it;
	gpointer k, v;
	g_hash_table_iter_init(&it, watchers);
	while (g_hash_table_iter_next(&it, &k, &v)) {
		const port_id to = ((Watcher *)v)->port;
		if (write_port_etc(to, WG_MSG_EVENT, s, strlen(s), B_RELATIVE_TIMEOUT, 0) == B_BAD_PORT_ID) {
			g_hash_table_iter_remove(&it);
			gone = true;
		}
	}
	g_free(s);
	if (gone) {
		count_agents();
	}
}

static JsonNode *string_node(const char *s) {
	JsonNode *n = json_node_new(JSON_NODE_VALUE);
	json_node_set_string(n, s);
	return n;
}

void wg_dbus_changed(const char *what) {
	if (strcmp(what, "rules") == 0 || strcmp(what, "mode") == 0) {
		/* What the kernel keeps was decided by the rules and the mode
		 * as they were. */
		wg_policy_flush();
	}
	if (watchers) {
		emit("Changed", string_node(what));
	}
}

void wg_dbus_ask(const char *json) {
	JsonParser *p = json_parser_new();
	if (json_parser_load_from_data(p, json, -1, NULL)) {
		emit("Ask", json_node_copy(json_parser_get_root(p)));
	}
	g_object_unref(p);
}

void wg_dbus_ask_done(guint id) {
	JsonNode *n = json_node_new(JSON_NODE_VALUE);
	json_node_set_int(n, id);
	emit("AskDone", n);
}

/* Watchers whose team quit: noticed even when there is nothing to tell. */
static gboolean check_watchers(gpointer data) {
	bool gone = false;
	GHashTableIter it;
	gpointer k, v;
	g_hash_table_iter_init(&it, watchers);
	while (g_hash_table_iter_next(&it, &k, &v)) {
		port_info info;
		if (get_port_info(((Watcher *)v)->port, &info) != B_OK) {
			g_hash_table_iter_remove(&it);
			gone = true;
		}
	}
	if (gone) {
		count_agents();
	}
	return G_SOURCE_CONTINUE;
}

/* ---- status and sockets (as dbus.c) ---------------------------------- */

static char *status_json(void) {
	JsonBuilder *b = json_builder_new();
	json_builder_begin_object(b);
	json_builder_set_member_name(b, "mode");
	json_builder_add_string_value(b, wg_mode());
	json_builder_set_member_name(b, "since");
	json_builder_add_int_value(b, started);
	json_builder_set_member_name(b, "names");
	json_builder_add_int_value(b, (gint64)wg_dns_count());
	json_builder_set_member_name(b, "version");
	json_builder_add_string_value(b, WG_VERSION);
	json_builder_set_member_name(b, "desktops");
	json_builder_add_int_value(b, wg_rules_agents());
	json_builder_set_member_name(b, "resting");
	json_builder_add_boolean_value(b, wg_rules_resting());
	json_builder_set_member_name(b, "paused_until");
	json_builder_add_int_value(b, wg_rules_paused_until());
	json_builder_set_member_name(b, "policy");
	json_builder_add_string_value(b, wg_policy_state());
	char *temp = wg_rules_temporary_json();
	JsonParser *tp = json_parser_new();
	if (json_parser_load_from_data(tp, temp, -1, NULL)) {
		json_builder_set_member_name(b, "allowed_for_now");
		json_builder_add_value(b, json_node_copy(json_parser_get_root(tp)));
	}
	g_object_unref(tp);
	g_free(temp);
	json_builder_end_object(b);
	return wg_json_finish(b);
}

/* One program per team, looked up once per answer. */
static WgProc *proc_cached(GHashTable *cache, team_id team) {
	WgProc *p = g_hash_table_lookup(cache, GINT_TO_POINTER(team));
	if (!p) {
		p = wg_proc_for_team(team);
		if (!p) {
			p = wg_proc_unknown(0, false);
		}
		g_hash_table_insert(cache, GINT_TO_POINTER(team), p);
	}
	return p;
}

static void sock_member(JsonBuilder *b, const WgSock *s, WgProc *p, bool listener) {
	json_builder_begin_object(b);
	wg_proc_to_json(p, b);
	json_builder_set_member_name(b, "proto");
	json_builder_add_string_value(b, wg_proto_name(s->t.proto));
	char *local = wg_addr_str(s->t.family, s->t.local);
	json_builder_set_member_name(b, "local");
	json_builder_add_string_value(b, local);
	g_free(local);
	json_builder_set_member_name(b, "lport");
	json_builder_add_int_value(b, s->t.lport);
	if (listener) {
		/* Who can reach it: only this computer, or others too. */
		json_builder_set_member_name(b, "reach");
		json_builder_add_string_value(b,
			wg_addr_is_loopback(s->t.family, s->t.local) ? "local" : "network");
	} else {
		char *remote = wg_addr_str(s->t.family, s->t.remote);
		json_builder_set_member_name(b, "ip");
		json_builder_add_string_value(b, remote);
		g_free(remote);
		json_builder_set_member_name(b, "port");
		json_builder_add_int_value(b, s->t.rport);
		const char *host = wg_dns_name(s->t.family, s->t.remote);
		if (host) {
			json_builder_set_member_name(b, "host");
			json_builder_add_string_value(b, host);
		}
		json_builder_set_member_name(b, "lan");
		json_builder_add_boolean_value(b, wg_addr_is_lan(s->t.family, s->t.remote));
		json_builder_set_member_name(b, "state");
		json_builder_add_string_value(b, strcmp(s->state, "syn-sent") == 0 ? "connecting" : "open");
	}
	json_builder_end_object(b);
}

static char *sockets_json(bool listeners) {
	GHashTable *cache = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL,
		(GDestroyNotify)wg_proc_free);
	JsonBuilder *b = json_builder_new();
	json_builder_begin_array(b);
	GArray *socks = wg_sock_dump(listeners);
	for (guint i = 0; i < socks->len; i++) {
		const WgSock *s = &g_array_index(socks, WgSock, i);
		if (!listeners && wg_addr_is_loopback(s->t.family, s->t.remote)) {
			continue; /* inside this computer */
		}
		sock_member(b, s, proc_cached(cache, s->team), listeners);
	}
	g_array_free(socks, TRUE);
	json_builder_end_array(b);
	g_hash_table_destroy(cache);
	return wg_json_finish(b);
}

/* ---- who may change WhiteGate ---------------------------------------- */

static char *team_program(team_id team) {
	image_info image;
	int32 cookie = 0;
	while (get_next_image_info(team, &cookie, &image) == B_OK) {
		if (image.type == B_APP_IMAGE) {
			return g_strdup(image.name);
		}
	}
	return NULL;
}

static bool listed_in(const char *file, const char *exe) {
	char *text = NULL;
	if (!g_file_get_contents(file, &text, NULL, NULL)) {
		return false;
	}
	char **lines = g_strsplit(text, "\n", -1);
	bool ok = false;
	for (char **l = lines; *l && !ok; l++) {
		g_strstrip(*l);
		ok = **l == '/' && strcmp(exe, *l) == 0;
	}
	g_strfreev(lines);
	g_free(text);
	return ok;
}

static bool may_change(team_id team) {
	char *exe = team_program(team);
	if (!exe) {
		return false;
	}
	/* WhiteGate's own: its window and whitegatectl, and Deskbar, which
	 * runs the status icon (a replicant). Installed as a package or by
	 * hand (non-packaged). */
	static const char *const builtin[] = {
		"/boot/system/apps/WhiteGate", "/boot/system/non-packaged/apps/WhiteGate",
		"/boot/system/bin/whitegatectl", "/boot/system/non-packaged/bin/whitegatectl",
		"/boot/system/Deskbar",
	};
	bool ok = false;
	for (guint i = 0; i < G_N_ELEMENTS(builtin) && !ok; i++) {
		ok = strcmp(exe, builtin[i]) == 0;
	}
	if (!ok) {
		ok = listed_in(trusted_file, exe);
	}
	if (!ok) {
		g_message("refused a change from %s (team %d): not one of WhiteGate's programs", exe, (int)team);
	}
	g_free(exe);
	return ok;
}

/* ---- methods (as dbus.c) --------------------------------------------- */

static bool valid_mode(const char *m) {
	return strcmp(m, "off") == 0 || strcmp(m, "log") == 0 || strcmp(m, "normal") == 0 || strcmp(m, "hard") == 0;
}

static void set_mode(const char *mode) {
	wg_rules_set_mode(mode);
	wg_rules_save();
	wg_policy_apply(mode);
	wg_dbus_changed("mode");
	g_message("now in %s mode", mode);
}

/* Starting to protect: the rules made from what was seen in log mode
 * (see dbus.c). */
static void start_protection(const char *mode) {
	JsonParser *parser = json_parser_new();
	char *log = wg_store_json();
	if (json_parser_load_from_data(parser, log, -1, NULL)) {
		JsonArray *a = json_node_get_array(json_parser_get_root(parser));
		for (guint i = 0; i < json_array_get_length(a); i++) {
			JsonObject *r = json_array_get_object_element(a, i);
			const char *app = json_object_get_string_member_with_default(r, "app", "");
			const char *dir = json_object_get_string_member_with_default(r, "dir", "out");
			const bool lan = json_object_get_boolean_member_with_default(r, "lan", FALSE);
			if (!*app || app[0] == '(') {
				continue; /* stand-ins: (unknown) */
			}
			if (strcmp(dir, "out") == 0) {
				const bool had = wg_rules_app(app, false) != NULL;
				JsonObject *rule = wg_rules_app(app, true);
				const char *net = json_object_get_string_member_with_default(rule, "net", "internet");
				if (!had) {
					json_object_set_string_member(rule, "net", lan ? "lan" : "internet");
				} else if (!lan && strcmp(net, "lan") == 0) {
					json_object_set_string_member(rule, "net", "internet");
				}
			} else {
				const bool had = wg_rules_service(app, false) != NULL;
				JsonObject *rule = wg_rules_service(app, true);
				const char *accept = json_object_get_string_member_with_default(rule, "accept", "none");
				if (!had || strcmp(accept, "none") == 0) {
					json_object_set_string_member(rule, "accept", lan ? "lan" : "any");
				} else if (!lan && strcmp(accept, "lan") == 0) {
					json_object_set_string_member(rule, "accept", "any");
				}
			}
		}
	}
	g_free(log);
	g_object_unref(parser);
	/* Services waiting now that no one has reached yet. */
	char *listeners = sockets_json(true);
	parser = json_parser_new();
	if (json_parser_load_from_data(parser, listeners, -1, NULL)) {
		JsonArray *a = json_node_get_array(json_parser_get_root(parser));
		for (guint i = 0; i < json_array_get_length(a); i++) {
			JsonObject *l = json_array_get_object_element(a, i);
			const char *app = json_object_get_string_member_with_default(l, "app", "");
			const char *reach = json_object_get_string_member_with_default(l, "reach", "local");
			if (!*app || app[0] == '(' || strcmp(reach, "network") != 0 || wg_rules_service(app, false)) {
				continue;
			}
			const gint64 port = json_object_get_int_member_with_default(l, "lport", 0);
			const bool basic = port == 5353 || port == 68 || port == 546 || port == 1900 ||
				port == 3702 || g_str_has_suffix(app, "/net_server");
			json_object_set_string_member(wg_rules_service(app, true), "accept", basic ? "lan" : "ask");
		}
	}
	g_free(listeners);
	g_object_unref(parser);
	/* In use right now from outside (a remote login): kept open. An
	 * accepted connection's socket is its service's. */
	char *now = sockets_json(false);
	parser = json_parser_new();
	if (json_parser_load_from_data(parser, now, -1, NULL)) {
		JsonArray *a = json_node_get_array(json_parser_get_root(parser));
		for (guint i = 0; i < json_array_get_length(a); i++) {
			JsonObject *c = json_array_get_object_element(a, i);
			const char *app = json_object_get_string_member_with_default(c, "app", NULL);
			JsonObject *rule = app ? wg_rules_service(app, false) : NULL;
			if (rule) {
				const char *accept = json_object_get_string_member_with_default(rule, "accept", "none");
				if (strcmp(accept, "none") == 0 || strcmp(accept, "ask") == 0) {
					const bool lan = json_object_get_boolean_member_with_default(c, "lan", FALSE);
					json_object_set_string_member(rule, "accept", lan ? "lan" : "any");
				}
			}
		}
	}
	g_free(now);
	g_object_unref(parser);
	set_mode(mode);
	wg_dbus_changed("rules");
}

static const char *arg_str(JsonArray *args, guint i) {
	if (!args || i >= json_array_get_length(args)) {
		return NULL;
	}
	JsonNode *n = json_array_get_element(args, i);
	return JSON_NODE_HOLDS_VALUE(n) && json_node_get_value_type(n) == G_TYPE_STRING
		? json_node_get_string(n) : NULL;
}

static gint64 arg_int(JsonArray *args, guint i, bool *ok) {
	if (!args || i >= json_array_get_length(args)) {
		*ok = false;
		return 0;
	}
	JsonNode *n = json_array_get_element(args, i);
	if (!JSON_NODE_HOLDS_VALUE(n)) {
		*ok = false;
		return 0;
	}
	const GType type = json_node_get_value_type(n);
	if (type == G_TYPE_INT64) {
		return json_node_get_int(n);
	}
	if (type == G_TYPE_BOOLEAN) {
		return json_node_get_boolean(n);
	}
	*ok = false;
	return 0;
}

static void add_watcher(port_id to, bool agent) {
	Watcher *w = g_hash_table_lookup(watchers, GINT_TO_POINTER(to));
	if (!w) {
		w = g_new0(Watcher, 1);
		w->port = to;
		g_hash_table_insert(watchers, GINT_TO_POINTER(to), w);
	}
	w->agent = w->agent || agent;
	count_agents();
}

static void handle(const char *method, JsonArray *args, team_id sender, port_id to) {
	static const char *const changes[] = { "ClearLog", "SetMode", "StartProtection", "SetAppRule",
		"SetHostRule", "SetServiceRule", "ForgetRule", "Answer", "SetAdblock", "UpdateAdblock",
		"SetEnabled", "Pause", "AllowFor", "RegisterAgent", "Quit", NULL };
	for (int i = 0; changes[i]; i++) {
		if (strcmp(method, changes[i]) == 0 && !may_change(sender)) {
			reply_error(to, "NotAllowed", "Only WhiteGate's own programs can change WhiteGate.");
			return;
		}
	}
	char *json = NULL;
	bool ok = true;
	const char *s0 = arg_str(args, 0), *s1 = arg_str(args, 1), *s2 = arg_str(args, 2);

	if (strcmp(method, "Watch") == 0 || strcmp(method, "RegisterAgent") == 0) {
		const port_id events = (port_id)arg_int(args, 0, &ok);
		port_info info;
		if (!ok || get_port_info(events, &info) != B_OK || info.team != sender) {
			reply_error(to, "Invalid", "The events port must be the caller's own.");
			return;
		}
		add_watcher(events, strcmp(method, "RegisterAgent") == 0);
	} else if (strcmp(method, "SetEnabled") == 0) {
		const bool on = arg_int(args, 0, &ok) != 0;
		if (ok && on != (strcmp(wg_rules_mode(), "off") != 0)) {
			set_mode(on ? wg_rules_last_mode() : "off");
		}
	} else if (strcmp(method, "Pause") == 0) {
		const gint64 seconds = arg_int(args, 0, &ok);
		if (ok) {
			wg_rules_pause(seconds);
			g_message(seconds ? "paused for %lld s" : "pause ended", (long long)seconds);
			wg_dbus_changed("mode");
		}
	} else if (strcmp(method, "AllowFor") == 0) {
		const gint64 seconds = arg_int(args, 1, &ok);
		if (ok && s0) {
			wg_rules_allow_for(s0, seconds);
			g_message("%s allowed for %lld s", s0, (long long)seconds);
			wg_dbus_changed("mode");
		} else {
			ok = false;
		}
	} else if (strcmp(method, "GetRules") == 0) {
		json = wg_rules_json();
	} else if (strcmp(method, "GetAdblock") == 0) {
		json = wg_adblock_json();
	} else if (strcmp(method, "UpdateAdblock") == 0) {
		wg_adblock_update(true);
	} else if (strcmp(method, "SetAdblock") == 0) {
		char *error = NULL;
		if (!s0 || !wg_adblock_set(s0, &error)) {
			reply_error(to, "Invalid", error ? error : "No change given.");
			g_free(error);
			return;
		}
	} else if (strcmp(method, "GetPending") == 0) {
		json = wg_queue_pending_json();
	} else if (strcmp(method, "SetMode") == 0 || strcmp(method, "StartProtection") == 0) {
		if (!s0 || !valid_mode(s0)) {
			reply_error(to, "Invalid", "No such mode.");
			return;
		}
		if (strcmp(method, "StartProtection") == 0 && strcmp(s0, "log") != 0) {
			start_protection(s0);
		} else {
			set_mode(s0);
		}
	} else if (strcmp(method, "SetAppRule") == 0) {
		JsonParser *p = json_parser_new();
		if (!s0 || !s1 || !json_parser_load_from_data(p, s1, -1, NULL) ||
				!JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))) {
			g_object_unref(p);
			reply_error(to, "Invalid", "The rule isn't JSON.");
			return;
		}
		JsonObject *o = json_node_get_object(json_parser_get_root(p));
		JsonObject *r = wg_rules_app(s0, true);
		if (json_object_has_member(o, "net")) {
			json_object_set_string_member(r, "net", json_object_get_string_member(o, "net"));
		}
		if (json_object_has_member(o, "ask")) {
			json_object_set_boolean_member(r, "ask", json_object_get_boolean_member(o, "ask"));
		}
		g_object_unref(p);
		wg_rules_save();
		wg_dbus_changed("rules");
	} else if (strcmp(method, "SetHostRule") == 0) {
		if (!s0 || !s1 || !s2) {
			ok = false;
		} else {
			wg_rules_set_host(s0, s1, s2);
			wg_rules_save();
			wg_dbus_changed("rules");
		}
	} else if (strcmp(method, "SetServiceRule") == 0) {
		if (!s0 || !s1) {
			ok = false;
		} else {
			json_object_set_string_member(wg_rules_service(s0, true), "accept", s1);
			wg_rules_save();
			wg_dbus_changed("rules");
		}
	} else if (strcmp(method, "ForgetRule") == 0) {
		if (!s0) {
			ok = false;
		} else {
			wg_rules_forget(s0);
			wg_rules_save();
			wg_dbus_changed("rules");
		}
	} else if (strcmp(method, "Answer") == 0) {
		const gint64 id = arg_int(args, 0, &ok);
		char *error = NULL;
		if (ok && s1 && !wg_queue_answer((guint)id, s1, &error)) {
			reply_error(to, "Invalid", error);
			g_free(error);
			return;
		}
		ok = ok && s1;
	} else if (strcmp(method, "GetStatus") == 0) {
		json = status_json();
	} else if (strcmp(method, "GetLog") == 0) {
		json = wg_store_json();
	} else if (strcmp(method, "GetConnections") == 0) {
		json = sockets_json(false);
	} else if (strcmp(method, "GetListeners") == 0) {
		json = sockets_json(true);
	} else if (strcmp(method, "Quit") == 0) {
		wg_quit();
	} else if (strcmp(method, "ClearLog") == 0) {
		wg_store_clear();
		wg_dbus_changed("log");
	} else {
		reply_error(to, "Unknown", "No such method.");
		return;
	}
	if (!ok) {
		reply_error(to, "Invalid", "Wrong arguments.");
	} else {
		reply(to, WG_MSG_REPLY, json);
	}
	g_free(json);
}

static gboolean on_request(gpointer data) {
	PortMessage *m = data;
	if (m->code != WG_MSG_REQUEST) {
		return G_SOURCE_REMOVE;
	}
	JsonParser *p = json_parser_new();
	if (!json_parser_load_from_data(p, m->data, m->size, NULL) ||
			!JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))) {
		g_object_unref(p);
		return G_SOURCE_REMOVE; /* nowhere to answer */
	}
	JsonObject *o = json_node_get_object(json_parser_get_root(p));
	const port_id to = (port_id)json_object_get_int_member_with_default(o, "reply", -1);
	const char *method = json_object_get_string_member_with_default(o, "method", "");
	JsonArray *args = json_object_has_member(o, "args") &&
		JSON_NODE_HOLDS_ARRAY(json_object_get_member(o, "args"))
		? json_object_get_array_member(o, "args") : NULL;
	/* The asking team is the reply port's owner. */
	port_info info;
	if (get_port_info(to, &info) == B_OK) {
		handle(method, args, info.team, to);
	}
	g_object_unref(p);
	return G_SOURCE_REMOVE;
}

static int32 read_requests(void *data) {
	for (;;) {
		const ssize_t size = port_buffer_size(daemon_port);
		if (size < 0) {
			return 0;
		}
		PortMessage *m = g_malloc(sizeof(PortMessage) + size + 1);
		m->size = read_port(daemon_port, &m->code, m->data, size);
		if (m->size < 0) {
			g_free(m);
			continue;
		}
		m->data[m->size] = 0;
		g_main_context_invoke_full(NULL, G_PRIORITY_DEFAULT, on_request, m, g_free);
	}
}

bool wg_ipc_init(void) {
	started = g_get_real_time() / G_USEC_PER_SEC;
	watchers = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
	trusted_file = g_build_filename(g_getenv("WG_SETTINGS") ? g_getenv("WG_SETTINGS")
		: "/boot/system/settings/whitegate", "trusted-programs", NULL);
	if (find_port(WG_DAEMON_PORT_NAME) >= 0) {
		g_warning("another whitegated is running");
		return false;
	}
	daemon_port = create_port(256, WG_DAEMON_PORT_NAME);
	const thread_id reader = daemon_port < 0 ? -1
		: spawn_thread(read_requests, "requests", B_NORMAL_PRIORITY, NULL);
	if (reader < 0 || resume_thread(reader) != B_OK) {
		g_warning("could not open WhiteGate's port");
		return false;
	}
	g_timeout_add_seconds(2, check_watchers, NULL);
	return true;
}
