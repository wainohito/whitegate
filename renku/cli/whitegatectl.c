/* whitegatectl on RenkuOS: WhiteGate from the command line (the Debian
 * version's commands, over ports instead of D-Bus).
 *
 *   whitegatectl status
 *   whitegatectl pending                   what is waiting for an answer
 *   whitegatectl answer ID allow|deny [always]
 *   whitegatectl allow NAME [TIME]         a program or service, for a while
 *   whitegatectl disallow NAME             ends that early
 *   whitegatectl pause [TIME]              stop nothing for a while
 *   whitegatectl resume
 *   whitegatectl on | off
 *   whitegatectl mode off|log|normal|hard
 *   whitegatectl agent                     be the desktop's agent: print
 *                                          each question (answer them with
 *                                          "answer" from another shell)
 *   whitegatectl call METHOD [JSON-ARGS]   any method, its answer as is
 *
 * NAME: a program's path (/boot/system/bin/curl) or a package
 * (package:curl). TIME: 30s, 10m, 2h; 15m if not given. */
#include <json-glib/json-glib.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../common/wgclient.h"
#include "../common/wgipc.h"

static char *call(const char *method, const char *args) {
	char *result = NULL;
	switch (wg_call(method, args, &result, 10000000)) {
	case WG_OK:
		return result;
	case WG_NOT_RUNNING:
		fprintf(stderr, "whitegatectl: the WhiteGate service isn't running.\n");
		break;
	case WG_NOT_ALLOWED:
		fprintf(stderr, "whitegatectl: %s\n", result ? result : "not allowed");
		break;
	default:
		fprintf(stderr, "whitegatectl: %s\n", result ? result : "no answer from WhiteGate");
		break;
	}
	free(result);
	exit(1);
}

static void call_only(const char *method, const char *args) {
	free(call(method, args));
}

static JsonNode *call_json(const char *method) {
	char *s = call(method, NULL);
	JsonParser *p = json_parser_new();
	if (!json_parser_load_from_data(p, s, -1, NULL)) {
		fprintf(stderr, "whitegatectl: WhiteGate answered something unreadable\n");
		exit(1);
	}
	JsonNode *n = json_node_copy(json_parser_get_root(p));
	g_object_unref(p);
	free(s);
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
		: strcmp(mode, "hard") == 0 ? "strict (only what is allowed; nothing asked)"
		: "protecting (asks on the desktop)";
	printf("WhiteGate %s: %s\n", str(o, "version"), said);
	const gint64 paused = json_object_get_int_member_with_default(o, "paused_until", 0);
	const char *policy = str(o, "policy");
	if (strcmp(mode, "off") != 0 && *policy && strcmp(policy, "ok") != 0) {
		printf("  NOT PROTECTING: %s\n", strcmp(policy, "missing") == 0
			? "this system has no network/policy kernel module, so nothing can be stopped"
			: strcmp(policy, "busy") == 0 ? "another firewall decides about connections"
			: "could not take charge of connections (restart the computer)");
	}
	if (paused) {
		char *u = until(paused);
		printf("  paused until %s: nothing is stopped\n", u);
		g_free(u);
	} else if (strcmp(mode, "normal") == 0 && json_object_get_int_member_with_default(o, "desktops", 0) == 0) {
		printf("  no one is at the desktop to ask: only what the rules allow can connect\n");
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

static void print_question(JsonObject *q) {
	const bool in = strcmp(str(q, "dir"), "in") == 0;
	const char *host = *str(q, "host") ? str(q, "host") : str(q, "ip");
	printf("%3" G_GINT64_FORMAT "  %s %s %s port %" G_GINT64_FORMAT "/%s  (%s, %s)\n",
		json_object_get_int_member(q, "id"), str(q, "name"), in ? "<-" : "->", host,
		json_object_get_int_member_with_default(q, "port", 0), str(q, "proto"), str(q, "app"),
		str(q, "ask"));
	JsonArray *others = json_object_has_member(q, "others") ? json_object_get_array_member(q, "others") : NULL;
	if (others && json_array_get_length(others)) {
		printf("     and %u other places\n", json_array_get_length(others));
	}
}

static void pending(void) {
	JsonNode *n = call_json("GetPending");
	JsonArray *a = json_node_get_array(n);
	if (json_array_get_length(a) == 0) {
		printf("Nothing is waiting for an answer.\n");
	}
	for (guint i = 0; i < json_array_get_length(a); i++) {
		print_question(json_array_get_object_element(a, i));
	}
	json_node_unref(n);
}

static int agent(void) {
	int error = 0;
	const port_id events = wg_watch(1, &error);
	if (events < 0) {
		fprintf(stderr, "whitegatectl: could not register (%d)\n", error);
		return 1;
	}
	printf("Agent registered; questions follow.\n");
	fflush(stdout);
	for (;;) {
		const ssize_t size = port_buffer_size(events);
		if (size < 0) {
			return 1;
		}
		char *buf = g_malloc(size + 1);
		int32 code;
		const ssize_t n = read_port(events, &code, buf, size);
		if (n < 0) {
			g_free(buf);
			continue;
		}
		buf[n] = 0;
		JsonParser *p = json_parser_new();
		if (code == WG_MSG_EVENT && json_parser_load_from_data(p, buf, n, NULL)) {
			JsonObject *e = json_node_get_object(json_parser_get_root(p));
			const char *signal = str(e, "signal");
			JsonNode *arg = json_object_get_member(e, "arg");
			if (strcmp(signal, "Ask") == 0 && JSON_NODE_HOLDS_OBJECT(arg)) {
				printf("ask: ");
				print_question(json_node_get_object(arg));
			} else if (strcmp(signal, "AskDone") == 0) {
				printf("done: %" G_GINT64_FORMAT "\n", json_node_get_int(arg));
			} else {
				printf("changed: %s\n", json_node_get_string(arg));
			}
			fflush(stdout);
		}
		g_object_unref(p);
		g_free(buf);
	}
}

static int usage(void) {
	fprintf(stderr,
		"usage: whitegatectl status | pending\n"
		"       whitegatectl answer ID allow|deny [always]\n"
		"       whitegatectl allow NAME [TIME]    (NAME: /boot/system/bin/curl, package:curl)\n"
		"       whitegatectl disallow NAME\n"
		"       whitegatectl pause [TIME] | resume\n"
		"       whitegatectl on | off\n"
		"       whitegatectl mode off|log|normal|hard\n"
		"       whitegatectl agent\n"
		"       whitegatectl call METHOD [JSON-ARGS]\n"
		"TIME: 30s, 10m, 2h (15m if not given)\n");
	return 2;
}

int main(int argc, char **argv) {
	const char *cmd = argc > 1 ? argv[1] : "status";
	char args[1024];
	if (strcmp(cmd, "status") == 0) {
		status();
	} else if (strcmp(cmd, "pending") == 0) {
		pending();
	} else if (strcmp(cmd, "answer") == 0 && argc >= 4) {
		const bool allow = strcmp(argv[3], "allow") == 0;
		if (!allow && strcmp(argv[3], "deny") != 0) {
			return usage();
		}
		const bool always = argc > 4 && strcmp(argv[4], "always") == 0;
		snprintf(args, sizeof(args), "[%d,\"{\\\"allow\\\":%s,\\\"remember\\\":\\\"%s\\\"}\"]",
			atoi(argv[2]), allow ? "true" : "false", always ? "always" : "once");
		call_only("Answer", args);
		printf("Answered.\n");
	} else if ((strcmp(cmd, "allow") == 0 || strcmp(cmd, "disallow") == 0) && argc >= 3) {
		const bool allow = strcmp(cmd, "allow") == 0;
		const guint s = allow ? seconds_of(argc > 3 ? argv[3] : "15m") : 0;
		char *name = wg_json_quote(argv[2]);
		snprintf(args, sizeof(args), "[%s,%u]", name, s);
		free(name);
		call_only("AllowFor", args);
		if (allow) {
			char *u = until((gint64)time(NULL) + s);
			printf("%s is allowed until %s.\n", argv[2], u);
			g_free(u);
		} else {
			printf("%s: back to its rule.\n", argv[2]);
		}
	} else if (strcmp(cmd, "pause") == 0) {
		const guint s = seconds_of(argc > 2 ? argv[2] : "15m");
		snprintf(args, sizeof(args), "[%u]", s);
		call_only("Pause", args);
		char *u = until((gint64)time(NULL) + s);
		printf("Paused until %s: nothing is stopped meanwhile.\n", u);
		g_free(u);
	} else if (strcmp(cmd, "resume") == 0) {
		call_only("Pause", "[0]");
		printf("Protecting again.\n");
	} else if (strcmp(cmd, "on") == 0 || strcmp(cmd, "off") == 0) {
		call_only("SetEnabled", strcmp(cmd, "on") == 0 ? "[true]" : "[false]");
		status();
	} else if (strcmp(cmd, "mode") == 0 && argc >= 3) {
		char *mode = wg_json_quote(argv[2]);
		snprintf(args, sizeof(args), "[%s]", mode);
		free(mode);
		call_only("SetMode", args);
		status();
	} else if (strcmp(cmd, "agent") == 0) {
		return agent();
	} else if (strcmp(cmd, "call") == 0 && argc >= 3) {
		char *r = call(argv[2], argc > 3 ? argv[3] : NULL);
		printf("%s\n", r);
		free(r);
	} else {
		return usage();
	}
	return 0;
}
