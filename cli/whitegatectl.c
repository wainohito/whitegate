/* whitegatectl: WhiteGate from the command line, for when the desktop
 * can't be used to answer (logged in over SSH, say). Changes need sudo.
 *
 *   whitegatectl status
 *   whitegatectl pending                   what is waiting for an answer
 *   whitegatectl answer ID allow|deny [always]
 *   whitegatectl allow NAME [TIME]         a program or service, for a while
 *   whitegatectl disallow NAME             ends that early
 *   whitegatectl pause [TIME]              stop nothing for a while
 *   whitegatectl resume
 *   whitegatectl on | off
 *   whitegatectl traffic [1h|24h|7d|30d] [apps|hosts] [--inside]
 *                                          how much each program (or other
 *                                          end) sent and received
 *
 * NAME: a program (firefox, /usr/bin/curl), a Debian package
 * (package:wget) or a systemd service (ssh.service). TIME: 30s, 10m, 2h;
 * 15m if not given. */
#include <gio/gio.h>
#include <json-glib/json-glib.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static GDBusConnection *bus;

static GVariant *call(const char *method, GVariant *args, const char *type) {
	GError *err = NULL;
	GVariant *r = g_dbus_connection_call_sync(bus, "org.whitegate.Daemon1", "/org/whitegate/Daemon1",
		"org.whitegate.Daemon1", method, args, type ? G_VARIANT_TYPE(type) : NULL,
		G_DBUS_CALL_FLAGS_NONE, 10000, NULL, &err);
	if (!r) {
		char *msg = err ? g_dbus_error_get_remote_error(err) : NULL;
		if (msg && strstr(msg, "NotAllowed")) {
			fprintf(stderr, "whitegatectl: this needs an administrator: run it with sudo.\n");
		} else if (err && g_error_matches(err, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN)) {
			fprintf(stderr, "whitegatectl: the WhiteGate service isn't running (systemctl start whitegated).\n");
		} else {
			g_dbus_error_strip_remote_error(err);
			fprintf(stderr, "whitegatectl: %s\n", err ? err->message : "failed");
		}
		g_free(msg);
		exit(1);
	}
	return r;
}

static JsonNode *call_json(const char *method) {
	GVariant *r = call(method, NULL, "(s)");
	const char *s = NULL;
	g_variant_get(r, "(&s)", &s);
	JsonParser *p = json_parser_new();
	json_parser_load_from_data(p, s, -1, NULL);
	JsonNode *n = json_node_copy(json_parser_get_root(p));
	g_object_unref(p);
	g_variant_unref(r);
	return n;
}

/* "30s", "10m", "2h", "1d"; a bare number is minutes. */
static guint seconds_of(const char *s) {
	char *end = NULL;
	const double v = g_ascii_strtod(s, &end);
	if (v <= 0 || end == s) {
		fprintf(stderr, "whitegatectl: not a time: %s (say 30s, 10m or 2h)\n", s);
		exit(2);
	}
	const int unit = *end == 's' ? 1 : *end == 'h' ? 3600 : *end == 'd' ? 86400 : 60;
	return (guint)(v * unit);
}

static char *until(gint64 t) {
	GDateTime *d = g_date_time_new_from_unix_local(t);
	char *s = g_date_time_format(d, "%H:%M:%S");
	g_date_time_unref(d);
	return s;
}

static const char *str(JsonObject *o, const char *k) {
	return json_object_get_string_member_with_default(o, k, "");
}

static void status(void) {
	JsonNode *n = call_json("GetStatus");
	JsonObject *o = json_node_get_object(n);
	const char *mode = str(o, "mode");
	const char *said = strcmp(mode, "off") == 0 ? "off"
		: strcmp(mode, "log") == 0 ? "log mode (recording only)"
		: strcmp(mode, "inbound") == 0 ? "stopping only connections from outside (nothing asked)"
		: strcmp(mode, "hard") == 0 ? "strict (only what is allowed; nothing asked)"
		: "protecting (asks on the desktop)";
	printf("WhiteGate %s: %s\n", str(o, "version"), said);
	const gint64 paused = json_object_get_int_member_with_default(o, "paused_until", 0);
	if (paused) {
		char *u = until(paused);
		printf("  paused until %s: nothing is stopped\n", u);
		g_free(u);
	} else if (strcmp(mode, "normal") == 0 && json_object_get_int_member_with_default(o, "desktops", 0) == 0) {
		printf("  no one is at the desktop to ask: only what the rules allow can connect until someone logs in\n");
	}
	if (json_object_has_member(o, "allowed_for_now")) {
		JsonObject *t = json_object_get_object_member(o, "allowed_for_now");
		GList *names = json_object_get_members(t);
		for (GList *l = names; l; l = l->next) {
			char *u = until(json_object_get_int_member(t, l->data));
			printf("  allowed until %s: %s\n", u, (char *)l->data);
			g_free(u);
		}
		g_list_free(names);
	}
	json_node_unref(n);
}

static void pending(void) {
	JsonNode *n = call_json("GetPending");
	JsonArray *a = json_node_get_array(n);
	if (json_array_get_length(a) == 0) {
		printf("Nothing is waiting for an answer.\n");
	}
	for (guint i = 0; i < json_array_get_length(a); i++) {
		JsonObject *q = json_array_get_object_element(a, i);
		const bool in = strcmp(str(q, "dir"), "in") == 0;
		const char *host = *str(q, "host") ? str(q, "host") : str(q, "ip");
		printf("%3" G_GINT64_FORMAT "  %s %s %s port %" G_GINT64_FORMAT "/%s  (%s)\n",
			json_object_get_int_member(q, "id"), str(q, "name"), in ? "<-" : "->", host,
			json_object_get_int_member_with_default(q, "port", 0), str(q, "proto"), str(q, "app"));
		JsonArray *others = json_object_has_member(q, "others") ? json_object_get_array_member(q, "others") : NULL;
		if (others && json_array_get_length(others)) {
			printf("     and %u other places\n", json_array_get_length(others));
		}
	}
	json_node_unref(n);
}

/* Bytes as people read them: 938 B, 1.5 MB (decimal, as Olaireky shows them). */
static char *bytes(gint64 n) {
	static const char *const units[] = { "B", "kB", "MB", "GB", "TB" };
	double v = (double)n;
	int u = 0;
	while (v >= 1000 && u < 4) {
		v /= 1000;
		u++;
	}
	return u == 0 ? g_strdup_printf("%" G_GINT64_FORMAT " B", n) : g_strdup_printf(v < 10 ? "%.1f %s" : "%.0f %s", v, units[u]);
}

/* s cut or padded to the given width on screen (wide characters count two). */
static int cell(gunichar c) {
	return g_unichar_iswide(c) ? 2 : 1;
}

static char *fit(const char *s, int width) {
	int total = 0;
	for (const char *p = s; *p; p = g_utf8_next_char(p)) {
		total += cell(g_utf8_get_char(p));
	}
	GString *o = g_string_new(NULL);
	int w = 0;
	for (const char *p = s; *p; p = g_utf8_next_char(p)) {
		const gunichar c = g_utf8_get_char(p);
		if (total > width && w + cell(c) > width - 1) {
			g_string_append(o, "…");
			w++;
			break;
		}
		g_string_append_unichar(o, c);
		w += cell(c);
	}
	while (w++ < width) {
		g_string_append_c(o, ' ');
	}
	return g_string_free(o, FALSE);
}

static void traffic(int argc, char **argv) {
	const char *period = "24h", *by = "app";
	bool inside = false;
	for (int i = 2; i < argc; i++) {
		if (strcmp(argv[i], "hosts") == 0) {
			by = "remote";
		} else if (strcmp(argv[i], "apps") == 0) {
			by = "app";
		} else if (strcmp(argv[i], "--inside") == 0) {
			inside = true;
		} else {
			period = argv[i];
		}
	}
	const gint64 since = strcmp(period, "1h") == 0 ? 3600 : strcmp(period, "7d") == 0 ? 7 * 86400
		: strcmp(period, "30d") == 0 ? 30 * 86400 : 86400;
	char *q = g_strdup_printf("{\"since\":%" G_GINT64_FORMAT ",\"by\":\"%s\",\"top\":1%s}", -since, by,
		inside ? "" : ",\"where\":[\"internet\",\"lan\",\"unknown\"]");
	GVariant *r = call("GetTraffic", g_variant_new("(s)", q), "(s)");
	g_free(q);
	const char *s = NULL;
	g_variant_get(r, "(&s)", &s);
	JsonParser *p = json_parser_new();
	JsonObject *o = json_parser_load_from_data(p, s, -1, NULL) && JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))
		? json_node_get_object(json_parser_get_root(p)) : NULL;
	if (!o) {
		fprintf(stderr, "whitegatectl: the answer isn't understood.\n");
		exit(1);
	}
	char *rx = bytes(json_object_get_int_member_with_default(o, "rx", 0));
	char *tx = bytes(json_object_get_int_member_with_default(o, "tx", 0));
	printf("The last %s%s: received %s, sent %s%s\n", period, inside ? "" : " (not counting this computer itself)", rx, tx,
		json_object_get_boolean_member_with_default(o, "only_yours", FALSE) ? " (your programs only)" : "");
	g_free(rx);
	g_free(tx);
	const bool apps = strcmp(by, "app") == 0;
	char *h1 = fit(apps ? "PROGRAM" : "OTHER END", 32);
	const char *h3 = apps ? "MOSTLY WITH" : "MOSTLY BY";
	printf("\n%s %9s %9s  %s\n", h1, "RECEIVED", "SENT", h3);
	g_free(h1);
	JsonArray *rows = json_object_get_array_member(o, "rows");
	for (guint i = 0; rows && i < json_array_get_length(rows) && i < 30; i++) {
		JsonObject *row = json_array_get_object_element(rows, i);
		const char *name = apps ? json_object_get_string_member_with_default(row, "name", "?")
			: json_object_get_string_member_with_default(row, "remote", "?");
		JsonArray *parts = json_object_get_array_member(row, apps ? "remotes" : "apps");
		JsonObject *top = parts && json_array_get_length(parts) ? json_array_get_object_element(parts, 0) : NULL;
		const char *with = top ? json_object_get_string_member_with_default(top, apps ? "remote" : "name", "") : "";
		const gint64 others = json_object_get_int_member_with_default(row, apps ? "remote_count" : "app_count", 0) - 1;
		char *more = others > 0 ? g_strdup_printf("%s (+%" G_GINT64_FORMAT ")", with, others) : g_strdup(with);
		char *n = fit(*name ? name : "(no other end)", 32);
		char *a = bytes(json_object_get_int_member_with_default(row, "rx", 0));
		char *b = bytes(json_object_get_int_member_with_default(row, "tx", 0));
		printf("%s %9s %9s  %s\n", n, a, b, more);
		g_free(n); g_free(a); g_free(b); g_free(more);
	}
	g_object_unref(p);
	g_variant_unref(r);
}

static int usage(void) {
	fprintf(stderr,
		"usage: whitegatectl status | pending\n"
		"       sudo whitegatectl answer ID allow|deny [always]\n"
		"       sudo whitegatectl allow NAME [TIME]    (NAME: firefox, /usr/bin/curl, package:wget, ssh.service)\n"
		"       sudo whitegatectl disallow NAME\n"
		"       sudo whitegatectl pause [TIME] | resume\n"
		"       sudo whitegatectl on | off\n"
		"       sudo whitegatectl mode log|inbound|normal|hard   (inbound: stops only what comes in)\n"
		"       whitegatectl mode   (the mode now)\n"
		"       sudo whitegatectl permit NAME   (allowed for good: package:wget, /usr/bin/curl)\n"
		"       whitegatectl traffic [1h|24h|7d|30d] [apps|hosts] [--inside]\n"
		"TIME: 30s, 10m, 2h (15m if not given)\n");
	return 2;
}

int main(int argc, char **argv) {
	GError *err = NULL;
	bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &err);
	if (!bus) {
		fprintf(stderr, "whitegatectl: %s\n", err->message);
		return 1;
	}
	const char *cmd = argc > 1 ? argv[1] : "status";
	if (strcmp(cmd, "status") == 0) {
		status();
	} else if (strcmp(cmd, "traffic") == 0) {
		traffic(argc, argv);
	} else if (strcmp(cmd, "pending") == 0) {
		pending();
	} else if (strcmp(cmd, "answer") == 0 && argc >= 4) {
		const bool allow = strcmp(argv[3], "allow") == 0;
		if (!allow && strcmp(argv[3], "deny") != 0) {
			return usage();
		}
		const bool always = argc > 4 && strcmp(argv[4], "always") == 0;
		char *a = g_strdup_printf("{\"allow\":%s,\"remember\":\"%s\"}", allow ? "true" : "false", always ? "always" : "once");
		g_variant_unref(call("Answer", g_variant_new("(us)", (guint32)atoi(argv[2]), a), NULL));
		g_free(a);
		printf("Answered.\n");
	} else if (strcmp(cmd, "allow") == 0 && argc >= 3) {
		const guint s = seconds_of(argc > 3 ? argv[3] : "15m");
		g_variant_unref(call("AllowFor", g_variant_new("(su)", argv[2], s), NULL));
		char *u = until((gint64)time(NULL) + s);
		printf("%s is allowed until %s.\n", argv[2], u);
		g_free(u);
	} else if (strcmp(cmd, "disallow") == 0 && argc >= 3) {
		g_variant_unref(call("AllowFor", g_variant_new("(su)", argv[2], 0), NULL));
		printf("%s: back to its rule.\n", argv[2]);
	} else if (strcmp(cmd, "pause") == 0) {
		const guint s = seconds_of(argc > 2 ? argv[2] : "15m");
		g_variant_unref(call("Pause", g_variant_new("(u)", s), NULL));
		char *u = until((gint64)time(NULL) + s);
		printf("Paused until %s: nothing is stopped meanwhile.\n", u);
		g_free(u);
	} else if (strcmp(cmd, "resume") == 0) {
		g_variant_unref(call("Pause", g_variant_new("(u)", 0), NULL));
		printf("Protecting again.\n");
	} else if (strcmp(cmd, "mode") == 0 && argc == 2) {
		printf("%s\n", str(json_node_get_object(call_json("GetStatus")), "mode"));
	} else if (strcmp(cmd, "mode") == 0 && argc >= 3) {
		/* From a mode that lets everything out, what was recorded becomes
		 * the first rules, as in the window. */
		JsonNode *n = call_json("GetStatus");
		const char *was = str(json_node_get_object(n), "mode");
		const bool start = (strcmp(was, "log") == 0 || strcmp(was, "inbound") == 0) &&
			(strcmp(argv[2], "normal") == 0 || strcmp(argv[2], "hard") == 0);
		g_variant_unref(call(start ? "StartProtection" : "SetMode", g_variant_new("(s)", argv[2]), NULL));
		status();
	} else if (strcmp(cmd, "permit") == 0 && argc >= 3) {
		g_variant_unref(call("SetAppRule", g_variant_new("(ss)", argv[2],
			"{\"net\":\"internet\",\"ask\":false}"), NULL));
		printf("%s is allowed.\n", argv[2]);
	} else if (strcmp(cmd, "on") == 0 || strcmp(cmd, "off") == 0) {
		g_variant_unref(call("SetEnabled", g_variant_new("(b)", strcmp(cmd, "on") == 0), NULL));
		status();
	} else {
		return usage();
	}
	return 0;
}
