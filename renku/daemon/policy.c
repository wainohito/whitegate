/* Protection on RenkuOS: whitegated is the decider of the kernel's
 * connection policy (network/policy). The kernel asks about each new
 * connection (going out: a program's first connection to a place; coming
 * in: a new peer reaching a service) and holds it back until answered.
 * In place of nft.c, queue.c and the NFLOG part of main.c.
 *
 * Answered by the rules at once, or asked about (the person, through the
 * agent in their session) for at most ASK_SECS, as queue.c does: one
 * question per program at a time, a browser's many places added to the
 * question already shown.
 *
 * The kernel keeps each answer for a while (RULE_SECS, ONCE_SECS) and
 * forgets them when the rules change (wg_policy_flush()). In log mode
 * everything is allowed and recorded; off, whitegated detaches and the
 * kernel lets everything through. Stopped cleanly, it detaches too; if it
 * crashes, the kernel lets connections out but none in until it is back. */
#include "wg.h"

#include <net_policy.h>
#include <netinet/in.h>
#include <string.h>
#include <syscalls.h>
#include <time.h>
#include <unistd.h>

#define ASK_SECS 30
#define WG_PROGRAM "/boot/system/bin/whitegated"
/* "Allow this once": the same question isn't asked again for this long. */
#define ONCE_SECS 60
/* Places listed in one question, at most (more are held all the same). */
#define MAX_SHOWN 50
/* How long the kernel keeps an answer the rules gave (and until the rules
 * change). */
#define RULE_SECS 300
/* Not stopping anything (log mode, paused): kept briefly, so that the
 * record keeps up and a change of mode takes hold soon. */
#define RESTING_SECS 30
/* Refused for want of an answer: asked again after this. */
#define EXPIRED_SECS 5

typedef struct {
	char *rule;    /* what an answer is remembered by: host, "*.site" or address */
	char *host;    /* the place's name, or its address */
	char *ip;
	char *dns;     /* the name from DNS, if any (for the record) */
	WgProc *proc;
	WgTuple tuple;
	GArray *held;  /* net_policy_question: what the kernel waits on */
} Place;

typedef struct {
	guint id;
	char *key;
	char *kind;    /* "app", "host" or "inbound" */
	char *app;     /* program or service */
	char *dir;
	bool browser;
	GPtrArray *places; /* the first is the one it was asked about */
	gint64 deadline;
	guint timer;
	char *json;    /* the question, as the agent is told it */
} Ask;

typedef struct {
	int32 code;
	ssize_t size;
	uint8_t data[];
} PortMessage;

static port_id port = -1;
static bool attached;
static status_t attach_status = B_OK; /* the last attempt's */
static GHashTable *asks_by_key, *asks_by_id;
static GHashTable *once; /* key -> expiry (allowed/refused once) */
static guint next_id = 1;

static status_t policy_call(uint32 function, void *buffer, size_t size) {
	return _kern_generic_syscall(NET_POLICY_SYSCALLS, function, buffer, size);
}

/* ---- the kernel's side ---------------------------------------------- */

static void send_verdict(const net_policy_question *q, bool allow, uint32 seconds) {
	net_policy_verdict_info v;
	memset(&v, 0, sizeof(v));
	v.direction = q->direction;
	v.protocol = q->protocol;
	v.verdict = allow ? NET_POLICY_VERDICT_ALLOW : NET_POLICY_VERDICT_DENY;
	v.team = q->team;
	v.seconds = seconds;
	v.local = q->local;
	v.peer = q->peer;
	const status_t status = policy_call(NET_POLICY_VERDICTS, &v, sizeof(v));
	if (status != B_OK) {
		g_warning("could not answer the kernel: %s", strerror(status));
	}
}

static void address_of(const struct sockaddr_storage *s, uint8_t *addr, uint16_t *port) {
	if (s->ss_family == AF_INET) {
		const struct sockaddr_in *in = (const struct sockaddr_in *)s;
		memcpy(addr, &in->sin_addr, 4);
		*port = ntohs(in->sin_port);
	} else {
		const struct sockaddr_in6 *in6 = (const struct sockaddr_in6 *)s;
		memcpy(addr, &in6->sin6_addr, 16);
		*port = ntohs(in6->sin6_port);
	}
}

static bool tuple_of(const net_policy_question *q, WgTuple *t) {
	memset(t, 0, sizeof(*t));
	t->family = q->peer.ss_family;
	if (t->family != AF_INET && t->family != AF_INET6) {
		return false;
	}
	t->proto = q->protocol;
	address_of(&q->peer, t->remote, &t->rport);
	if (q->local.ss_family == t->family) {
		address_of(&q->local, t->local, &t->lport);
	}
	return true;
}

/* ---- questions (as queue.c) ------------------------------------------ */

static void place_free(gpointer data) {
	Place *pl = data;
	g_free(pl->rule);
	g_free(pl->host);
	g_free(pl->ip);
	g_free(pl->dns);
	wg_proc_free(pl->proc);
	g_array_free(pl->held, TRUE);
	g_free(pl);
}

static void ask_free(Ask *a) {
	if (a->timer) {
		g_source_remove(a->timer);
	}
	g_free(a->key);
	g_free(a->kind);
	g_free(a->app);
	g_free(a->dir);
	g_free(a->json);
	g_ptr_array_free(a->places, TRUE);
	g_free(a);
}

static void json_str(JsonBuilder *b, const char *k, const char *v) {
	if (v) {
		json_builder_set_member_name(b, k);
		json_builder_add_string_value(b, v);
	}
}

static void place_json(JsonBuilder *b, const Place *pl, bool in) {
	json_str(b, "host", pl->dns);
	json_str(b, "ip", pl->ip);
	json_str(b, "proto", wg_proto_name(pl->tuple.proto));
	json_builder_set_member_name(b, "port");
	json_builder_add_int_value(b, in ? pl->tuple.lport : pl->tuple.rport);
	json_builder_set_member_name(b, "lan");
	json_builder_add_boolean_value(b, wg_addr_is_lan(pl->tuple.family, pl->tuple.remote));
	if (g_str_has_prefix(pl->rule, "*.")) {
		json_str(b, "site", pl->rule);
	}
}

/* The question as the agent shows it: the first place, and the others. */
static void ask_describe(Ask *a) {
	const Place *first = g_ptr_array_index(a->places, 0);
	const bool in = strcmp(a->dir, "in") == 0;
	JsonBuilder *b = json_builder_new();
	json_builder_begin_object(b);
	json_builder_set_member_name(b, "id");
	json_builder_add_int_value(b, a->id);
	json_str(b, "ask", a->kind);
	wg_proc_to_json(first->proc, b);
	json_str(b, "dir", a->dir);
	place_json(b, first, in);
	json_builder_set_member_name(b, "browser");
	json_builder_add_boolean_value(b, a->browser);
	json_builder_set_member_name(b, "seconds");
	json_builder_add_int_value(b, MAX(1, (a->deadline - g_get_monotonic_time()) / G_USEC_PER_SEC));
	json_builder_set_member_name(b, "others");
	json_builder_begin_array(b);
	for (guint i = 1; i < a->places->len && i <= MAX_SHOWN; i++) {
		json_builder_begin_object(b);
		place_json(b, g_ptr_array_index(a->places, i), in);
		json_builder_end_object(b);
	}
	json_builder_end_array(b);
	json_builder_set_member_name(b, "more");
	json_builder_add_int_value(b, a->places->len > MAX_SHOWN + 1 ? a->places->len - MAX_SHOWN - 1 : 0);
	json_builder_end_object(b);
	g_free(a->json);
	a->json = wg_json_finish(b);
}

/* Every connection that waited for this question gets the answer. */
static void settle(Ask *a, bool allow, uint32 seconds) {
	for (guint i = 0; i < a->places->len; i++) {
		Place *pl = g_ptr_array_index(a->places, i);
		for (guint j = 0; j < pl->held->len; j++) {
			send_verdict(&g_array_index(pl->held, net_policy_question, j), allow, seconds);
		}
		g_array_set_size(pl->held, 0);
		wg_store_add(pl->proc, a->dir, &pl->tuple, pl->dns, !allow);
	}
	g_hash_table_remove(asks_by_key, a->key);
	g_hash_table_remove(asks_by_id, GUINT_TO_POINTER(a->id));
	wg_dbus_ask_done(a->id);
	ask_free(a);
}

static gboolean ask_expired(gpointer data) {
	Ask *a = data;
	a->timer = 0;
	g_message("no answer about %s: refused", a->key);
	settle(a, false, EXPIRED_SECS);
	return G_SOURCE_REMOVE;
}

static Place *place_new(WgProc *p, const WgTuple *t, const char *dns, char *rule) {
	Place *pl = g_new0(Place, 1);
	pl->rule = rule;
	pl->ip = wg_addr_str(t->family, t->remote);
	pl->dns = g_strdup(dns && *dns ? dns : NULL);
	pl->host = g_strdup(pl->dns ? pl->dns : pl->ip);
	pl->proc = p;
	pl->tuple = *t;
	pl->held = g_array_new(FALSE, FALSE, sizeof(net_policy_question));
	return pl;
}

/* Never asked about, whatever the rules: name lookups (DNS) and getting a
 * network address (DHCP), so the network keeps working (the nft table's
 * exceptions on Debian). */
static bool basic_service(bool out, const WgTuple *t) {
	if (out) {
		return t->rport == 53 || t->rport == 67 || t->rport == 547;
	}
	return t->proto == IPPROTO_UDP && (t->lport == 68 || t->lport == 546);
}

static void on_question(const net_policy_question *q) {
	WgTuple t;
	if (!tuple_of(q, &t)) {
		send_verdict(q, true, RULE_SECS);
		return;
	}
	const bool out = q->direction == NET_POLICY_OUTBOUND;
	if (q->team == getpid()) {
		/* whitegated itself (fetching filter lists). */
		send_verdict(q, true, 0);
		return;
	}
	WgProc *p = wg_proc_for_team(q->team);
	if (!p) {
		p = wg_proc_unknown(0, false); /* gone already */
	}
	if (out && p->exe && strcmp(p->exe, WG_PROGRAM) == 0) {
		/* whitegate-fetch, for whitegated (team.cpp names a helper among
		 * the libraries by the program that started it). */
		wg_proc_free(p);
		send_verdict(q, true, 0);
		return;
	}
	const char *dns = wg_dns_name(t.family, t.remote);
	const uint32 keep = wg_rules_resting() ? RESTING_SECS : RULE_SECS;
	if (g_getenv("WG_DEBUG")) {
		char *ip = wg_addr_str(t.family, t.remote);
		g_message("%s %s %s:%u app=%s host=%s", out ? "out" : "in", wg_proto_name(t.proto), ip,
			out ? t.rport : t.lport, p->app_id, dns ? dns : "-");
		g_free(ip);
	}
	if (basic_service(out, &t)) {
		wg_store_add(p, out ? "out" : "in", &t, dns, false);
		wg_proc_free(p);
		send_verdict(q, true, RULE_SECS);
		return;
	}
	const char *list = out && !wg_rules_resting() ? wg_adblock_match(dns) : NULL;
	if (list) {
		/* An ad or tracker on a chosen list: refused, never asked. */
		wg_adblock_count(dns, list, p->name_ja ? p->name_ja : p->name);
		wg_proc_free(p);
		send_verdict(q, false, RULE_SECS);
		return;
	}
	WgVerdict v = out ? wg_decide_out(p, &t, dns) : wg_decide_in(p, &t);
	/* A program already gone before it could be named: refused and
	 * recorded rather than asked about (see queue.c). */
	if (v == WG_ASK && strcmp(p->app_id, "(unknown)") == 0) {
		v = WG_REJECT;
	}
	if (v != WG_ASK) {
		wg_store_add(p, out ? "out" : "in", &t, dns, v == WG_REJECT);
		wg_proc_free(p);
		send_verdict(q, v == WG_ALLOW, keep);
		return;
	}
	/* What the question is about, and which question it joins. */
	char *ip = wg_addr_str(t.family, t.remote);
	const char *kind = !out ? "inbound" : wg_rules_find_app(p) ? "host" : "app";
	char *rule = out ? wg_place_rule(p, dns, ip) : g_strdup(ip);
	char *key = strcmp(kind, "inbound") == 0 ? g_strdup_printf("in|%s|%s", p->app_id, ip)
		: g_strdup_printf("%s|%s", kind, p->app_id);
	char *once_key = strcmp(kind, "host") == 0 ? g_strdup_printf("host|%s|%s", p->app_id, rule) : g_strdup(key);
	g_free(ip);
	/* Answered "this once" a moment ago. */
	gpointer until = g_hash_table_lookup(once, once_key);
	g_free(once_key);
	if (until && GPOINTER_TO_SIZE(until) > (gsize)time(NULL)) {
		const bool allow = !(GPOINTER_TO_SIZE(until) & 1); /* odd: refused */
		wg_store_add(p, out ? "out" : "in", &t, dns, !allow);
		wg_proc_free(p);
		send_verdict(q, allow, ONCE_SECS);
		g_free(rule);
		g_free(key);
		return;
	}
	Ask *a = g_hash_table_lookup(asks_by_key, key);
	Place *pl = NULL;
	if (a) {
		for (guint i = 0; i < a->places->len && !pl; i++) {
			Place *x = g_ptr_array_index(a->places, i);
			if (strcmp(x->rule, rule) == 0) {
				pl = x;
			}
		}
		if (pl) {
			g_free(rule);
			wg_proc_free(p);
		} else {
			/* A new place for the question already shown. */
			pl = place_new(p, &t, dns, rule);
			g_ptr_array_add(a->places, pl);
			ask_describe(a);
			wg_dbus_ask(a->json);
		}
		g_free(key);
	} else {
		a = g_new0(Ask, 1);
		a->id = next_id++;
		a->key = key;
		a->kind = g_strdup(kind);
		a->app = g_strdup(p->app_id);
		a->dir = g_strdup(out ? "out" : "in");
		a->browser = p->browser;
		a->places = g_ptr_array_new_with_free_func(place_free);
		pl = place_new(p, &t, dns, rule);
		g_ptr_array_add(a->places, pl);
		a->deadline = g_get_monotonic_time() + ASK_SECS * G_USEC_PER_SEC;
		a->timer = g_timeout_add_seconds(ASK_SECS, ask_expired, a);
		g_hash_table_insert(asks_by_key, a->key, a);
		g_hash_table_insert(asks_by_id, GUINT_TO_POINTER(a->id), a);
		ask_describe(a);
		wg_dbus_ask(a->json);
	}
	g_array_append_val(pl->held, *q);
}

/* "Once" answers are kept a minute; the low bit says refused. */
static void remember_once(const char *key, bool allow) {
	gsize until = (gsize)time(NULL) + ONCE_SECS;
	until = allow ? (until & ~(gsize)1) : (until | 1);
	g_hash_table_replace(once, g_strdup(key), GSIZE_TO_POINTER(until));
}

/* The person's answer: {"allow": true, "remember": "once" | "hour" | "always",
 * "net": "internet" | "lan"}. It applies to every place in the question. */
bool wg_queue_answer(guint id, const char *json, char **error) {
	Ask *a = g_hash_table_lookup(asks_by_id, GUINT_TO_POINTER(id));
	if (!a) {
		*error = g_strdup("That question has already been answered or has expired.");
		return false;
	}
	JsonParser *parser = json_parser_new();
	if (!json_parser_load_from_data(parser, json, -1, NULL) ||
			!JSON_NODE_HOLDS_OBJECT(json_parser_get_root(parser))) {
		g_object_unref(parser);
		*error = g_strdup("The answer isn't JSON.");
		return false;
	}
	JsonObject *o = json_node_get_object(json_parser_get_root(parser));
	const bool allow = json_object_get_boolean_member_with_default(o, "allow", FALSE);
	const char *remember = json_object_get_string_member_with_default(o, "remember", "once");
	const char *net = json_object_get_string_member_with_default(o, "net", "internet");
	const Place *first = g_ptr_array_index(a->places, 0);
	bool saved = false;
	if (strcmp(a->kind, "app") == 0) {
		if (strcmp(remember, "always") == 0) {
			json_object_set_string_member(wg_rules_app(a->app, true), "net", allow ? net : "none");
			saved = true;
		} else {
			remember_once(a->key, allow);
		}
	} else if (strcmp(a->kind, "host") == 0) {
		for (guint i = 0; i < a->places->len; i++) {
			const Place *pl = g_ptr_array_index(a->places, i);
			if (strcmp(remember, "always") == 0) {
				wg_rules_set_host(a->app, pl->rule, allow ? "allow" : "deny");
				saved = true;
			} else {
				char *k = g_strdup_printf("host|%s|%s", a->app, pl->rule);
				remember_once(k, allow);
				g_free(k);
			}
		}
	} else if (strcmp(remember, "always") == 0) {
		wg_rules_set_peer(a->app, first->ip, allow ? 0 : -1);
		saved = true;
	} else if (strcmp(remember, "hour") == 0 && allow) {
		wg_rules_set_peer(a->app, first->ip, (gint64)time(NULL) + 3600);
		saved = true;
	} else {
		remember_once(a->key, allow);
	}
	if (saved) {
		wg_rules_save();
		wg_dbus_changed("rules"); /* (the kernel forgets its answers) */
	}
	g_object_unref(parser);
	settle(a, allow, saved ? RULE_SECS : ONCE_SECS);
	return true;
}

char *wg_queue_pending_json(void) {
	JsonBuilder *b = json_builder_new();
	json_builder_begin_array(b);
	GHashTableIter it;
	gpointer k, v;
	g_hash_table_iter_init(&it, asks_by_id);
	while (g_hash_table_iter_next(&it, &k, &v)) {
		ask_describe(v);
		JsonParser *parser = json_parser_new();
		if (json_parser_load_from_data(parser, ((Ask *)v)->json, -1, NULL)) {
			json_builder_add_value(b, json_node_copy(json_parser_get_root(parser)));
		}
		g_object_unref(parser);
	}
	json_builder_end_array(b);
	return wg_json_finish(b);
}

/* ---- the port ---------------------------------------------------------- */

static gboolean on_message(gpointer data) {
	PortMessage *m = data;
	if (!attached) {
		return G_SOURCE_REMOVE; /* asked before detaching: the kernel no longer waits */
	}
	if (m->code == NET_POLICY_QUESTION && m->size == (ssize_t)sizeof(net_policy_question)) {
		on_question((const net_policy_question *)m->data);
	} else if (m->code == NET_POLICY_DNS_ANSWER && m->size > (ssize_t)sizeof(net_policy_dns)) {
		wg_dns_feed(m->data + sizeof(net_policy_dns), m->size - sizeof(net_policy_dns));
	}
	return G_SOURCE_REMOVE;
}

/* Reads the port in a thread of its own; each message is handled in the
 * main loop. */
static int32 read_port_loop(void *data) {
	for (;;) {
		ssize_t size = port_buffer_size(port);
		if (size < 0) {
			return 0; /* the port is gone: whitegated is quitting */
		}
		PortMessage *m = g_malloc(sizeof(PortMessage) + size);
		m->size = read_port(port, &m->code, m->data, size);
		if (m->size < 0) {
			g_free(m);
			continue;
		}
		/* whitegated's own connections (fetching filter lists): answered
		 * here, as the main loop may be the one waiting in connect(). */
		if (m->code == NET_POLICY_QUESTION && m->size == (ssize_t)sizeof(net_policy_question)
				&& ((const net_policy_question *)m->data)->team == getpid()) {
			send_verdict((const net_policy_question *)m->data, true, 0);
			g_free(m);
			continue;
		}
		g_main_context_invoke_full(NULL, G_PRIORITY_HIGH, on_message, m, g_free);
	}
}

bool wg_policy_start(void) {
	asks_by_key = g_hash_table_new(g_str_hash, g_str_equal);
	asks_by_id = g_hash_table_new(g_direct_hash, g_direct_equal);
	once = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	port = create_port(1024, "WhiteGate policy");
	if (port < 0) {
		g_warning("create_port: %s", strerror(port));
		return false;
	}
	const thread_id reader = spawn_thread(read_port_loop, "policy reader", B_NORMAL_PRIORITY + 1, NULL);
	if (reader < 0 || resume_thread(reader) != B_OK) {
		g_warning("could not start the policy reader");
		return false;
	}
	return true;
}

static void attach(void) {
	if (attached) {
		return;
	}
	const status_t status = policy_call(NET_POLICY_ATTACH, &port, sizeof(port));
	attach_status = status;
	if (status != B_OK) {
		g_warning("could not attach to the connection policy: %s%s", strerror(status),
			status == B_BUSY ? " (another firewall decides)" : "");
		return;
	}
	attached = true;
}

static void detach(void) {
	if (!attached) {
		return;
	}
	policy_call(NET_POLICY_DETACH, NULL, 0);
	attached = false;
	/* What waited is let go by the kernel; the questions go too. */
	GList *asks = g_hash_table_get_values(asks_by_id);
	for (GList *l = asks; l; l = l->next) {
		Ask *a = l->data;
		g_hash_table_remove(asks_by_key, a->key);
		g_hash_table_remove(asks_by_id, GUINT_TO_POINTER(a->id));
		wg_dbus_ask_done(a->id);
		ask_free(a);
	}
	g_list_free(asks);
}

void wg_policy_apply(const char *mode) {
	if (strcmp(mode, "off") == 0) {
		detach(); /* nothing at all: not even recorded */
		return;
	}
	attach();
	wg_policy_flush();
}

const char *wg_policy_state(void) {
	if (attached || attach_status == B_OK) {
		return "ok";
	}
	/* No generic syscall by that name: the kernel has no network/policy
	 * module (a RenkuOS without it). */
	return attach_status == B_BUSY ? "busy"
		: attach_status == B_NAME_NOT_FOUND || attach_status == B_BAD_VALUE
			|| attach_status == B_ENTRY_NOT_FOUND ? "missing" : "failed";
}

void wg_policy_flush(void) {
	if (attached) {
		policy_call(NET_POLICY_FLUSH, NULL, 0);
	}
}

void wg_policy_stop(void) {
	detach();
}
