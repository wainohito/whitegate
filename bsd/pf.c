/* WhiteGate for NextBSD: who may connect from outside, with pf.
 *
 * A choice per program waiting for connections (its record key, app_id):
 * "any" (every network), "lan" (the networks this computer is on) or
 * "none", and "any" for a while (until, then back). Kept in inbound.json
 * in the state directory:
 *
 *   { "on": true, "pf_was_on": false,
 *     "services": { APP: { "accept": "lan", "until": 0, "back": "" } } }
 *
 * The rules go in the pf anchor "whitegate". NextBSD has no pf.conf and pf
 * is off: when the main ruleset is empty, it is given one line that reads
 * the anchor, and pf is turned on; when WhiteGate's rules are no longer
 * wanted, the anchor is emptied, and pf turned off again if it was off
 * before. Main rules from elsewhere are left alone (and the anchor is then
 * not read: that is reported, not changed).
 *
 * What is refused: new TCP connections and UDP packets coming in, on the
 * network interfaces, to the ports of the programs not chosen for: from the
 * LAN passed for "lan", the rest dropped. Answers to what this computer
 * sent pass (the anchor keeps state for everything going out), and so does
 * every port nobody waits on.
 * Never refused: DHCP (67, 68, 546, 547 udp), whose answers come before
 * this computer knows its network. Turning it on keeps the programs
 * waiting then working on the LAN; one that starts waiting later is
 * refused until someone chooses. Same as WhiteGate Lite for macOS. */
#include "wg.h"
#include "bsd.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>

#define ANCHOR "whitegate"
#define PFCTL "/sbin/pfctl"

typedef struct {
	char *accept;
	gint64 until; /* 0: for good */
	char *back;
} Rule;

static char *path;
static bool on, pf_was_on, we_turned_pf_on;
static GHashTable *services; /* app -> Rule */
static char *problem;        /* why the rules are not working, or NULL */
static char *loaded;         /* the anchor's rules as last loaded */
static guint tick;

static const char *const always_open[] = { "67/udp", "68/udp", "546/udp", "547/udp", NULL };

static void rule_free(gpointer p) {
	Rule *r = p;
	g_free(r->accept);
	g_free(r->back);
	g_free(r);
}

static Rule *rule_new(const char *accept, gint64 until, const char *back) {
	Rule *r = g_new0(Rule, 1);
	r->accept = g_strdup(accept);
	r->until = until;
	r->back = g_strdup(back ? back : "");
	return r;
}

static bool valid(const char *accept) {
	return accept && (strcmp(accept, "any") == 0 || strcmp(accept, "lan") == 0 || strcmp(accept, "none") == 0);
}

static int openness(const char *accept) {
	return strcmp(accept, "any") == 0 ? 2 : strcmp(accept, "lan") == 0 ? 1 : 0;
}

static void set_problem(const char *p) {
	if (g_strcmp0(p, problem) != 0) {
		g_free(problem);
		problem = g_strdup(p);
		if (p) {
			g_warning("pf: %s", p);
		}
		wg_dbus_changed("inbound");
	}
}

/* --- Kept ---------------------------------------------------------------- */

static void load_state(void) {
	JsonParser *p = json_parser_new();
	if (json_parser_load_from_file(p, path, NULL) && JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))) {
		JsonObject *o = json_node_get_object(json_parser_get_root(p));
		on = json_object_get_boolean_member_with_default(o, "on", false);
		pf_was_on = json_object_get_boolean_member_with_default(o, "pf_was_on", false);
		JsonObject *s = json_object_has_member(o, "services") ? json_object_get_object_member(o, "services") : NULL;
		GList *names = s ? json_object_get_members(s) : NULL;
		for (GList *l = names; l; l = l->next) {
			JsonObject *r = json_object_get_object_member(s, l->data);
			const char *a = r ? json_object_get_string_member_with_default(r, "accept", NULL) : NULL;
			if (valid(a)) {
				g_hash_table_replace(services, g_strdup(l->data), rule_new(a,
					json_object_get_int_member_with_default(r, "until", 0),
					json_object_get_string_member_with_default(r, "back", "")));
			}
		}
		g_list_free(names);
	}
	g_object_unref(p);
}

static void build_services(JsonBuilder *b, bool all) {
	json_builder_begin_object(b);
	GHashTableIter it;
	gpointer k, v;
	g_hash_table_iter_init(&it, services);
	while (g_hash_table_iter_next(&it, &k, &v)) {
		Rule *r = v;
		json_builder_set_member_name(b, k);
		json_builder_begin_object(b);
		json_builder_set_member_name(b, "accept");
		json_builder_add_string_value(b, r->accept);
		if (r->until) {
			json_builder_set_member_name(b, "until");
			json_builder_add_int_value(b, r->until);
			if (all) {
				json_builder_set_member_name(b, "back");
				json_builder_add_string_value(b, r->back);
			}
		}
		json_builder_end_object(b);
	}
	json_builder_end_object(b);
}

static void save_state(void) {
	JsonBuilder *b = json_builder_new();
	json_builder_begin_object(b);
	json_builder_set_member_name(b, "on");
	json_builder_add_boolean_value(b, on);
	json_builder_set_member_name(b, "pf_was_on");
	json_builder_add_boolean_value(b, pf_was_on);
	json_builder_set_member_name(b, "services");
	build_services(b, true);
	json_builder_end_object(b);
	char *text = wg_json_finish(b);
	GError *e = NULL;
	if (!g_file_set_contents(path, text, -1, &e)) {
		g_warning("%s: %s", path, e->message);
		g_error_free(e);
	}
	g_free(text);
}

/* --- pfctl --------------------------------------------------------------- */

/* Runs pfctl (arguments up to NULL), input on its standard input if any;
 * its exit status, and what it wrote. */
static int pfctl(const char *input, char **out, char **err, ...) {
	GPtrArray *argv = g_ptr_array_new();
	g_ptr_array_add(argv, PFCTL);
	va_list ap;
	va_start(ap, err);
	for (const char *a; (a = va_arg(ap, const char *));) {
		g_ptr_array_add(argv, (gpointer)a);
	}
	va_end(ap);
	g_ptr_array_add(argv, NULL);
	int status = -1;
	char *o = NULL, *e = NULL;
	GError *error = NULL;
	GSubprocess *p = g_subprocess_newv((const char *const *)argv->pdata,
		G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE, &error);
	if (p && g_subprocess_communicate_utf8(p, input, NULL, &o, &e, &error)) {
		status = g_subprocess_get_if_exited(p) ? g_subprocess_get_exit_status(p) : -1;
	}
	g_clear_object(&p);
	if (error) {
		g_free(e);
		e = g_strdup(error->message);
		g_error_free(error);
	}
	g_ptr_array_free(argv, TRUE);
	if (out) {
		*out = o ? o : g_strdup("");
	} else {
		g_free(o);
	}
	if (err) {
		*err = e ? g_strstrip(e) : g_strdup("");
	} else {
		g_free(e);
	}
	return status;
}

static bool pf_enabled(void) {
	char *out = NULL;
	pfctl(NULL, &out, NULL, "-s", "info", NULL);
	bool yes = strstr(out, "Status: Enabled") != NULL;
	g_free(out);
	return yes;
}

/* Whether the main ruleset reads the anchor; when the main ruleset is empty
 * (no pf.conf on NextBSD), it is given the line that does. */
static bool anchor_point(void) {
	char *rules = NULL;
	pfctl(NULL, &rules, NULL, "-s", "rules", NULL);
	bool ok = strstr(rules, "anchor \"" ANCHOR "\"") != NULL;
	bool empty = !*g_strstrip(rules);
	g_free(rules);
	if (ok) {
		return true;
	}
	if (!empty) {
		set_problem("pf already has rules from elsewhere, which do not read WhiteGate's");
		return false;
	}
	/* (pfctl warns that /etc/pf.os is missing: OS fingerprints, not used.) */
	pfctl("anchor \"" ANCHOR "\"\n", NULL, NULL, "-f", "-", NULL);
	pfctl(NULL, &rules, NULL, "-s", "rules", NULL);
	ok = strstr(rules, "anchor \"" ANCHOR "\"") != NULL;
	g_free(rules);
	if (!ok) {
		set_problem("pf did not take the line that reads WhiteGate's rules");
	}
	return ok;
}

/* --- What is waiting ----------------------------------------------------- */

typedef struct {
	char *app;
	char *port; /* "22/tcp" */
} Waiting;

static void waiting_free(gpointer p) {
	Waiting *w = p;
	g_free(w->app);
	g_free(w->port);
	g_free(w);
}

/* The programs waiting for connections from other computers (not those
 * bound to the loopback address only). */
static GPtrArray *waiting(void) {
	GPtrArray *out = g_ptr_array_new_with_free_func(waiting_free);
	GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	const int families[] = { AF_INET, AF_INET6 };
	for (int f = 0; f < 2; f++) {
		for (int pi = 0; pi < 2; pi++) {
			const uint8_t proto = pi == 0 ? IPPROTO_TCP : IPPROTO_UDP;
			GArray *socks = wg_sock_dump(families[f], proto, proto == IPPROTO_TCP ? (1u << TCP_LISTEN) : ~0u);
			for (guint i = 0; i < socks->len; i++) {
				const WgSock *s = &g_array_index(socks, WgSock, i);
				if ((proto == IPPROTO_UDP && (s->t.rport != 0 || s->t.lport == 0))
						|| wg_addr_is_loopback(s->t.family, s->t.local)) {
					continue;
				}
				WgProc *p = wg_proc_for_inode(s->inode);
				if (!p) {
					continue; /* gone, or not known yet: next time */
				}
				char *key = g_strdup_printf("%s %u/%s", p->app_id, s->t.lport, wg_proto_name(proto));
				if (g_hash_table_add(seen, key)) {
					Waiting *w = g_new0(Waiting, 1);
					w->app = g_strdup(p->app_id);
					w->port = g_strdup_printf("%u/%s", s->t.lport, wg_proto_name(proto));
					g_ptr_array_add(out, w);
				}
				wg_proc_free(p);
			}
			g_array_free(socks, TRUE);
		}
	}
	g_hash_table_destroy(seen);
	return out;
}

static const char *accept_of(const char *app) {
	Rule *r = g_hash_table_lookup(services, app);
	return r ? r->accept : "none";
}

static bool is_always_open(const char *port) {
	for (int i = 0; always_open[i]; i++) {
		if (strcmp(port, always_open[i]) == 0) {
			return true;
		}
	}
	return false;
}

/* --- The rules ----------------------------------------------------------- */

static bool contains(GPtrArray *a, const char *s) {
	for (guint i = 0; i < a->len; i++) {
		if (strcmp(a->pdata[i], s) == 0) {
			return true;
		}
	}
	return false;
}

/* The network interfaces that are up (not lo0), and the networks this
 * computer is on, as "192.168.72.0/24"; fe80::/10 always. */
static void interfaces(GPtrArray *ifs, GPtrArray *nets) {
	g_ptr_array_add(nets, g_strdup("fe80::/10"));
	struct ifaddrs *all = NULL;
	if (getifaddrs(&all) != 0) {
		return;
	}
	for (struct ifaddrs *a = all; a; a = a->ifa_next) {
		if (!a->ifa_addr || !(a->ifa_flags & IFF_UP) || (a->ifa_flags & IFF_LOOPBACK)) {
			continue;
		}
		const int fam = a->ifa_addr->sa_family;
		if (fam != AF_INET && fam != AF_INET6) {
			continue;
		}
		if (!contains(ifs, a->ifa_name)) {
			g_ptr_array_add(ifs, g_strdup(a->ifa_name));
		}
		if (!a->ifa_netmask) {
			continue;
		}
		uint8_t addr[16], mask[16];
		const int len = fam == AF_INET ? 4 : 16;
		memcpy(addr, fam == AF_INET ? (void *)&((struct sockaddr_in *)a->ifa_addr)->sin_addr
			: (void *)&((struct sockaddr_in6 *)a->ifa_addr)->sin6_addr, len);
		memcpy(mask, fam == AF_INET ? (void *)&((struct sockaddr_in *)a->ifa_netmask)->sin_addr
			: (void *)&((struct sockaddr_in6 *)a->ifa_netmask)->sin6_addr, len);
		if (fam == AF_INET6 && addr[0] == 0xfe && (addr[1] & 0xc0) == 0x80) {
			continue; /* link-local: fe80::/10 already */
		}
		int bits = 0;
		for (int i = 0; i < len; i++) {
			addr[i] &= mask[i];
			for (int b = 7; b >= 0 && ((mask[i] >> b) & 1); b--) {
				bits++;
			}
		}
		char *ip = wg_addr_str(fam, addr);
		char *net = g_strdup_printf("%s/%d", ip, bits);
		g_free(ip);
		if (contains(nets, net)) {
			g_free(net);
		} else {
			g_ptr_array_add(nets, net);
		}
	}
	freeifaddrs(all);
}

static int by_string(gconstpointer a, gconstpointer b) {
	return strcmp(*(char *const *)a, *(char *const *)b);
}

static int by_number(gconstpointer a, gconstpointer b) {
	return atoi(*(char *const *)a) - atoi(*(char *const *)b);
}

/* "{ a b c }", or "a" alone. */
static char *list_of(GPtrArray *items, const char *sep) {
	if (items->len == 1) {
		return g_strdup(items->pdata[0]);
	}
	g_ptr_array_add(items, NULL);
	char *joined = g_strjoinv(sep, (char **)items->pdata);
	g_ptr_array_remove_index(items, items->len - 1);
	char *s = g_strdup_printf("{ %s }", joined);
	g_free(joined);
	return s;
}

/* The anchor's rules, from what each waiting port gets: when programs share
 * a port, the most open of theirs. */
static char *ruleset(GPtrArray *ws) {
	GHashTable *ports = g_hash_table_new(g_str_hash, g_str_equal); /* port -> accept */
	for (guint i = 0; i < ws->len; i++) {
		Waiting *w = ws->pdata[i];
		if (is_always_open(w->port)) {
			continue;
		}
		const char *a = accept_of(w->app);
		const char *had = g_hash_table_lookup(ports, w->port);
		if (!had || openness(a) > openness(had)) {
			g_hash_table_insert(ports, w->port, (gpointer)a);
		}
	}
	GString *s = g_string_new("# WhiteGate Lite: who may connect to the programs waiting here.\n");
	GPtrArray *ifs = g_ptr_array_new_with_free_func(g_free), *nets = g_ptr_array_new_with_free_func(g_free);
	interfaces(ifs, nets);
	if (ifs->len > 0) {
		g_ptr_array_sort(ifs, by_string);
		char *on_ifs = list_of(ifs, " "), *from = list_of(nets, ", ");
		/* What this computer sends is remembered (pf's default rule keeps
		 * no state), so that the answers pass even to a port that waits:
		 * ntpd asks from 123, and the time servers answer to 123. */
		g_string_append_printf(s, "pass out on %s all keep state\n", on_ifs);
		for (int pi = 0; pi < 2; pi++) {
			const char *proto = pi == 0 ? "tcp" : "udp";
			const char *flags = pi == 0 ? " flags S/SA" : "";
			for (int pass = 1; pass >= 0; pass--) {
				/* pass: the "lan" ports, from the LAN; then block: "lan" and "none". */
				GPtrArray *nums = g_ptr_array_new_with_free_func(g_free);
				GHashTableIter it;
				gpointer k, v;
				g_hash_table_iter_init(&it, ports);
				while (g_hash_table_iter_next(&it, &k, &v)) {
					const char *port = k, *a = v;
					const char *slash = strchr(port, '/');
					if (strcmp(slash + 1, proto) != 0) {
						continue;
					}
					if (strcmp(a, "lan") == 0 || (!pass && strcmp(a, "none") == 0)) {
						g_ptr_array_add(nums, g_strndup(port, slash - port));
					}
				}
				if (nums->len > 0) {
					g_ptr_array_sort(nums, by_number);
					char *pl = list_of(nums, " ");
					if (pass) {
						g_string_append_printf(s, "pass in quick on %s proto %s from %s to any port %s%s keep state\n",
							on_ifs, proto, from, pl, flags);
					} else {
						g_string_append_printf(s, "block drop in quick on %s proto %s from any to any port %s%s\n",
							on_ifs, proto, pl, flags);
					}
					g_free(pl);
				}
				g_ptr_array_free(nums, TRUE);
			}
		}
		g_free(on_ifs);
		g_free(from);
	}
	g_ptr_array_free(ifs, TRUE);
	g_ptr_array_free(nets, TRUE);
	g_hash_table_destroy(ports);
	return g_string_free(s, FALSE);
}

/* --- Applying ------------------------------------------------------------ */

static void take_down(void) {
	pfctl(NULL, NULL, NULL, "-a", ANCHOR, "-F", "rules", NULL);
	g_clear_pointer(&loaded, g_free);
	if (we_turned_pf_on || (!pf_was_on && pf_enabled())) {
		pfctl(NULL, NULL, NULL, "-d", NULL);
	}
	we_turned_pf_on = false;
}

/* Ends what was for a while; whether anything changed. */
static bool expire(void) {
	const gint64 now = time(NULL);
	bool changed = false;
	GHashTableIter it;
	gpointer k, v;
	g_hash_table_iter_init(&it, services);
	while (g_hash_table_iter_next(&it, &k, &v)) {
		Rule *r = v;
		if (r->until && r->until <= now) {
			g_free(r->accept);
			r->accept = g_strdup(valid(r->back) ? r->back : "none");
			r->until = 0;
			changed = true;
		}
	}
	return changed;
}

bool wg_pf_apply(void) {
	if (!services) {
		return true; /* before wg_pf_init */
	}
	bool changed = expire();
	if (!on) {
		if (changed) {
			save_state();
		}
		if (loaded) {
			take_down();
		}
		set_problem(NULL);
		return true;
	}
	GPtrArray *ws = waiting();
	/* New programs waiting: refused until someone chooses. */
	for (guint i = 0; i < ws->len; i++) {
		Waiting *w = ws->pdata[i];
		if (!g_hash_table_contains(services, w->app) && !is_always_open(w->port)) {
			g_hash_table_insert(services, g_strdup(w->app), rule_new("none", 0, NULL));
			g_message("pf: %s waits on %s: refused from outside until chosen", w->app, w->port);
			changed = true;
		}
	}
	if (changed) {
		save_state();
		wg_dbus_changed("inbound");
	}
	char *text = ruleset(ws);
	g_ptr_array_free(ws, TRUE);
	bool ok = true;
	if (!pf_enabled()) {
		pfctl(NULL, NULL, NULL, "-e", NULL);
		we_turned_pf_on = pf_enabled();
	}
	if (!anchor_point()) {
		ok = false;
	} else if (g_strcmp0(text, loaded) != 0) {
		char *err = NULL;
		if (pfctl(text, NULL, &err, "-a", ANCHOR, "-f", "-", NULL) == 0) {
			g_free(loaded);
			loaded = g_strdup(text);
			set_problem(NULL);
		} else {
			set_problem(*err ? err : "pf did not take WhiteGate's rules");
			ok = false;
		}
		g_free(err);
	} else {
		set_problem(pf_enabled() ? NULL : "pf is off");
	}
	g_free(text);
	return ok;
}

void wg_pf_remove(void) {
	if (tick) {
		g_source_remove(tick);
		tick = 0;
	}
	/* Quitting (launchd stops it, or the computer shuts down): the rules
	 * go with it, and pf back as it was. Started again, it loads them. */
	if (on || loaded) {
		take_down();
	}
}

static gboolean on_tick(gpointer data) {
	wg_pf_apply();
	return G_SOURCE_CONTINUE;
}

void wg_pf_init(const char *state) {
	path = g_build_filename(state, "inbound.json", NULL);
	services = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, rule_free);
	load_state();
	/* New listeners, the end of "for a while", changed addresses: every 15 s. */
	tick = g_timeout_add_seconds(15, on_tick, NULL);
}

/* --- D-Bus --------------------------------------------------------------- */

char *wg_pf_json(bool admin) {
	JsonBuilder *b = json_builder_new();
	json_builder_begin_object(b);
	json_builder_set_member_name(b, "on");
	json_builder_add_boolean_value(b, on);
	json_builder_set_member_name(b, "working");
	json_builder_add_boolean_value(b, on && loaded && !problem);
	json_builder_set_member_name(b, "problem");
	if (problem) {
		json_builder_add_string_value(b, problem);
	} else {
		json_builder_add_null_value(b);
	}
	json_builder_set_member_name(b, "services");
	build_services(b, false);
	json_builder_set_member_name(b, "always_open");
	json_builder_begin_array(b);
	for (int i = 0; always_open[i]; i++) {
		json_builder_add_string_value(b, always_open[i]);
	}
	json_builder_end_array(b);
	if (admin) {
		json_builder_set_member_name(b, "pf");
		json_builder_add_string_value(b, loaded ? loaded : "");
	}
	json_builder_end_object(b);
	return wg_json_finish(b);
}

/* Turning it on: the programs waiting now keep working on the LAN. */
void wg_pf_set_on(bool want) {
	if (want && !on) {
		pf_was_on = pf_enabled();
		GPtrArray *ws = waiting();
		for (guint i = 0; i < ws->len; i++) {
			Waiting *w = ws->pdata[i];
			if (!g_hash_table_contains(services, w->app)) {
				g_hash_table_insert(services, g_strdup(w->app), rule_new("lan", 0, NULL));
			}
		}
		g_ptr_array_free(ws, TRUE);
	}
	on = want;
	save_state();
	wg_pf_apply();
	wg_dbus_changed("inbound");
}

/* accept for good, or "any" for some minutes (then back to what it was). */
bool wg_pf_set_rule(const char *app, const char *accept, guint minutes, char **error) {
	if (!valid(accept)) {
		*error = g_strdup("accept is any, lan or none");
		return false;
	}
	Rule *before = g_hash_table_lookup(services, app);
	Rule *r;
	if (minutes > 0) {
		const char *back = before ? (before->until ? before->back : before->accept) : "none";
		r = rule_new("any", time(NULL) + (gint64)minutes * 60, back);
	} else {
		r = rule_new(accept, 0, NULL);
	}
	g_hash_table_replace(services, g_strdup(app), r);
	save_state();
	wg_pf_apply();
	wg_dbus_changed("inbound");
	return true;
}
