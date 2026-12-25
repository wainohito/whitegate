/* The bytes of each connection, counted to the program that opened it
 * (traffic.c keeps them).
 *
 * The kernel's connection tracking (conntrack) counts each connection's
 * packets and bytes both ways once nf_conntrack_acct is on, which
 * whitegated turns on as it starts (connections made before have no
 * counts). The table is read every POLL_SECS, and the counts a connection
 * had when it ended come as it ends (a DESTROY event), so short ones are
 * counted too.
 *
 * Which program: the one whitegated named when it saw the connection's
 * first packet (wg_ct_note, from the log and the protection). This
 * computer talking to itself is not in the log (the table lets "lo" by):
 * its program is looked up as the connection starts (a NEW event), at most
 * LOCAL_LOOKUPS times a poll. Any other connection it never saw, or saw
 * too late to name (ones from before it started, "off" mode): the program
 * owning its socket when its bytes are first counted, if it is still
 * there.
 *
 * Bytes: conntrack counts whole IP packets; an IP header and a TCP (with
 * timestamps, as Linux sends them) or UDP header are taken off each
 * packet, to count about what the programs sent, as macOS does. */
#include "wg.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <glib-unix.h>
#include <ifaddrs.h>
#include <libnetfilter_conntrack/libnetfilter_conntrack.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define POLL_SECS 10
#define SAVE_SECS 60
#define NOTE_SECS 120
#define LOCAL_LOOKUPS 200

typedef struct {
	WgTuple t;        /* as seen from here */
	int family;
	bool passing;     /* through this computer, not to or from it */
	WgProc *proc;     /* NULL: not looked up yet */
	char *dir, *proto, *remote, *ip, *host, *place;
	int port;
	guint64 ob, op, rb, rp; /* the kernel's counts so far: bytes and packets, each way */
	bool counted;     /* its first bytes (or its start) counted */
	guint seen;       /* the poll that last saw it */
} Flow;

typedef struct {
	WgProc *proc;
	char *host;
	bool out;
	gint64 at;
} Note;

static struct nfct_handle *events, *dump;
/* By the way its first packet went: unique among the connections tracked
 * at one time. Not by conntrack's id: a DESTROY event does not carry the
 * one a dump gives, and the connection would be counted again. */
static GHashTable *flows; /* tuple -> Flow */
static GHashTable *notes; /* tuple -> Note */
static GHashTable *locals; /* this computer's addresses, as strings */
static guint generation;
static bool baseline = true; /* the first poll: counts so far are not counted */
static int local_lookups;
static double cpu_percent;
static gint64 memory_bytes;

static void flow_free(gpointer p) {
	Flow *f = p;
	wg_proc_free(f->proc);
	g_free(f->dir); g_free(f->proto); g_free(f->remote); g_free(f->ip); g_free(f->host); g_free(f->place);
	g_free(f);
}

static void note_free(gpointer p) {
	Note *n = p;
	wg_proc_free(n->proc);
	g_free(n->host);
	g_free(n);
}

/* "tcp|src|sport|dst|dport", as the connection's first packet went. */
static char *tuple_key(uint8_t proto, const char *src, uint16_t sport, const char *dst, uint16_t dport) {
	return g_strdup_printf("%s|%s|%u|%s|%u", wg_proto_name(proto), src, sport, dst, dport);
}

void wg_ct_note(const WgProc *p, const char *dir, const WgTuple *t, const char *host) {
	if (!notes) {
		return;
	}
	const bool out = strcmp(dir, "out") == 0;
	char *local = wg_addr_str(t->family, t->local), *remote = wg_addr_str(t->family, t->remote);
	char *k = out ? tuple_key(t->proto, local, t->lport, remote, t->rport)
		: tuple_key(t->proto, remote, t->rport, local, t->lport);
	g_free(local);
	g_free(remote);
	Note *n = g_new0(Note, 1);
	n->proc = wg_proc_copy(p);
	n->host = g_strdup(host);
	n->out = out;
	n->at = g_get_monotonic_time();
	g_hash_table_replace(notes, k, n);
}

static void refresh_locals(void) {
	g_hash_table_remove_all(locals);
	struct ifaddrs *ifs = NULL;
	if (getifaddrs(&ifs) != 0) {
		return;
	}
	for (struct ifaddrs *i = ifs; i; i = i->ifa_next) {
		if (!i->ifa_addr) {
			continue;
		}
		const int f = i->ifa_addr->sa_family;
		const void *a = f == AF_INET ? (const void *)&((struct sockaddr_in *)i->ifa_addr)->sin_addr
			: f == AF_INET6 ? (const void *)&((struct sockaddr_in6 *)i->ifa_addr)->sin6_addr : NULL;
		if (a) {
			g_hash_table_add(locals, wg_addr_str(f, a));
		}
	}
	freeifaddrs(ifs);
}

/* The kernel's counts of a connection, one way. */
static void counts(const struct nf_conntrack *ct, bool orig, guint64 *bytes, guint64 *packets) {
	const enum nf_conntrack_attr b = orig ? ATTR_ORIG_COUNTER_BYTES : ATTR_REPL_COUNTER_BYTES;
	const enum nf_conntrack_attr p = orig ? ATTR_ORIG_COUNTER_PACKETS : ATTR_REPL_COUNTER_PACKETS;
	const bool set = nfct_attr_is_set(ct, b) && nfct_attr_is_set(ct, p);
	*bytes = set ? nfct_get_attr_u64(ct, b) : 0;
	*packets = set ? nfct_get_attr_u64(ct, p) : 0;
}

/* What the programs carried in some packets: less their headers. Counted
 * on what came since the last time (a packet with nothing in it, a bare
 * ACK, can be smaller than the headers taken off). */
static gint64 payload(guint64 bytes, guint64 packets, int family, const char *proto) {
	const guint64 head = (family == AF_INET6 ? 40 : 20) + (strcmp(proto, "tcp") == 0 ? 32 : 8);
	return bytes > packets * head ? (gint64)(bytes - packets * head) : 0;
}

static bool is_local(int family, const uint8_t *a, const char *s) {
	return wg_addr_is_loopback(family, a) || g_hash_table_contains(locals, s);
}

/* A connection first seen: which way it goes, and the program whitegated
 * named for it, if it did (else looked up when its bytes are counted). */
static Flow *flow_new(const char *tkey, int family, uint8_t proto, const uint8_t *src, uint16_t sport,
		const uint8_t *dst, uint16_t dport, const char *src_s, const char *dst_s) {
	Flow *f = g_new0(Flow, 1);
	f->family = family;
	f->proto = g_strdup(wg_proto_name(proto));
	Note *n = g_hash_table_lookup(notes, tkey);
	bool out;
	char *host = NULL;
	if (n) {
		out = n->out;
		/* Named "(unknown)" (its socket was gone by the time the log got
		 * to it): looked up again when its bytes are counted. */
		if (n->proc->uid != (uid_t)-1 || strcmp(n->proc->app_id, "(unknown)") != 0) {
			f->proc = n->proc;
			n->proc = NULL;
		}
		host = g_strdup(n->host);
		g_hash_table_remove(notes, tkey);
	} else if (is_local(family, src, src_s)) {
		out = true;
	} else if (is_local(family, dst, dst_s)) {
		out = false;
	} else {
		f->passing = true; /* through this computer (a router, containers): no program's here */
		return f;
	}
	const size_t alen = family == AF_INET ? 4 : 16;
	f->t.family = family;
	f->t.proto = proto;
	memcpy(f->t.local, out ? src : dst, alen);
	memcpy(f->t.remote, out ? dst : src, alen);
	f->t.lport = out ? sport : dport;
	f->t.rport = out ? dport : sport;
	if (!n && out) {
		host = g_strdup(wg_dns_name(family, f->t.remote));
	}
	f->dir = g_strdup(out ? "out" : "in");
	f->ip = g_strdup(out ? dst_s : src_s);
	f->host = host;
	f->remote = g_strdup(host && *host ? host : f->ip);
	f->port = dport; /* going out, the other end's port; coming in, the port here */
	f->place = g_strdup(is_local(family, f->t.remote, f->ip) ? "local"
		: wg_addr_is_lan(family, f->t.remote) ? "lan" : "internet");
	return f;
}

/* The program of a connection whitegated did not see start: the owner of
 * its socket, asked for once and exactly (cheap: no list of all sockets,
 * which would hold up the log). Gone: unknown. */
static WgProc *owner(const Flow *f) {
	uint32_t inode = 0;
	uid_t uid = 0;
	WgProc *p = wg_sock_find(&f->t, &inode, &uid) ? wg_proc_for_socket(inode, uid) : NULL;
	if (!p) {
		p = inode ? wg_proc_unknown(uid, true) : wg_proc_unknown(0, false);
	}
	if (g_getenv("WG_DEBUG")) {
		g_message("ct: %s %s port %d (no note)", p->app_id, f->dir, f->port);
	}
	return p;
}

/* A connection seen in the table, starting (begun) or ending (destroyed). */
static void seen(const struct nf_conntrack *ct, bool begun, bool destroyed) {
	const uint8_t proto = nfct_get_attr_u8(ct, ATTR_L4PROTO);
	const int family = nfct_get_attr_u8(ct, ATTR_L3PROTO);
	if ((proto != IPPROTO_TCP && proto != IPPROTO_UDP) || (family != AF_INET && family != AF_INET6)) {
		return;
	}
	uint8_t src[16] = { 0 }, dst[16] = { 0 };
	if (family == AF_INET) {
		const uint32_t s = nfct_get_attr_u32(ct, ATTR_ORIG_IPV4_SRC), d = nfct_get_attr_u32(ct, ATTR_ORIG_IPV4_DST);
		memcpy(src, &s, 4);
		memcpy(dst, &d, 4);
	} else {
		memcpy(src, nfct_get_attr(ct, ATTR_ORIG_IPV6_SRC), 16);
		memcpy(dst, nfct_get_attr(ct, ATTR_ORIG_IPV6_DST), 16);
	}
	const uint16_t sport = ntohs(nfct_get_attr_u16(ct, ATTR_ORIG_PORT_SRC));
	const uint16_t dport = ntohs(nfct_get_attr_u16(ct, ATTR_ORIG_PORT_DST));
	char *src_s = wg_addr_str(family, src), *dst_s = wg_addr_str(family, dst);
	char *tkey = tuple_key(proto, src_s, sport, dst_s, dport);
	char *key = g_strdup(tkey);
	Flow *f = g_hash_table_lookup(flows, key);
	const bool fresh = f == NULL;
	/* This computer talking to itself is not in the log: its program is
	 * looked up as it starts, while its socket is surely there. */
	const bool within = is_local(family, src, src_s) && is_local(family, dst, dst_s);
	if (begun && (f || !within || local_lookups++ >= LOCAL_LOOKUPS)) {
		goto done;
	}
	if (!f) {
		f = flow_new(tkey, family, proto, src, sport, dst, dport, src_s, dst_s);
		g_hash_table_insert(flows, g_strdup(key), f);
	}
	f->seen = generation;
	if (f->passing) {
		goto done;
	}
	if (begun && !f->proc) {
		f->proc = owner(f);
	}
	guint64 ob, op, rb, rp;
	counts(ct, true, &ob, &op);
	counts(ct, false, &rb, &rp);
	if (ob < f->ob || rb < f->rb) {
		/* Fewer than before: a new connection the same way (the end of
		 * the one before was missed). Counted from its start. */
		f->ob = f->op = f->rb = f->rp = 0;
	}
	if (fresh && baseline && !destroyed) {
		/* There before whitegated started: only what comes from now on. */
		f->ob = ob;
		f->op = op;
		f->rb = rb;
		f->rp = rp;
		f->counted = true;
	}
	const gint64 o = payload(ob - f->ob, MAX(op, f->op) - f->op, family, f->proto);
	const gint64 r = payload(rb - f->rb, MAX(rp, f->rp) - f->rp, family, f->proto);
	const bool out = strcmp(f->dir, "out") == 0;
	const gint64 drx = out ? r : o, dtx = out ? o : r;
	if (ob != f->ob || rb != f->rb || !f->counted) {
		if (!f->proc) {
			f->proc = destroyed ? wg_proc_unknown(0, false) : owner(f);
		}
		const WgTarget g = { f->proto, f->dir, f->remote, f->port, f->ip, f->host,
			f->host ? "dns" : NULL, f->place };
		wg_traffic_add(time(NULL), f->proc, &g, drx, dtx, !f->counted);
		f->counted = true;
		f->ob = ob;
		f->op = op;
		f->rb = rb;
		f->rp = rp;
	}
	if (destroyed) {
		g_hash_table_remove(flows, key);
	}
done:
	g_free(key);
	g_free(tkey);
	g_free(src_s);
	g_free(dst_s);
}

static int on_dump(enum nf_conntrack_msg_type type, struct nf_conntrack *ct, void *data) {
	seen(ct, false, false);
	return NFCT_CB_CONTINUE;
}

static int on_event(enum nf_conntrack_msg_type type, struct nf_conntrack *ct, void *data) {
	seen(ct, type == NFCT_T_NEW, type == NFCT_T_DESTROY);
	return NFCT_CB_CONTINUE;
}

static gboolean on_events(gint fd, GIOCondition cond, gpointer data) {
	/* Non-blocking: returns once nothing is left (EAGAIN). After ENOBUFS
	 * (some events were lost), the next poll still counts most of it. */
	for (int i = 0; i < 64; i++) {
		if (nfct_catch(events) >= 0 || errno != ENOBUFS) {
			break;
		}
	}
	return G_SOURCE_CONTINUE;
}

static void poll_table(void) {
	const gint64 began = g_get_monotonic_time();
	/* The ends already told first: one gone from the table by now must
	 * not be taken, when its DESTROY is read, for one never seen. */
	if (events) {
		on_events(nfct_fd(events), G_IO_IN, NULL);
	}
	generation++;
	local_lookups = 0;
	refresh_locals();
	/* Both families in one dump: the kernel walks every bucket of its table
	 * for each dump, whatever family is asked for. */
	uint32_t family = AF_UNSPEC;
	if (nfct_query(dump, NFCT_Q_DUMP, &family) < 0 && errno != ENOENT) {
		g_warning("conntrack dump: %s", g_strerror(errno));
	}
	baseline = false;
	/* Gone without a word (an event lost): what came after the last poll is
	 * lost too. Kept for one poll more, for an end told late. */
	GHashTableIter it;
	gpointer k, v;
	g_hash_table_iter_init(&it, flows);
	while (g_hash_table_iter_next(&it, &k, &v)) {
		if (((Flow *)v)->seen + 1 < generation) {
			g_hash_table_iter_remove(&it);
		}
	}
	const gint64 now = g_get_monotonic_time();
	if (g_getenv("WG_DEBUG")) {
		g_message("ct: poll %u flows, %u notes, %.1f ms", g_hash_table_size(flows), g_hash_table_size(notes),
			(now - began) / 1000.0);
	}
	g_hash_table_iter_init(&it, notes);
	while (g_hash_table_iter_next(&it, &k, &v)) {
		if (now - ((Note *)v)->at > NOTE_SECS * G_USEC_PER_SEC) {
			g_hash_table_iter_remove(&it);
		}
	}
}

static gboolean on_poll(gpointer data) {
	poll_table();
	return G_SOURCE_CONTINUE;
}

/* whitegated's own CPU time (seconds) and memory (resident, bytes). */
static void self_usage(double *cpu, gint64 *mem) {
	*cpu = 0;
	*mem = 0;
	char *s = NULL;
	if (g_file_get_contents("/proc/self/stat", &s, NULL, NULL)) {
		const char *p = strrchr(s, ')');
		unsigned long ut = 0, st = 0;
		/* after ")": state ppid pgrp session tty tpgid flags minflt cminflt majflt cmajflt utime stime */
		if (p && sscanf(p + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", &ut, &st) == 2) {
			*cpu = (double)(ut + st) / sysconf(_SC_CLK_TCK);
		}
		g_free(s);
	}
	if (g_file_get_contents("/proc/self/status", &s, NULL, NULL)) {
		const char *p = strstr(s, "VmRSS:");
		if (p) {
			*mem = g_ascii_strtoll(p + 6, NULL, 10) * 1024;
		}
		g_free(s);
	}
}

static gboolean on_save(gpointer data) {
	static double last_cpu = -1;
	static gint64 last_at;
	double cpu;
	gint64 mem;
	self_usage(&cpu, &mem);
	const gint64 at = g_get_monotonic_time();
	if (last_cpu >= 0 && at > last_at) {
		cpu_percent = (cpu - last_cpu) * 100.0 * G_USEC_PER_SEC / (at - last_at);
		memory_bytes = mem;
		wg_traffic_usage(time(NULL), cpu_percent, mem, g_hash_table_size(flows));
	}
	last_cpu = cpu;
	last_at = at;
	if (!wg_traffic_flush()) {
		g_warning("cannot save the traffic (kept for the next time)");
	}
	return G_SOURCE_CONTINUE;
}

void wg_ct_usage_json(JsonBuilder *b) {
	json_builder_begin_object(b);
	json_builder_set_member_name(b, "cpu");
	json_builder_add_double_value(b, cpu_percent);
	json_builder_set_member_name(b, "memory");
	json_builder_add_int_value(b, memory_bytes);
	json_builder_set_member_name(b, "flows");
	json_builder_add_int_value(b, flows ? g_hash_table_size(flows) : 0);
	json_builder_end_object(b);
}

/* A dump walks every bucket of the kernel's table, used or not: with 8 GB
 * of memory the kernel makes 262144 of them, for the few dozen connections
 * of a desktop, and the walk was most of whitegated's work. Made smaller
 * (only ever smaller): still room for tens of thousands of connections
 * (the table's limit, nf_conntrack_max, stays as it was). */
#define CT_BUCKETS 16384

static void fewer_buckets(void) {
	const char *path = "/proc/sys/net/netfilter/nf_conntrack_buckets";
	char *s = NULL;
	if (!g_file_get_contents(path, &s, NULL, NULL)) {
		return;
	}
	const gint64 now = g_ascii_strtoll(s, NULL, 10);
	g_free(s);
	if (now <= CT_BUCKETS) {
		return;
	}
	FILE *f = fopen(path, "w");
	if (!f || fprintf(f, "%d\n", CT_BUCKETS) < 0 || fclose(f) != 0) {
		g_message("conntrack: the table stays at %" G_GINT64_FORMAT " buckets: %s", now, g_strerror(errno));
	}
}

static void accounting_on(void) {
	const char *path = "/proc/sys/net/netfilter/nf_conntrack_acct";
	if (!g_file_test(path, G_FILE_TEST_EXISTS)) {
		/* Loaded with the table's rules, but not in "off" mode. */
		g_spawn_command_line_sync("modprobe nf_conntrack", NULL, NULL, NULL, NULL);
	}
	GError *err = NULL;
	if (!g_file_set_contents(path, "1\n", -1, &err)) {
		/* g_file_set_contents writes a new file and renames it: not for /proc. */
		g_clear_error(&err);
		FILE *f = fopen(path, "w");
		if (!f || fputs("1\n", f) < 0 || fclose(f) != 0) {
			g_warning("cannot count bytes per connection (%s): %s", path, g_strerror(errno));
		}
	}
}

bool wg_ct_start(void) {
	flows = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, flow_free);
	notes = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, note_free);
	locals = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	accounting_on();
	fewer_buckets();
	dump = nfct_open(CONNTRACK, 0);
	events = nfct_open(CONNTRACK, NF_NETLINK_CONNTRACK_NEW | NF_NETLINK_CONNTRACK_DESTROY);
	if (!dump || !events) {
		g_warning("conntrack: %s: the traffic is not counted", g_strerror(errno));
		return false;
	}
	nfct_callback_register(dump, NFCT_T_ALL, on_dump, NULL);
	nfct_callback_register(events, NFCT_T_NEW | NFCT_T_DESTROY, on_event, NULL);
	const int fd = nfct_fd(events);
	const int size = 4 * 1024 * 1024;
	if (setsockopt(fd, SOL_SOCKET, SO_RCVBUFFORCE, &size, sizeof(size)) < 0) {
		setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));
	}
	fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
	g_unix_fd_add(fd, G_IO_IN, on_events, NULL);
	poll_table();
	g_timeout_add_seconds(POLL_SECS, on_poll, NULL);
	g_timeout_add_seconds(SAVE_SECS, on_save, NULL);
	return true;
}

void wg_ct_stop(void) {
	if (dump) {
		poll_table();
	}
	wg_traffic_flush();
}
