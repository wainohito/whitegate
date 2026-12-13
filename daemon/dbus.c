/* org.whitegate.Daemon1 on the system bus: what the settings app and the
 * menu bar ask. Answers are JSON strings, so a UI in any toolkit can read
 * them. */
#include "wg.h"

#include <gio/gio.h>
#include <grp.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pwd.h>
#include <string.h>
#include <sys/socket.h>
#ifndef __linux__
#include "bsd.h"
#endif

static const char XML[] =
	"<node>"
	" <interface name='org.whitegate.Daemon1'>"
	"  <method name='GetStatus'><arg type='s' direction='out'/></method>"
	"  <method name='GetLog'><arg type='s' direction='out'/></method>"
	"  <method name='GetConnections'><arg type='s' direction='out'/></method>"
	"  <method name='GetListeners'><arg type='s' direction='out'/></method>"
	"  <method name='ClearLog'/>"
	"  <method name='GetRules'><arg type='s' direction='out'/></method>"
	"  <method name='SetMode'><arg type='s' direction='in'/></method>"
	"  <method name='StartProtection'><arg type='s' direction='in'/></method>"
	"  <method name='SetAppRule'><arg type='s' direction='in'/><arg type='s' direction='in'/></method>"
	"  <method name='SetHostRule'><arg type='s' direction='in'/><arg type='s' direction='in'/><arg type='s' direction='in'/></method>"
	"  <method name='SetServiceRule'><arg type='s' direction='in'/><arg type='s' direction='in'/></method>"
	"  <method name='ForgetRule'><arg type='s' direction='in'/></method>"
	"  <method name='GetPending'><arg type='s' direction='out'/></method>"
	"  <method name='Answer'><arg type='u' direction='in'/><arg type='s' direction='in'/></method>"
	"  <method name='GetAdblock'><arg type='s' direction='out'/></method>"
	"  <method name='SetAdblock'><arg type='s' direction='in'/></method>"
	"  <method name='UpdateAdblock'/>"
	"  <method name='SetEnabled'><arg type='b' direction='in'/></method>"
	"  <method name='Pause'><arg type='u' direction='in'/></method>"
	"  <method name='AllowFor'><arg type='s' direction='in'/><arg type='u' direction='in'/></method>"
	"  <method name='RegisterAgent'/>"
	"  <method name='GetTraffic'><arg type='s' direction='in'/><arg type='s' direction='out'/></method>"
	"  <method name='GetTrafficSeries'><arg type='s' direction='in'/><arg type='s' direction='out'/></method>"
	/* What the person had an AI explain about a program: GetNotes, and
	 * SaveNote(app, answer, source), an empty answer forgetting it. */
	"  <method name='GetNotes'><arg type='s' direction='out'/></method>"
	"  <method name='SaveNote'><arg type='s' direction='in'/><arg type='s' direction='in'/><arg type='s' direction='in'/></method>"
#ifndef __linux__
	/* Who may connect from outside (pf.c): GetInbound, SetInbound(on),
	 * SetInboundRule(app, "any"|"lan"|"none", minutes of "any", 0 for good). */
	"  <method name='GetInbound'><arg type='s' direction='out'/></method>"
	"  <method name='SetInbound'><arg type='b' direction='in'/></method>"
	"  <method name='SetInboundRule'><arg type='s' direction='in'/><arg type='s' direction='in'/><arg type='u' direction='in'/></method>"
#endif
	"  <signal name='Changed'><arg type='s'/></signal>"
	"  <signal name='Ask'><arg type='s'/></signal>"
	"  <signal name='AskDone'><arg type='u'/></signal>"
	" </interface>"
	"</node>";

static GDBusConnection *bus;
static GDBusNodeInfo *info;
static gint64 started;

const char *wg_mode(void) {
	return wg_rules_mode();
}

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
	/* What this whitegated can do, for the apps that use it (Olaireky):
	 * "traffic", GetTraffic and GetTrafficSeries. */
	json_builder_set_member_name(b, "api");
	json_builder_add_int_value(b, 2);
	json_builder_set_member_name(b, "features");
	json_builder_begin_array(b);
	if (wg_traffic_ready()) {
		json_builder_add_string_value(b, "traffic");
	}
	json_builder_end_array(b);
	json_builder_set_member_name(b, "usage");
	wg_ct_usage_json(b);
	/* Whether it is stopping anything right now, and why not. */
	json_builder_set_member_name(b, "desktops");
	json_builder_add_int_value(b, wg_rules_agents());
	json_builder_set_member_name(b, "resting");
	json_builder_add_boolean_value(b, wg_rules_resting());
	json_builder_set_member_name(b, "paused_until");
	json_builder_add_int_value(b, wg_rules_paused_until());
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

/* One program per socket inode, looked up once per answer. */
static WgProc *proc_cached(GHashTable *cache, const WgSock *s) {
	WgProc *p = g_hash_table_lookup(cache, GUINT_TO_POINTER(s->inode));
	if (!p) {
		p = wg_proc_for_inode(s->inode);
		if (!p) {
			p = wg_proc_unknown(s->uid, true);
		}
		g_hash_table_insert(cache, GUINT_TO_POINTER(s->inode), p);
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
		json_builder_add_string_value(b, s->state == TCP_SYN_SENT ? "connecting" : "open");
	}
	json_builder_end_object(b);
}

static char *sockets_json(bool listeners) {
	GHashTable *cache = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL,
		(GDestroyNotify)wg_proc_free);
	JsonBuilder *b = json_builder_new();
	json_builder_begin_array(b);
	const int families[] = { AF_INET, AF_INET6 };
	for (int f = 0; f < 2; f++) {
		for (int pi = 0; pi < 2; pi++) {
			const uint8_t proto = pi == 0 ? IPPROTO_TCP : IPPROTO_UDP;
			const uint32_t states = proto == IPPROTO_TCP
				? (listeners ? (1u << TCP_LISTEN) : ((1u << TCP_ESTABLISHED) | (1u << TCP_SYN_SENT)))
				: ~0u;
			GArray *socks = wg_sock_dump(families[f], proto, states);
			for (guint i = 0; i < socks->len; i++) {
				const WgSock *s = &g_array_index(socks, WgSock, i);
				if (listeners) {
					if (proto == IPPROTO_UDP && (s->t.rport != 0 || s->t.lport == 0)) {
						continue; /* connected, or not bound */
					}
				} else {
					if (proto == IPPROTO_UDP && s->t.rport == 0) {
						continue; /* not connected */
					}
					if (wg_addr_is_loopback(s->t.family, s->t.remote)) {
						continue; /* inside this computer */
					}
				}
				sock_member(b, s, proc_cached(cache, s), listeners);
			}
			g_array_free(socks, TRUE);
		}
	}
	json_builder_end_array(b);
	g_hash_table_destroy(cache);
	return wg_json_finish(b);
}

/* Clearing the log: root, or a member of sudo (an administrator). */
/* The programs that may change WhiteGate for an administrator without a
 * password: its own window and question agent, and the desktop's
 * Security panel. Another program running as the same person (a script,
 * something downloaded) can't, so it can't turn WhiteGate off or allow
 * itself; it can't press the real window's buttons either (Wayland).
 * More (another desktop's panel) in /etc/whitegate/trusted-programs, one
 * path a line, or in a file of /etc/whitegate/trusted-programs.d (one a
 * package, such as whitegate-wmaker's Dock icon). Over SSH: sudo whitegatectl (root may always). */
/* Whether a file lists exe, one path a line. */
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

static bool trusted_program(guint32 pid) {
#ifdef __linux__
	char link[64];
	g_snprintf(link, sizeof(link), "/proc/%u/exe", pid);
	char *exe = g_file_read_link(link, NULL);
#else
	char *exe = wg_bsd_exe_of_pid((int)pid);
#endif
	if (!exe) {
		return false;
	}
	/* Still running after its package was upgraded. */
	if (g_str_has_suffix(exe, " (deleted)")) {
		exe[strlen(exe) - strlen(" (deleted)")] = 0;
	}
#ifdef __linux__
	static const char *const builtin[] = { "/usr/bin/whitegate", "/usr/bin/zacos9-controlpanel" };
#else
	/* Gershwin: the window, and its menu bar item, which runs inside Menu.
	 * The package keeps WhiteGate.app in /usr/local/share/whitegate (linked
	 * from /Local/Applications); one built and installed by hand is in
	 * /Local/Applications. */
	static const char *const builtin[] = { "/Local/Applications/WhiteGate.app/WhiteGate",
		"/usr/local/share/whitegate/WhiteGate.app/WhiteGate",
		"/System/Library/CoreServices/Applications/Menu.app/Menu" };
#endif
	bool ok = false;
	for (guint i = 0; i < G_N_ELEMENTS(builtin) && !ok; i++) {
		ok = strcmp(exe, builtin[i]) == 0;
	}
	if (!ok) {
		ok = listed_in("/etc/whitegate/trusted-programs", exe);
	}
	GDir *dir = ok ? NULL : g_dir_open("/etc/whitegate/trusted-programs.d", 0, NULL);
	if (dir) {
		const char *name;
		while (!ok && (name = g_dir_read_name(dir))) {
			char *file = g_build_filename("/etc/whitegate/trusted-programs.d", name, NULL);
			ok = name[0] != '.' && listed_in(file, exe);
			g_free(file);
		}
		g_dir_close(dir);
	}
	if (!ok) {
		g_message("refused a change from %s (pid %u): not WhiteGate's own window", exe, pid);
	}
	g_free(exe);
	return ok;
}

static bool sender_uid(const char *sender, guint32 *uid) {
	GVariant *r = g_dbus_connection_call_sync(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
		"org.freedesktop.DBus", "GetConnectionUnixUser", g_variant_new("(s)", sender),
		G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, -1, NULL, NULL);
	if (!r) {
		return false;
	}
	g_variant_get(r, "(u)", uid);
	g_variant_unref(r);
	return true;
}

/* root, or in the group sudo (an administrator; wheel on BSD). */
static bool administrator(guint32 uid) {
	if (uid == 0) {
		return true;
	}
	struct passwd *pw = getpwuid(uid);
#ifdef __linux__
	struct group *gr = getgrnam("sudo");
#else
	struct group *gr = getgrnam("wheel");
#endif
	if (!pw || !gr) {
		return false;
	}
#ifndef __linux__
	/* The groups the system gives the person (NextBSD names them in its
	 * directory, not all in /etc/group's member lists). */
	gid_t groups[256];
	int n = G_N_ELEMENTS(groups);
	if (getgrouplist(pw->pw_name, pw->pw_gid, groups, &n) != -1) {
		for (int i = 0; i < n; i++) {
			if (groups[i] == gr->gr_gid) {
				return true;
			}
		}
	}
#endif
	if (pw->pw_gid == gr->gr_gid) {
		return true;
	}
	for (char **m = gr->gr_mem; m && *m; m++) {
		if (strcmp(*m, pw->pw_name) == 0) {
			return true;
		}
	}
	return false;
}

static bool may_change(const char *sender) {
	guint32 uid = 0;
	if (!sender_uid(sender, &uid)) {
		return false;
	}
	if (uid == 0) {
		return true;
	}
	GVariant *p = g_dbus_connection_call_sync(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
		"org.freedesktop.DBus", "GetConnectionUnixProcessID", g_variant_new("(s)", sender),
		G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, -1, NULL, NULL);
	if (!p) {
		return false;
	}
	guint32 pid = 0;
	g_variant_get(p, "(u)", &pid);
	g_variant_unref(p);
	return trusted_program(pid) && administrator(uid);
}

/* The agents in desktop sessions: while one is there, someone can be
 * asked. Each is followed until it leaves the bus (logout, crash). */
static GHashTable *agent_watch; /* unique name -> watch id */

static void agent_gone(GDBusConnection *c, const char *name, gpointer data) {
	guint id = GPOINTER_TO_UINT(g_hash_table_lookup(agent_watch, name));
	g_hash_table_remove(agent_watch, name);
	if (id) {
		g_bus_unwatch_name(id);
	}
	wg_rules_set_agents(g_hash_table_size(agent_watch));
	g_message("desktop agent %s left (%u left)", name, g_hash_table_size(agent_watch));
	wg_dbus_changed("mode");
}

static void register_agent(GDBusConnection *c, const char *sender) {
	if (!agent_watch) {
		agent_watch = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	}
	if (g_hash_table_contains(agent_watch, sender)) {
		return;
	}
	g_hash_table_insert(agent_watch, g_strdup(sender), GUINT_TO_POINTER(0));
	const guint id = g_bus_watch_name_on_connection(c, sender, G_BUS_NAME_WATCHER_FLAGS_NONE,
		NULL, agent_gone, NULL, NULL);
	if (g_hash_table_contains(agent_watch, sender)) {
		g_hash_table_replace(agent_watch, g_strdup(sender), GUINT_TO_POINTER(id));
	}
	wg_rules_set_agents(g_hash_table_size(agent_watch));
	g_message("desktop agent %s here (%u)", sender, g_hash_table_size(agent_watch));
	wg_dbus_changed("mode");
}

static bool valid_mode(const char *m) {
	return strcmp(m, "off") == 0 || strcmp(m, "log") == 0 || strcmp(m, "normal") == 0 || strcmp(m, "hard") == 0;
}

static void set_mode(const char *mode) {
	wg_rules_set_mode(mode);
	wg_rules_save();
	wg_nft_apply(mode);
	wg_dbus_changed("mode");
	g_message("now in %s mode", mode);
}

/* Starting to protect: the rules made from what was seen in log mode.
 * Every program seen is allowed as it was used (only the local network,
 * if it talked to nothing else); a service others reached keeps being
 * reachable, and one in use right now (a remote login) too; the services
 * that find devices and get addresses stay open to the local network; any
 * other service waiting for connections asks first. */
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
				continue; /* stand-ins: (dns), (unknown), (closed) */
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
				port == 3702 || g_str_has_prefix(app, "avahi") || g_str_has_prefix(app, "NetworkManager");
			json_object_set_string_member(wg_rules_service(app, true), "accept", basic ? "lan" : "ask");
		}
	}
	g_free(listeners);
	g_object_unref(parser);
	/* In use right now from outside (a remote login): kept open. */
	char *now = sockets_json(false);
	parser = json_parser_new();
	if (json_parser_load_from_data(parser, now, -1, NULL)) {
		JsonArray *a = json_node_get_array(json_parser_get_root(parser));
		for (guint i = 0; i < json_array_get_length(a); i++) {
			JsonObject *c = json_array_get_object_element(a, i);
			const char *unit = json_object_get_string_member_with_default(c, "unit", NULL);
			if (unit && wg_rules_service(unit, false)) {
				JsonObject *rule = wg_rules_service(unit, false);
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

static void on_call(GDBusConnection *c, const char *sender, const char *path, const char *iface,
		const char *method, GVariant *params, GDBusMethodInvocation *inv, gpointer data) {
	char *json = NULL;
	static const char *const changes[] = { "ClearLog", "SetMode", "StartProtection", "SetAppRule",
		"SetHostRule", "SetServiceRule", "ForgetRule", "Answer", "SetAdblock", "UpdateAdblock",
		"SetEnabled", "Pause", "AllowFor", "SetInbound", "SetInboundRule", "SaveNote", NULL };
	for (int i = 0; changes[i]; i++) {
		if (strcmp(method, changes[i]) == 0 && !may_change(sender)) {
			g_dbus_method_invocation_return_dbus_error(inv, "org.whitegate.Error.NotAllowed",
				"Only an administrator, in WhiteGate's own window or with sudo, can change WhiteGate.");
			return;
		}
	}
	if (strcmp(method, "RegisterAgent") == 0) {
		register_agent(c, sender);
		g_dbus_method_invocation_return_value(inv, NULL);
		return;
	} else if (strcmp(method, "SetEnabled") == 0) {
		gboolean on = FALSE;
		g_variant_get(params, "(b)", &on);
		if (on != (strcmp(wg_rules_mode(), "off") != 0)) {
			set_mode(on ? wg_rules_last_mode() : "off");
		}
		g_dbus_method_invocation_return_value(inv, NULL);
		return;
	} else if (strcmp(method, "Pause") == 0) {
		guint32 seconds = 0;
		g_variant_get(params, "(u)", &seconds);
		wg_rules_pause(seconds);
		g_message(seconds ? "paused for %u s" : "pause ended", seconds);
		wg_dbus_changed("mode");
		g_dbus_method_invocation_return_value(inv, NULL);
		return;
	} else if (strcmp(method, "AllowFor") == 0) {
		const char *name = NULL;
		guint32 seconds = 0;
		g_variant_get(params, "(&su)", &name, &seconds);
		wg_rules_allow_for(name, seconds);
		g_message("%s allowed for %u s", name, seconds);
		wg_dbus_changed("mode");
		g_dbus_method_invocation_return_value(inv, NULL);
		return;
	} else if (strcmp(method, "GetRules") == 0) {
		json = wg_rules_json();
	} else if (strcmp(method, "GetAdblock") == 0) {
		json = wg_adblock_json();
	} else if (strcmp(method, "UpdateAdblock") == 0) {
		wg_adblock_update(true);
		g_dbus_method_invocation_return_value(inv, NULL);
		return;
	} else if (strcmp(method, "SetAdblock") == 0) {
		const char *change = NULL;
		g_variant_get(params, "(&s)", &change);
		char *error = NULL;
		if (!wg_adblock_set(change, &error)) {
			g_dbus_method_invocation_return_dbus_error(inv, "org.whitegate.Error.Invalid", error);
			g_free(error);
			return;
		}
		g_dbus_method_invocation_return_value(inv, NULL);
		return;
	} else if (strcmp(method, "GetPending") == 0) {
		json = wg_queue_pending_json();
	} else if (strcmp(method, "SetMode") == 0 || strcmp(method, "StartProtection") == 0) {
		const char *mode = NULL;
		g_variant_get(params, "(&s)", &mode);
		if (!valid_mode(mode)) {
			g_dbus_method_invocation_return_dbus_error(inv, "org.whitegate.Error.Invalid", "No such mode.");
			return;
		}
		if (strcmp(method, "StartProtection") == 0 && strcmp(mode, "log") != 0) {
			start_protection(mode);
		} else {
			set_mode(mode);
		}
		g_dbus_method_invocation_return_value(inv, NULL);
		return;
	} else if (strcmp(method, "SetAppRule") == 0) {
		const char *app = NULL, *rule = NULL;
		g_variant_get(params, "(&s&s)", &app, &rule);
		JsonParser *p = json_parser_new();
		if (!json_parser_load_from_data(p, rule, -1, NULL) || !JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))) {
			g_object_unref(p);
			g_dbus_method_invocation_return_dbus_error(inv, "org.whitegate.Error.Invalid", "The rule isn't JSON.");
			return;
		}
		JsonObject *o = json_node_get_object(json_parser_get_root(p));
		JsonObject *r = wg_rules_app(app, true);
		if (json_object_has_member(o, "net")) {
			json_object_set_string_member(r, "net", json_object_get_string_member(o, "net"));
		}
		if (json_object_has_member(o, "ask")) {
			json_object_set_boolean_member(r, "ask", json_object_get_boolean_member(o, "ask"));
		}
		g_object_unref(p);
		wg_rules_save();
		wg_dbus_changed("rules");
		g_dbus_method_invocation_return_value(inv, NULL);
		return;
	} else if (strcmp(method, "SetHostRule") == 0) {
		const char *app = NULL, *host = NULL, *verdict = NULL;
		g_variant_get(params, "(&s&s&s)", &app, &host, &verdict);
		wg_rules_set_host(app, host, verdict);
		wg_rules_save();
		wg_dbus_changed("rules");
		g_dbus_method_invocation_return_value(inv, NULL);
		return;
	} else if (strcmp(method, "SetServiceRule") == 0) {
		const char *service = NULL, *accept = NULL;
		g_variant_get(params, "(&s&s)", &service, &accept);
		json_object_set_string_member(wg_rules_service(service, true), "accept", accept);
		wg_rules_save();
		wg_dbus_changed("rules");
		g_dbus_method_invocation_return_value(inv, NULL);
		return;
#ifndef __linux__
	} else if (strcmp(method, "SetInbound") == 0) {
		gboolean want = FALSE;
		g_variant_get(params, "(b)", &want);
		wg_pf_set_on(want);
		g_dbus_method_invocation_return_value(inv, NULL);
		return;
	} else if (strcmp(method, "SetInboundRule") == 0) {
		const char *app = NULL, *accept = NULL;
		guint32 minutes = 0;
		char *error = NULL;
		g_variant_get(params, "(&s&su)", &app, &accept, &minutes);
		if (!wg_pf_set_rule(app, accept, minutes, &error)) {
			g_dbus_method_invocation_return_dbus_error(inv, "org.whitegate.Error.Invalid", error);
			g_free(error);
			return;
		}
		g_dbus_method_invocation_return_value(inv, NULL);
		return;
#endif
	} else if (strcmp(method, "SaveNote") == 0) {
		const char *app = NULL, *answer = NULL, *source = NULL;
		char *error = NULL;
		g_variant_get(params, "(&s&s&s)", &app, &answer, &source);
		if (!wg_notes_save(app, answer, source, &error)) {
			g_dbus_method_invocation_return_dbus_error(inv, "org.whitegate.Error.Failed", error);
			g_free(error);
			return;
		}
		wg_dbus_changed("notes");
		g_dbus_method_invocation_return_value(inv, NULL);
		return;
	} else if (strcmp(method, "ForgetRule") == 0) {
		const char *app = NULL;
		g_variant_get(params, "(&s)", &app);
		wg_rules_forget(app);
		wg_rules_save();
		wg_dbus_changed("rules");
		g_dbus_method_invocation_return_value(inv, NULL);
		return;
	} else if (strcmp(method, "Answer") == 0) {
		guint32 id = 0;
		const char *answer = NULL;
		g_variant_get(params, "(u&s)", &id, &answer);
		char *error = NULL;
		if (!wg_queue_answer(id, answer, &error)) {
			g_dbus_method_invocation_return_dbus_error(inv, "org.whitegate.Error.Invalid", error);
			g_free(error);
			return;
		}
		g_dbus_method_invocation_return_value(inv, NULL);
		return;
	}
	if (strcmp(method, "GetTraffic") == 0 || strcmp(method, "GetTrafficSeries") == 0) {
		/* GetTraffic({since, until?, by?: "app"|"remote", where?: [place], top?}):
		 *   the bytes each program (or other end) sent and received, most first.
		 * GetTrafficSeries({since, until?, step?, by?: "app"|"remote"|"total", app?, where?}):
		 *   the same over time, slot by slot: points [[t, rx, tx]...].
		 * Times are seconds since 1970; since may be negative: seconds before
		 * now. An administrator sees every user's programs, others their own. */
		const char *args = NULL;
		g_variant_get(params, "(&s)", &args);
		guint32 uid = (guint32)-1;
		if (!sender_uid(sender, &uid)) {
			g_dbus_method_invocation_return_dbus_error(inv, "org.whitegate.Error.NotAllowed", "Who is asking?");
			return;
		}
		char *error = NULL;
		json = strcmp(method, "GetTraffic") == 0 ? wg_traffic_totals(args, uid, administrator(uid), &error)
			: wg_traffic_series(args, uid, administrator(uid), &error);
		if (!json) {
			g_dbus_method_invocation_return_dbus_error(inv, "org.whitegate.Error.Invalid", error);
			g_free(error);
			return;
		}
	} else if (strcmp(method, "GetStatus") == 0) {
		json = status_json();
	} else if (strcmp(method, "GetLog") == 0) {
		json = wg_store_json();
	} else if (strcmp(method, "GetConnections") == 0) {
		json = sockets_json(false);
	} else if (strcmp(method, "GetListeners") == 0) {
		json = sockets_json(true);
	} else if (strcmp(method, "GetNotes") == 0) {
		json = wg_notes_json();
#ifndef __linux__
	} else if (strcmp(method, "GetInbound") == 0) {
		/* The loaded pf rules only for an administrator. */
		guint32 uid = (guint32)-1;
		json = wg_pf_json(sender_uid(sender, &uid) && administrator(uid));
#endif
	} else if (strcmp(method, "ClearLog") == 0) {
		wg_store_clear();
		wg_traffic_clear();
		wg_dbus_changed("log");
		g_dbus_method_invocation_return_value(inv, NULL);
		return;
	}
	g_dbus_method_invocation_return_value(inv, g_variant_new("(s)", json ? json : "null"));
	g_free(json);
}

static const GDBusInterfaceVTable vtable = { on_call, NULL, NULL, { 0 } };

static void on_bus(GDBusConnection *c, const char *name, gpointer data) {
	bus = c;
	GError *err = NULL;
	if (!g_dbus_connection_register_object(c, "/org/whitegate/Daemon1", info->interfaces[0],
			&vtable, NULL, NULL, &err)) {
		g_warning("D-Bus: %s", err->message);
		g_error_free(err);
	}
}

static void on_lost(GDBusConnection *c, const char *name, gpointer data) {
	g_warning("D-Bus name %s not available", name);
	g_main_loop_quit(data);
}

void wg_dbus_init(GMainLoop *loop) {
	started = g_get_real_time() / G_USEC_PER_SEC;
	info = g_dbus_node_info_new_for_xml(XML, NULL);
	g_bus_own_name(G_BUS_TYPE_SYSTEM, "org.whitegate.Daemon1", G_BUS_NAME_OWNER_FLAGS_NONE,
		on_bus, NULL, on_lost, loop, NULL);
}

void wg_dbus_ask(const char *json) {
	if (bus) {
		g_dbus_connection_emit_signal(bus, NULL, "/org/whitegate/Daemon1",
			"org.whitegate.Daemon1", "Ask", g_variant_new("(s)", json), NULL);
	}
}

void wg_dbus_ask_done(guint id) {
	if (bus) {
		g_dbus_connection_emit_signal(bus, NULL, "/org/whitegate/Daemon1",
			"org.whitegate.Daemon1", "AskDone", g_variant_new("(u)", id), NULL);
	}
}

void wg_dbus_changed(const char *what) {
	if (bus) {
		g_dbus_connection_emit_signal(bus, NULL, "/org/whitegate/Daemon1",
			"org.whitegate.Daemon1", "Changed", g_variant_new("(s)", what), NULL);
	}
}
