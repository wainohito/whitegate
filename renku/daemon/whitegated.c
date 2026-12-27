/* whitegated on RenkuOS: decides each new connection (policy.c) by the
 * rules (rules.c), records what it sees (store.c), and answers WhiteGate's
 * window, Deskbar icon and whitegatectl (ipc.c). Started by launch_daemon;
 * its messages go to the system log. */
#include "wg.h"

#include <glib-unix.h>
#include <string.h>
#include <syslog.h>

static GMainLoop *loop;
static guint sent_generation;

static void to_syslog(const char *domain, GLogLevelFlags level, const char *message, gpointer data) {
	const int priority = level & (G_LOG_LEVEL_ERROR | G_LOG_LEVEL_CRITICAL) ? LOG_ERR
		: level & G_LOG_LEVEL_WARNING ? LOG_WARNING
		: level & G_LOG_LEVEL_DEBUG ? LOG_DEBUG : LOG_INFO;
	syslog(priority, "%s", message);
	if (g_getenv("WG_STDERR")) {
		fprintf(stderr, "whitegated: %s\n", message);
	}
}

static gboolean on_tick(gpointer data) {
	if (wg_store_generation() != sent_generation) {
		sent_generation = wg_store_generation();
		wg_dbus_changed("log");
	}
	return G_SOURCE_CONTINUE;
}

static gboolean on_save(gpointer data) {
	wg_store_save();
	wg_adblock_save();
	return G_SOURCE_CONTINUE;
}

static gboolean on_quit(gpointer data) {
	g_main_loop_quit(loop);
	return G_SOURCE_REMOVE;
}

void wg_quit(void) {
	g_main_loop_quit(loop);
}

int main(int argc, char **argv) {
	openlog("whitegated", LOG_PID, LOG_DAEMON);
	g_log_set_default_handler(to_syslog, NULL);
	/* GIO's GNOME proxy module reads GSettings, whose schemas RenkuOS
	 * doesn't have: it aborts the daemon at the first download (filter
	 * lists). Connections go direct, and settings stay in memory. */
	g_setenv("GIO_USE_PROXY_RESOLVER", "dummy", TRUE);
	g_setenv("GSETTINGS_BACKEND", "memory", TRUE);
	const char *state = g_getenv("WG_SETTINGS");
	if (!state) {
		state = "/boot/system/settings/whitegate";
	}
	g_mkdir_with_parents(state, 0700);
	loop = g_main_loop_new(NULL, FALSE);
	wg_dns_init();
	wg_store_init(state);
	wg_rules_init(state);
	wg_adblock_init(state);
	if (!wg_ipc_init() || !wg_policy_start()) {
		return 1;
	}
	wg_policy_apply(wg_rules_mode());
	g_unix_signal_add(SIGTERM, on_quit, NULL);
	g_unix_signal_add(SIGINT, on_quit, NULL);
	g_timeout_add_seconds(1, on_tick, NULL);
	g_timeout_add_seconds(30, on_save, NULL);
	g_message("WhiteGate %s: %s mode", WG_VERSION, wg_rules_mode());
	g_main_loop_run(loop);
	/* Stopped cleanly: everything goes through, as with no WhiteGate. */
	wg_policy_stop();
	wg_store_save();
	wg_adblock_save();
	g_message("stopped");
	return 0;
}

/* store.c tells conntrack.c (Linux) whose each connection is, so that its
 * bytes can be counted. RenkuOS has no connection tracking to read the bytes
 * from, so the traffic records (traffic.c) are not made here yet. */
void wg_ct_note(const WgProc *p, const char *dir, const WgTuple *t, const char *host) {
	(void)p;
	(void)dir;
	(void)t;
	(void)host;
}
