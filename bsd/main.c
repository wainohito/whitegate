/* whitegated for NextBSD (WhiteGate Lite): notes which program opens which
 * connection, to where, and how much it carries (flows.c), which services
 * wait for connections, and keeps who may connect from outside (pf.c).
 * It stops nothing going out. Started by launchd as root. */
#include "wg.h"
#include "bsd.h"

#include <glib-unix.h>
#include <signal.h>
#include <string.h>

static GMainLoop *loop;
static guint sent_generation;

static gboolean on_tick(gpointer data) {
	if (wg_store_generation() != sent_generation) {
		sent_generation = wg_store_generation();
		wg_dbus_changed("log");
	}
	return G_SOURCE_CONTINUE;
}

static gboolean on_save(gpointer data) {
	wg_store_save();
	return G_SOURCE_CONTINUE;
}

static gboolean on_quit(gpointer data) {
	g_main_loop_quit(loop);
	return G_SOURCE_REMOVE;
}

int main(int argc, char **argv) {
	const char *state = g_getenv("STATE_DIRECTORY");
	if (!state) {
		/* On /Local: the root file system is one boot environment per
		 * release of NextBSD, so what is kept there is gone after an
		 * update. */
		state = WG_STATE_DIR;
	}
	g_mkdir_with_parents(state, 0700);
	signal(SIGPIPE, SIG_IGN);
	wg_dns_init();
	wg_appinfo_init();
	wg_store_init(state);
	wg_rules_init(state);
	wg_notes_init(state);
	/* Only recording here: a mode that stops connections, from a rules
	 * file brought from Linux, is not kept. */
	if (strcmp(wg_rules_mode(), "log") != 0 && strcmp(wg_rules_mode(), "off") != 0) {
		wg_rules_set_mode("log");
	}
	if (!wg_sock_init()) {
		return 1;
	}
	loop = g_main_loop_new(NULL, FALSE);
	wg_dbus_init(loop);
	char *traffic = g_build_filename(state, "traffic.sqlite", NULL);
	if (!wg_traffic_init(traffic)) {
		g_warning("the traffic is not recorded");
	}
	g_free(traffic);
	if (!wg_flows_start()) {
		return 1;
	}
	wg_pf_init(state);
	wg_pf_apply();
	g_unix_signal_add(SIGTERM, on_quit, NULL);
	g_unix_signal_add(SIGINT, on_quit, NULL);
	g_timeout_add_seconds(1, on_tick, NULL);
	g_timeout_add_seconds(30, on_save, NULL);
	g_message("WhiteGate Lite %s for NextBSD", WG_VERSION);
	g_main_loop_run(loop);
	wg_flows_stop();
	wg_pf_remove();
	wg_store_save();
	return 0;
}
