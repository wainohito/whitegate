/* WhiteGate for NextBSD: the connections of this computer as packets on
 * its interfaces (bpf, through libpcap). Takes the place of the log
 * (NFLOG in main.c) and of conntrack.c:
 *
 * - DNS answers (from port 53) are read whole, for the names (dns.c).
 * - Every TCP and UDP packet's headers are read, and counted to its
 *   connection: what the programs carried, without the IP and TCP/UDP
 *   headers, as on Linux and macOS.
 * - A connection first seen is named (its program, from the socket that
 *   holds it) right after the packets that came together, while the socket
 *   is surely there, and goes in the log (store.c).
 * - The bytes go to traffic.c every POLL_SECS, and when it ends.
 *
 * Which way a connection goes: from here when this computer sent its
 * first packet, unless (TCP) that packet answers a service waiting here: a
 * connection already open when whitegated started, seen half-way. */
#include "wg.h"
#include "bsd.h"

#include <glib-unix.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <pcap.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <time.h>
#include <unistd.h>

#define POLL_SECS 10
#define IDLE_SECS 120
#define HEAD_SNAP 160
#define DNS_SNAP 4096
#define NAME_TRIES 8
#define NAME_RETRY_MS 150

typedef struct {
	char *ifname;
	pcap_t *pkts, *dns;
	guint pkts_src, dns_src;
	int dlt_pkts, dlt_dns;
	bool seen; /* still there at the last look */
} Iface;

typedef struct {
	WgTuple t;        /* as seen from here */
	bool out;
	WgProc *proc;     /* NULL: not named yet */
	char *host;
	gint64 rx, tx;    /* not yet counted */
	bool counted;     /* its start counted */
	bool ended;       /* FIN or RST seen */
	int tries;        /* times its program was looked for in vain */
	gint64 last;      /* monotonic time of its last packet */
} Flow;

static GHashTable *ifaces;  /* name -> Iface */
static GHashTable *flows;   /* key -> Flow */
static GHashTable *locals;  /* this computer's addresses, as strings */
static GPtrArray *pending;  /* keys of flows to name */
static guint name_source, poll_source, look_source;
static double cpu_percent;
static gint64 memory_bytes;

static void flow_free(gpointer p) {
	Flow *f = p;
	wg_proc_free(f->proc);
	g_free(f->host);
	g_free(f);
}

static void iface_free(gpointer p) {
	Iface *i = p;
	if (i->pkts_src) {
		g_source_remove(i->pkts_src);
	}
	if (i->dns_src) {
		g_source_remove(i->dns_src);
	}
	if (i->pkts) {
		pcap_close(i->pkts);
	}
	if (i->dns) {
		pcap_close(i->dns);
	}
	g_free(i->ifname);
	g_free(i);
}

/* The same key either way: the two ends in a fixed order. */
static char *flow_key(const WgTuple *t) {
	char *l = wg_addr_str(t->family, t->local), *r = wg_addr_str(t->family, t->remote);
	char *k;
	if (strcmp(l, r) < 0 || (strcmp(l, r) == 0 && t->lport <= t->rport)) {
		k = g_strdup_printf("%u|%s|%u|%s|%u", t->proto, l, t->lport, r, t->rport);
	} else {
		k = g_strdup_printf("%u|%s|%u|%s|%u", t->proto, r, t->rport, l, t->lport);
	}
	g_free(l);
	g_free(r);
	return k;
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

static bool is_local(int family, const uint8_t *a) {
	if (wg_addr_is_loopback(family, a)) {
		return true;
	}
	char *s = wg_addr_str(family, a);
	const bool hit = g_hash_table_contains(locals, s);
	g_free(s);
	return hit;
}

/* Whether a service waits here on a port: TCP listening, or UDP bound to
 * the port and talking to anyone. */
static bool serving(uint8_t proto, uint16_t port) {
	const int families[] = { AF_INET, AF_INET6 };
	bool hit = false;
	for (int f = 0; f < 2 && !hit; f++) {
		GArray *socks = wg_sock_dump(families[f], proto, proto == IPPROTO_TCP ? 1u << TCP_LISTEN : ~0u);
		for (guint i = 0; i < socks->len && !hit; i++) {
			const WgSock *s = &g_array_index(socks, WgSock, i);
			hit = s->t.lport == port && s->t.rport == 0;
		}
		g_array_free(socks, TRUE);
	}
	return hit;
}

/* The program of a connection: the process holding its socket. False
 * while there is none yet: a connection from outside has no socket of its
 * own until the handshake is done, and none held by a process until the
 * service accepts it. last: settle for unknown. */
static bool name_flow(Flow *f, bool last) {
	uint32_t inode = 0;
	uid_t uid = 0;
	const bool found = wg_sock_lookup(&f->t, &inode, &uid);
	WgProc *p = found ? wg_proc_for_socket(inode, uid) : NULL;
	if (!p && !last) {
		return false;
	}
	if (!p) {
		p = inode ? wg_proc_unknown(uid, true) : wg_proc_unknown(0, false);
	}
	f->proc = p;
	if (!f->host && f->out) {
		f->host = g_strdup(wg_dns_name(f->t.family, f->t.remote));
	}
	if (g_getenv("WG_DEBUG")) {
		char *ip = wg_addr_str(f->t.family, f->t.remote);
		g_message("%s %s %s:%u app=%s host=%s%s", wg_proto_name(f->t.proto), f->out ? "out" : "in", ip,
			f->t.rport, p->app_id, f->host ? f->host : "-", f->tries ? " (looked again)" : "");
		g_free(ip);
	}
	/* This computer talking to itself is not in the log, as on Linux. */
	if (!wg_addr_is_loopback(f->t.family, f->t.remote)) {
		wg_store_add(p, f->out ? "out" : "in", &f->t, f->host, false);
	}
	return true;
}

static gboolean on_name(gpointer data) {
	name_source = 0;
	wg_bsd_files_refresh();
	GPtrArray *again = g_ptr_array_new_with_free_func(g_free);
	for (guint i = 0; i < pending->len; i++) {
		Flow *f = g_hash_table_lookup(flows, pending->pdata[i]);
		if (!f || f->proc) {
			continue;
		}
		if (!name_flow(f, f->tries >= NAME_TRIES)) {
			f->tries++;
			g_ptr_array_add(again, g_strdup(pending->pdata[i]));
		}
	}
	g_ptr_array_unref(pending);
	pending = again;
	if (pending->len) {
		name_source = g_timeout_add(NAME_RETRY_MS, on_name, NULL);
	}
	return G_SOURCE_REMOVE;
}

static void count(Flow *f) {
	if (!f->proc) {
		name_flow(f, true);
	}
	if (f->rx == 0 && f->tx == 0 && f->counted) {
		return;
	}
	char *ip = wg_addr_str(f->t.family, f->t.remote);
	const char *place = is_local(f->t.family, f->t.remote) ? "local"
		: wg_addr_is_lan(f->t.family, f->t.remote) ? "lan" : "internet";
	const WgTarget g = { wg_proto_name(f->t.proto), f->out ? "out" : "in",
		f->host && *f->host ? f->host : ip, f->out ? f->t.rport : f->t.lport, ip, f->host,
		f->host ? "dns" : NULL, place };
	wg_traffic_add(time(NULL), f->proc, &g, f->rx, f->tx, !f->counted);
	g_free(ip);
	f->counted = true;
	f->rx = f->tx = 0;
}

/* One TCP or UDP packet: counted to its connection. */
static void packet(const uint8_t *ip, int caplen, int wirelen) {
	WgTuple t = { 0 };
	const uint8_t *l4, *src, *dst;
	int l4len;
	if (!wg_parse_packet(ip, caplen, &t, &l4, &l4len, &src, &dst)) {
		return;
	}
	const bool from_here = is_local(t.family, src);
	if (!from_here && !is_local(t.family, dst)) {
		return; /* passing through */
	}
	wg_tuple_fill(&t, src, dst, l4, from_here);
	/* What the program carried: the IP packet's length less the headers. */
	int iplen, head;
	if (t.family == AF_INET) {
		iplen = (ip[2] << 8) | ip[3];
		head = (ip[0] & 15) * 4;
	} else {
		iplen = ((ip[4] << 8) | ip[5]) + 40;
		head = 40;
	}
	if (iplen <= 0) {
		iplen = wirelen;
	}
	head += t.proto == IPPROTO_TCP ? (l4len >= 13 ? (l4[12] >> 4) * 4 : 20) : 8;
	const gint64 carried = iplen > head ? iplen - head : 0;
	char *key = flow_key(&t);
	Flow *f = g_hash_table_lookup(flows, key);
	const gint64 now = g_get_monotonic_time();
	if (!f) {
		f = g_new0(Flow, 1);
		f->t = t;
		f->out = from_here;
		if (t.proto == IPPROTO_TCP && l4len >= 14) {
			const uint8_t flags = l4[13];
			if ((flags & 0x12) == 0x12) {
				f->out = !from_here; /* a SYN-ACK: the other end began */
			} else if (!(flags & 0x02) && from_here && serving(IPPROTO_TCP, t.lport)) {
				f->out = false; /* half-way: an answer from a service here */
			}
		}
		/* UDP: whoever sent first began it. A service's port says nothing:
		 * ntpd asks the time from port 123, where it also answers. */
		g_hash_table_insert(flows, key, f);
		/* At once if its socket is there: a DNS question's is gone as
		 * soon as the answer came. Else again in a moment. */
		if (!name_flow(f, false)) {
			g_ptr_array_add(pending, g_strdup(key));
			if (!name_source) {
				name_source = g_timeout_add(NAME_RETRY_MS, on_name, NULL);
			}
		}
		key = NULL;
	}
	g_free(key);
	if (from_here) {
		f->tx += carried;
	} else {
		f->rx += carried;
	}
	f->last = now;
	if (t.proto == IPPROTO_TCP && l4len >= 14 && (l4[13] & 0x05)) {
		f->ended = true; /* FIN or RST: counted at the next poll, then dropped */
	}
}

static int link_header(int dlt, const uint8_t *p, int caplen) {
	switch (dlt) {
	case DLT_EN10MB: {
		if (caplen < 14) {
			return -1;
		}
		int off = 12;
		uint16_t type = (p[off] << 8) | p[off + 1];
		while ((type == 0x8100 || type == 0x88a8) && caplen >= off + 6) {
			off += 4;
			type = (p[off] << 8) | p[off + 1];
		}
		return (type == 0x0800 || type == 0x86dd) ? off + 2 : -1;
	}
	case DLT_NULL:
	case DLT_LOOP:
		return caplen >= 4 ? 4 : -1;
	case DLT_RAW:
		return 0;
	default:
		return -1;
	}
}

static void on_pkt(u_char *user, const struct pcap_pkthdr *h, const u_char *bytes) {
	const int dlt = GPOINTER_TO_INT(user);
	const int off = link_header(dlt, bytes, h->caplen);
	if (off >= 0) {
		packet(bytes + off, h->caplen - off, h->len - off);
	}
}

static void on_dns_pkt(u_char *user, const struct pcap_pkthdr *h, const u_char *bytes) {
	const int dlt = GPOINTER_TO_INT(user);
	const int off = link_header(dlt, bytes, h->caplen);
	if (off < 0) {
		return;
	}
	WgTuple t = { 0 };
	const uint8_t *l4, *src, *dst;
	int l4len;
	if (!wg_parse_packet(bytes + off, h->caplen - off, &t, &l4, &l4len, &src, &dst)) {
		return;
	}
	if (t.proto == IPPROTO_UDP && l4len > 8) {
		wg_dns_feed(l4 + 8, l4len - 8);
	} else if (t.proto == IPPROTO_TCP && l4len > 20) {
		const int hl = (l4[12] >> 4) * 4;
		if (l4len > hl + 2) {
			wg_dns_feed(l4 + hl + 2, l4len - hl - 2);
		}
	}
}

static gboolean on_readable(gint fd, GIOCondition cond, gpointer data) {
	Iface *i = data;
	const bool dns = fd == pcap_get_selectable_fd(i->dns);
	pcap_t *p = dns ? i->dns : i->pkts;
	const int dlt = dns ? i->dlt_dns : i->dlt_pkts;
	/* The DNS answers first: a name must be known before the connection
	 * it led to is named. */
	if (!dns && i->dns) {
		pcap_dispatch(i->dns, -1, on_dns_pkt, (u_char *)GINT_TO_POINTER(i->dlt_dns));
	}
	if (pcap_dispatch(p, -1, dns ? on_dns_pkt : on_pkt, (u_char *)GINT_TO_POINTER(dlt)) < 0) {
		g_warning("%s: %s", i->ifname, pcap_geterr(p));
		return G_SOURCE_CONTINUE;
	}
	return G_SOURCE_CONTINUE;
}

static pcap_t *open_capture(const char *ifname, int snap, const char *filter, int *dlt) {
	char err[PCAP_ERRBUF_SIZE];
	pcap_t *p = pcap_create(ifname, err);
	if (!p) {
		g_warning("%s: %s", ifname, err);
		return NULL;
	}
	pcap_set_snaplen(p, snap);
	pcap_set_promisc(p, 0);
	pcap_set_immediate_mode(p, 1);
	pcap_set_buffer_size(p, 2 * 1024 * 1024);
	if (pcap_activate(p) < 0) {
		g_warning("%s: %s", ifname, pcap_geterr(p));
		pcap_close(p);
		return NULL;
	}
	struct bpf_program prog;
	if (pcap_compile(p, &prog, filter, 1, PCAP_NETMASK_UNKNOWN) != 0 || pcap_setfilter(p, &prog) != 0) {
		g_warning("%s: filter: %s", ifname, pcap_geterr(p));
		pcap_close(p);
		return NULL;
	}
	pcap_freecode(&prog);
	pcap_setnonblock(p, 1, err);
	*dlt = pcap_datalink(p);
	return p;
}

/* The interfaces that are up: new ones are opened, gone ones closed. */
static gboolean look_ifaces(gpointer data) {
	refresh_locals();
	GHashTableIter it;
	gpointer k, v;
	g_hash_table_iter_init(&it, ifaces);
	while (g_hash_table_iter_next(&it, &k, &v)) {
		((Iface *)v)->seen = false;
	}
	struct ifaddrs *ifs = NULL;
	if (getifaddrs(&ifs) == 0) {
		for (struct ifaddrs *a = ifs; a; a = a->ifa_next) {
			if (!(a->ifa_flags & IFF_UP) || !a->ifa_addr
					|| (a->ifa_addr->sa_family != AF_INET && a->ifa_addr->sa_family != AF_INET6)) {
				continue;
			}
			Iface *i = g_hash_table_lookup(ifaces, a->ifa_name);
			if (i) {
				i->seen = true;
				continue;
			}
			i = g_new0(Iface, 1);
			i->ifname = g_strdup(a->ifa_name);
			i->seen = true;
			i->pkts = open_capture(a->ifa_name, HEAD_SNAP, "tcp or udp", &i->dlt_pkts);
			i->dns = open_capture(a->ifa_name, DNS_SNAP, "(udp or tcp) and src port 53", &i->dlt_dns);
			if (i->pkts) {
				i->pkts_src = g_unix_fd_add(pcap_get_selectable_fd(i->pkts), G_IO_IN, on_readable, i);
			}
			if (i->dns) {
				i->dns_src = g_unix_fd_add(pcap_get_selectable_fd(i->dns), G_IO_IN, on_readable, i);
			}
			g_hash_table_insert(ifaces, g_strdup(a->ifa_name), i);
			g_message("watching %s", a->ifa_name);
		}
		freeifaddrs(ifs);
	}
	g_hash_table_iter_init(&it, ifaces);
	while (g_hash_table_iter_next(&it, &k, &v)) {
		if (!((Iface *)v)->seen) {
			g_hash_table_iter_remove(&it);
		}
	}
	return G_SOURCE_CONTINUE;
}

/* whitegated's own CPU time (seconds) and memory (resident, bytes). */
static void self_usage(double *cpu, gint64 *mem) {
	struct rusage ru;
	*cpu = 0;
	*mem = 0;
	if (getrusage(RUSAGE_SELF, &ru) == 0) {
		*cpu = ru.ru_utime.tv_sec + ru.ru_stime.tv_sec + (ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1e6;
	}
	int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_PID, getpid() };
	struct kinfo_proc kp;
	size_t len = sizeof(kp);
	if (sysctl(mib, 4, &kp, &len, NULL, 0) == 0) {
		*mem = (gint64)kp.ki_rssize * getpagesize();
	}
}

static gboolean on_poll(gpointer data) {
	static int polls;
	const gint64 now = g_get_monotonic_time();
	GHashTableIter it;
	gpointer k, v;
	g_hash_table_iter_init(&it, flows);
	while (g_hash_table_iter_next(&it, &k, &v)) {
		Flow *f = v;
		count(f);
		if (f->ended || now - f->last > IDLE_SECS * G_USEC_PER_SEC) {
			g_hash_table_iter_remove(&it);
		}
	}
	/* Every minute: whitegated's own load, and the minutes to the file. */
	if (++polls % (60 / POLL_SECS) == 0) {
		static double last_cpu = -1;
		static gint64 last_at;
		double cpu;
		gint64 mem;
		self_usage(&cpu, &mem);
		if (last_cpu >= 0 && now > last_at) {
			cpu_percent = (cpu - last_cpu) * 100.0 * G_USEC_PER_SEC / (now - last_at);
			memory_bytes = mem;
			wg_traffic_usage(time(NULL), cpu_percent, mem, g_hash_table_size(flows));
		}
		last_cpu = cpu;
		last_at = now;
		if (!wg_traffic_flush()) {
			g_warning("cannot save the traffic (kept for the next time)");
		}
	}
	return G_SOURCE_CONTINUE;
}

bool wg_flows_start(void) {
	ifaces = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, iface_free);
	flows = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, flow_free);
	locals = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	pending = g_ptr_array_new_with_free_func(g_free);
	look_ifaces(NULL);
	if (g_hash_table_size(ifaces) == 0) {
		g_warning("no interface could be watched");
		return false;
	}
	look_source = g_timeout_add_seconds(30, look_ifaces, NULL);
	poll_source = g_timeout_add_seconds(POLL_SECS, on_poll, NULL);
	return true;
}

void wg_flows_stop(void) {
	if (!flows) {
		return;
	}
	on_poll(NULL);
	wg_traffic_flush();
	g_hash_table_destroy(ifaces);
	ifaces = NULL;
}

/* conntrack.c's place: the bytes are counted here, by the flows. */
bool wg_ct_start(void) {
	return true;
}

void wg_ct_stop(void) {
}

void wg_ct_note(const WgProc *p, const char *dir, const WgTuple *t, const char *host) {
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
