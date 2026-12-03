/* Protection: the first packet of each new connection waits in a queue
 * (NFQUEUE) while whitegated decides. Its socket still exists then, so the
 * program is always known. Allowed, it goes on; refused, it is sent round
 * again with a mark that the table rejects (the program gets "refused" at
 * once rather than waiting); asked about, it waits for an answer from the
 * person (the agent in their session), for at most ASK_SECS.
 *
 * One question per program at a time: a browser opening a page reaches
 * many places at once, and they are added to the question already shown
 * ("and 5 other places") rather than each asked on its own. */
#include "wg.h"

#include <arpa/inet.h>
#include <errno.h>
#include <glib-unix.h>
#include <libnetfilter_queue/libnetfilter_queue.h>
#include <linux/netfilter.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define ASK_SECS 30
/* "Allow this once": the same question isn't asked again for this long. */
#define ONCE_SECS 60
/* Places listed in one question, at most (more are held all the same). */
#define MAX_SHOWN 50

typedef struct {
	struct nfq_q_handle *qh;
	uint32_t id;
} Held;

/* One place a question is about, and the packets waiting for it. */
typedef struct {
	char *rule;    /* what an answer is remembered by: host, "*.site" or address */
	char *host;    /* the place's name, or its address */
	char *ip;
	char *dns;     /* the name from DNS, if any (for the record) */
	WgProc *proc;
	WgTuple tuple;
	GArray *held;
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

static struct nfq_handle *nfq;
static struct nfq_q_handle *q_out, *q_in;
static GHashTable *asks_by_key, *asks_by_id;
static GHashTable *once; /* key -> expiry (allowed/refused once) */
static guint next_id = 1;

static void verdict(struct nfq_q_handle *qh, uint32_t id, bool allow) {
	if (allow) {
		nfq_set_verdict(qh, id, NF_ACCEPT, 0, NULL);
	} else {
		nfq_set_verdict2(qh, id, NF_REPEAT, WG_MARK_REJECT, 0, NULL);
	}
}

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

/* Every packet that waited for this question gets the answer. */
static void settle(Ask *a, bool allow) {
	for (guint i = 0; i < a->places->len; i++) {
		Place *pl = g_ptr_array_index(a->places, i);
		for (guint j = 0; j < pl->held->len; j++) {
			const Held *h = &g_array_index(pl->held, Held, j);
			verdict(h->qh, h->id, allow);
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
	settle(a, false);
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
	pl->held = g_array_new(FALSE, FALSE, sizeof(Held));
	return pl;
}

static int on_packet(struct nfq_q_handle *qh, struct nfgenmsg *msg, struct nfq_data *nfa, void *data) {
	const bool out = GPOINTER_TO_INT(data) == WG_QUEUE_OUT;
	struct nfqnl_msg_packet_hdr *ph = nfq_get_msg_packet_hdr(nfa);
	const uint32_t id = ph ? ntohl(ph->packet_id) : 0;
	unsigned char *payload = NULL;
	const int len = nfq_get_payload(nfa, &payload);
	WgTuple t = { 0 };
	const uint8_t *l4, *src, *dst;
	int l4len;
	if (len <= 0 || !wg_parse_packet(payload, len, &t, &l4, &l4len, &src, &dst)) {
		verdict(qh, id, true); /* not TCP or UDP over IP: not ours to judge */
		return 0;
	}
	if (t.proto == IPPROTO_TCP && !wg_tcp_syn_only(&t, l4, l4len)) {
		/* A connection that was already open (when protection began):
		 * never cut off, whatever its program. */
		verdict(qh, id, true);
		return 0;
	}
	wg_tuple_fill(&t, src, dst, l4, out);
	WgProc *p = wg_attribute(&t, out);
	/* Its socket already closed (the program gave the connection up
	 * before this was looked at): the kernel still says whose it was,
	 * as it was when the packet was queued. */
	uint32_t quid;
	if (out && p->pid == 0 && p->uid == (uid_t)-1 && strcmp(p->app_id, "(unknown)") == 0 &&
			nfq_get_uid(nfa, &quid)) {
		wg_proc_free(p);
		p = wg_proc_unknown(quid, true);
	}
	const char *dns = wg_dns_name(t.family, t.remote);
	if (p->pid == getpid()) {
		/* whitegated itself (fetching filter lists). */
		wg_proc_free(p);
		verdict(qh, id, true);
		return 0;
	}
	const char *list = out ? wg_adblock_match(dns) : NULL;
	if (list) {
		/* An ad or tracker on a chosen list: refused, never asked. */
		wg_adblock_count(dns, list, p->name_ja ? p->name_ja : p->name);
		wg_proc_free(p);
		verdict(qh, id, false);
		return 0;
	}
	if (!out && strcmp(p->app_id, "(closed)") == 0) {
		/* Nothing listens: the system says so itself. */
		wg_store_add(p, "in", &t, dns, false);
		wg_proc_free(p);
		verdict(qh, id, true);
		return 0;
	}
	WgVerdict v = out ? wg_decide_out(p, &t, dns) : wg_decide_in(p, &t);
	/* A connection whose program can't be seen: almost always one its
	 * program gave up before WhiteGate looked (it closed the socket within
	 * milliseconds, as browsers and apt do with the slower of an IPv4 and
	 * an IPv6 attempt). Asking would show a question about "an unknown
	 * program" that nothing waits for, and allowing it would let every
	 * unseen program through: refused, and recorded. */
	if (v == WG_ASK && out && strcmp(p->app_id, "(unknown)") == 0) {
		v = WG_REJECT;
	}
	if (v != WG_ASK) {
		wg_store_add(p, out ? "out" : "in", &t, dns, v == WG_REJECT);
		wg_proc_free(p);
		verdict(qh, id, v == WG_ALLOW);
		return 0;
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
	if (until && GPOINTER_TO_SIZE(until) > (gsize)time(NULL)) {
		const bool allow = !(GPOINTER_TO_SIZE(until) & 1); /* odd: refused */
		wg_store_add(p, out ? "out" : "in", &t, dns, !allow);
		wg_proc_free(p);
		verdict(qh, id, allow);
		g_free(rule);
		g_free(key);
		g_free(once_key);
		return 0;
	}
	g_free(once_key);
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
	const Held h = { qh, id };
	g_array_append_val(pl->held, h);
	return 0;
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
		wg_dbus_changed("rules");
	}
	g_object_unref(parser);
	settle(a, allow);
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

static gboolean on_readable(gint fd, GIOCondition cond, gpointer data) {
	char buf[65536] __attribute__((aligned));
	for (;;) {
		const ssize_t n = recv(fd, buf, sizeof(buf), MSG_DONTWAIT);
		if (n > 0) {
			nfq_handle_packet(nfq, buf, n);
			continue;
		}
		if (n < 0 && errno == ENOBUFS) {
			continue;
		}
		break;
	}
	return G_SOURCE_CONTINUE;
}

bool wg_queue_start(void) {
	asks_by_key = g_hash_table_new(g_str_hash, g_str_equal);
	asks_by_id = g_hash_table_new(g_direct_hash, g_direct_equal);
	once = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	nfq = nfq_open();
	if (!nfq) {
		g_warning("nfq_open: %s", g_strerror(errno));
		return false;
	}
	q_out = nfq_create_queue(nfq, WG_QUEUE_OUT, on_packet, GINT_TO_POINTER(WG_QUEUE_OUT));
	q_in = nfq_create_queue(nfq, WG_QUEUE_IN, on_packet, GINT_TO_POINTER(WG_QUEUE_IN));
	if (!q_out || !q_in) {
		g_warning("nfq_create_queue: %s", g_strerror(errno));
		return false;
	}
	struct nfq_q_handle *qs[] = { q_out, q_in };
	for (int i = 0; i < 2; i++) {
		nfq_set_mode(qs[i], NFQNL_COPY_PACKET, 128);
		nfq_set_queue_maxlen(qs[i], 4096);
		/* A full queue lets packets through rather than dropping them. */
		nfq_set_queue_flags(qs[i], NFQA_CFG_F_FAIL_OPEN, NFQA_CFG_F_FAIL_OPEN);
		/* The owner of the packet's socket, taken when it is queued. */
		nfq_set_queue_flags(qs[i], NFQA_CFG_F_UID_GID, NFQA_CFG_F_UID_GID);
	}
	const int size = 4 * 1024 * 1024;
	const int fd = nfq_fd(nfq);
	if (setsockopt(fd, SOL_SOCKET, SO_RCVBUFFORCE, &size, sizeof(size)) < 0) {
		setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));
	}
	g_unix_fd_add(fd, G_IO_IN, on_readable, NULL);
	return true;
}
