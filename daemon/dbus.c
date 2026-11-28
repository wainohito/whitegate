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

static const char XML[] =
	"<node>"
	" <interface name='org.whitegate.Daemon1'>"
	"  <method name='GetStatus'><arg type='s' direction='out'/></method>"
	"  <method name='GetLog'><arg type='s' direction='out'/></method>"
	"  <method name='GetConnections'><arg type='s' direction='out'/></method>"
	"  <method name='GetListeners'><arg type='s' direction='out'/></method>"
	"  <method name='ClearLog'/>"
	"  <signal name='Changed'><arg type='s'/></signal>"
	" </interface>"
	"</node>";

static GDBusConnection *bus;
static GDBusNodeInfo *info;
static gint64 started;

const char *wg_mode(void) {
	return "log"; /* milestone 1: log mode only */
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
static bool may_change(const char *sender) {
	GVariant *r = g_dbus_connection_call_sync(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
		"org.freedesktop.DBus", "GetConnectionUnixUser", g_variant_new("(s)", sender),
		G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, -1, NULL, NULL);
	if (!r) {
		return false;
	}
	guint32 uid = 0;
	g_variant_get(r, "(u)", &uid);
	g_variant_unref(r);
	if (uid == 0) {
		return true;
	}
	struct passwd *pw = getpwuid(uid);
	struct group *gr = getgrnam("sudo");
	if (!pw || !gr) {
		return false;
	}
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

static void on_call(GDBusConnection *c, const char *sender, const char *path, const char *iface,
		const char *method, GVariant *params, GDBusMethodInvocation *inv, gpointer data) {
	char *json = NULL;
	if (strcmp(method, "GetStatus") == 0) {
		json = status_json();
	} else if (strcmp(method, "GetLog") == 0) {
		json = wg_store_json();
	} else if (strcmp(method, "GetConnections") == 0) {
		json = sockets_json(false);
	} else if (strcmp(method, "GetListeners") == 0) {
		json = sockets_json(true);
	} else if (strcmp(method, "ClearLog") == 0) {
		if (!may_change(sender)) {
			g_dbus_method_invocation_return_dbus_error(inv, "org.whitegate.Error.NotAllowed",
				"Only an administrator can clear the log.");
			return;
		}
		wg_store_clear();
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

void wg_dbus_changed(const char *what) {
	if (bus) {
		g_dbus_connection_emit_signal(bus, NULL, "/org/whitegate/Daemon1",
			"org.whitegate.Daemon1", "Changed", g_variant_new("(s)", what), NULL);
	}
}
