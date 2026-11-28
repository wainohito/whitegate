/* Protection: the first packet of each new connection waits in a queue
 * (NFQUEUE) while whitegated decides. Its socket still exists then, so the
 * program is always known. Allowed, it goes on; refused, it is sent round
 * again with a mark that the table rejects (the program gets "refused" at
 * once rather than waiting); asked about, it waits for an answer from the
 * person (the agent in their session), for at most ASK_SECS. */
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

#define ASK_SECS 30
/* "Allow this once": the same question isn't asked again for this long. */
#define ONCE_SECS 60

typedef struct {
	struct nfq_q_handle *qh;
	uint32_t id;
} Held;

typedef struct {
	guint id;
	char *key;
	char *kind;    /* "app", "host" or "inbound" */
	char *app;     /* program or service */
	char *host;    /* the place's name, or its address */
	char *ip;
	char *json;    /* the question, as the agent is told it */
	GArray *held;
	guint timer;
	WgProc *proc;
	WgTuple tuple;
	char *dir;
	char *dns;     /* the name from DNS, if any (for the record) */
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

static void ask_free(Ask *a) {
	if (a->timer) {
		g_source_remove(a->timer);
	}
	g_free(a->key);
	g_free(a->kind);
	g_free(a->app);
	g_free(a->host);
	g_free(a->ip);
	g_free(a->json);
	g_free(a->dir);
	g_free(a->dns);
	g_array_free(a->held, TRUE);
	wg_proc_free(a->proc);
	g_free(a);
}

/* Every packet that waited for this question gets the answer. */
static void settle(Ask *a, bool allow) {
	for (guint i = 0; i < a->held->len; i++) {
		const Held *h = &g_array_index(a->held, Held, i);
		verdict(h->qh, h->id, allow);
	}
	g_array_set_size(a->held, 0);
	wg_store_add(a->proc, a->dir, &a->tuple, a->dns, !allow);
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

static void json_str(JsonBuilder *b, const char *k, const char *v) {
	if (v) {
		json_builder_set_member_name(b, k);
		json_builder_add_string_value(b, v);
	}
}

static Ask *ask_new(const char *key, const char *kind, WgProc *p, const char *dir,
		const WgTuple *t, const char *dns) {
	Ask *a = g_new0(Ask, 1);
	a->id = next_id++;
	a->key = g_strdup(key);
	a->kind = g_strdup(kind);
	a->app = g_strdup(p->app_id);
	a->ip = wg_addr_str(t->family, t->remote);
	a->host = g_strdup(dns && *dns ? dns : a->ip);
	a->dns = g_strdup(dns);
	a->dir = g_strdup(dir);
	a->tuple = *t;
	a->proc = p;
	a->held = g_array_new(FALSE, FALSE, sizeof(Held));
	JsonBuilder *b = json_builder_new();
	json_builder_begin_object(b);
	json_builder_set_member_name(b, "id");
	json_builder_add_int_value(b, a->id);
	json_str(b, "ask", kind);
	wg_proc_to_json(p, b);
	json_str(b, "dir", dir);
	json_str(b, "proto", wg_proto_name(t->proto));
	json_str(b, "host", dns);
	json_str(b, "ip", a->ip);
	json_builder_set_member_name(b, "port");
	json_builder_add_int_value(b, strcmp(dir, "in") == 0 ? t->lport : t->rport);
	json_builder_set_member_name(b, "lan");
	json_builder_add_boolean_value(b, wg_addr_is_lan(t->family, t->remote));
	json_builder_set_member_name(b, "seconds");
	json_builder_add_int_value(b, ASK_SECS);
	json_builder_end_object(b);
	a->json = wg_json_finish(b);
	a->timer = g_timeout_add_seconds(ASK_SECS, ask_expired, a);
	g_hash_table_insert(asks_by_key, a->key, a);
	g_hash_table_insert(asks_by_id, GUINT_TO_POINTER(a->id), a);
	return a;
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
	const char *dns = wg_dns_name(t.family, t.remote);
	if (!out && strcmp(p->app_id, "(closed)") == 0) {
		/* Nothing listens: the system says so itself. */
		wg_store_add(p, "in", &t, dns, false);
		wg_proc_free(p);
		verdict(qh, id, true);
		return 0;
	}
	WgVerdict v = out ? wg_decide_out(p, &t, dns) : wg_decide_in(p, &t);
	/* The question, when there is one: what it is about. */
	char *ip = wg_addr_str(t.family, t.remote);
	const char *kind = !out ? "inbound" : wg_rules_app(p->app_id, false) ? "host" : "app";
	char *key = strcmp(kind, "app") == 0 ? g_strdup_printf("app|%s", p->app_id)
		: strcmp(kind, "host") == 0 ? g_strdup_printf("host|%s|%s", p->app_id, dns && *dns ? dns : ip)
		: g_strdup_printf("in|%s|%s", p->app_id, ip);
	g_free(ip);
	if (v == WG_ASK) {
		/* Answered "this once" a moment ago. */
		gpointer until = g_hash_table_lookup(once, key);
		if (until && GPOINTER_TO_SIZE(until) > (gsize)time(NULL)) {
			v = WG_ALLOW;
		}
	}
	if (v == WG_ASK) {
		Ask *a = g_hash_table_lookup(asks_by_key, key);
		if (!a) {
			a = ask_new(key, kind, p, out ? "out" : "in", &t, dns);
			p = NULL; /* the question keeps it */
			wg_dbus_ask(a->json);
		}
		const Held h = { qh, id };
		g_array_append_val(a->held, h);
		wg_proc_free(p);
		g_free(key);
		return 0;
	}
	wg_store_add(p, out ? "out" : "in", &t, dns, v == WG_REJECT);
	wg_proc_free(p);
	g_free(key);
	verdict(qh, id, v == WG_ALLOW);
	return 0;
}

/* The person's answer: {"allow": true, "remember": "once" | "hour" | "always",
 * "net": "internet" | "lan"}. */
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
	if (strcmp(remember, "always") == 0) {
		if (strcmp(a->kind, "app") == 0) {
			JsonObject *r = wg_rules_app(a->app, true);
			json_object_set_string_member(r, "net", allow ? net : "none");
		} else if (strcmp(a->kind, "host") == 0) {
			wg_rules_set_host(a->app, a->host, allow ? "allow" : "deny");
		} else {
			wg_rules_set_peer(a->app, a->ip, allow ? 0 : -1);
		}
		wg_rules_save();
		wg_dbus_changed("rules");
	} else if (strcmp(remember, "hour") == 0 && strcmp(a->kind, "inbound") == 0 && allow) {
		wg_rules_set_peer(a->app, a->ip, (gint64)time(NULL) + 3600);
		wg_rules_save();
		wg_dbus_changed("rules");
	} else {
		g_hash_table_replace(once, g_strdup(a->key), GSIZE_TO_POINTER((gsize)time(NULL) + ONCE_SECS));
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
	}
	const int size = 4 * 1024 * 1024;
	const int fd = nfq_fd(nfq);
	if (setsockopt(fd, SOL_SOCKET, SO_RCVBUFFORCE, &size, sizeof(size)) < 0) {
		setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));
	}
	g_unix_fd_add(fd, G_IO_IN, on_readable, NULL);
	return true;
}
