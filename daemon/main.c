/* whitegated: WhiteGate's service. Milestone 1 (log mode): it notes which
 * program opens which connection, to where, and which programs wait for
 * connections, and stops nothing. */
#include "wg.h"

#include <arpa/inet.h>
#include <errno.h>
#include <glib-unix.h>
#include <libnetfilter_log/libnetfilter_log.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define GROUP_OUT 2201
#define GROUP_IN 2202
#define GROUP_DNS 2203

static GMainLoop *loop;
static struct nflog_handle *nflog;
static guint sent_generation;

/* IPv4 or IPv6 and TCP or UDP: the ends of the packet, and where its
 * transport header starts. */
static bool parse(const uint8_t *p, int len, WgTuple *t, const uint8_t **l4, int *l4len,
		const uint8_t **src, const uint8_t **dst) {
	if (len < 20) {
		return false;
	}
	int off;
	if ((p[0] >> 4) == 4) {
		t->family = AF_INET;
		off = (p[0] & 15) * 4;
		t->proto = p[9];
		*src = p + 12;
		*dst = p + 16;
	} else if ((p[0] >> 4) == 6 && len >= 40) {
		t->family = AF_INET6;
		off = 40;
		t->proto = p[6];
		*src = p + 8;
		*dst = p + 24;
	} else {
		return false;
	}
	if ((t->proto != IPPROTO_TCP && t->proto != IPPROTO_UDP) || len < off + 8) {
		return false;
	}
	*l4 = p + off;
	*l4len = len - off;
	return true;
}

/* Whether a local port has a TCP listener: a connection to it was made
 * from outside. */
static bool listening(const WgTuple *t) {
	const int families[] = { AF_INET, AF_INET6 };
	bool hit = false;
	for (int f = 0; f < 2 && !hit; f++) {
		GArray *socks = wg_sock_dump(families[f], IPPROTO_TCP, 1u << 10 /* TCP_LISTEN */);
		for (guint i = 0; i < socks->len && !hit; i++) {
			hit = g_array_index(socks, WgSock, i).t.lport == t->lport;
		}
		g_array_free(socks, TRUE);
	}
	return hit;
}

static void note(int group, const uint8_t *src, const uint8_t *dst, WgTuple *t,
		const uint8_t *l4, uid_t uid, bool have_uid) {
	const size_t alen = t->family == AF_INET ? 4 : 16;
	const uint16_t sport = (l4[0] << 8) | l4[1], dport = (l4[2] << 8) | l4[3];
	bool out = group == GROUP_OUT;
	/* A TCP connection already open when WhiteGate started is first seen
	 * half-way, by any packet but its SYN: an answer from a local service
	 * means it came from outside. */
	if (out && t->proto == IPPROTO_TCP && !(l4[13] & 0x02)) {
		WgTuple probe = *t;
		probe.lport = sport;
		if (listening(&probe)) {
			const uint8_t *tmp = src;
			src = dst;
			dst = tmp;
			const uint16_t p = sport;
			(void)p;
			out = false;
			memcpy(t->local, tmp, alen);
			memcpy(t->remote, src, alen);
			t->lport = sport;
			t->rport = dport;
			goto attributed;
		}
	}
	memcpy(t->local, out ? src : dst, alen);
	memcpy(t->remote, out ? dst : src, alen);
	t->lport = out ? sport : dport;
	t->rport = out ? dport : sport;
attributed:;
	uint32_t inode = 0;
	uid_t suid = 0;
	WgProc *p = NULL;
	if (wg_sock_lookup(t, &inode, &suid)) {
		p = wg_proc_for_socket(inode, suid);
	}
	if (p) {
		/* found */
	} else if (out && t->rport == 53) {
		/* A name lookup by a program that had already finished: the
		 * system's, as far as anyone using the computer is concerned. */
		p = wg_proc_unknown(0, false);
		g_free(p->app_id); g_free(p->name); g_free(p->kind);
		p->app_id = g_strdup("(dns)");
		p->name = g_strdup("DNS lookups");
		p->kind = g_strdup("system");
	} else if (inode) {
		p = wg_proc_unknown(suid, true);
	} else if (out) {
		p = wg_proc_unknown(uid, have_uid);
	} else {
		/* Nothing listens there: someone tried a closed door. */
		p = wg_proc_unknown(0, false);
		g_free(p->app_id);
		g_free(p->name);
		g_free(p->kind);
		p->app_id = g_strdup("(closed)");
		p->name = g_strdup("(closed)");
		p->kind = g_strdup("none");
	}
	if (g_getenv("WG_DEBUG")) {
		char *ip = wg_addr_str(t->family, t->remote);
		g_message("%s %s:%u inode=%u app=%s host=%s", out ? "out" : "in", ip, t->rport, inode,
			p->app_id, wg_dns_name(t->family, t->remote) ? wg_dns_name(t->family, t->remote) : "-");
		g_free(ip);
	}
	wg_store_add(p, out ? "out" : "in", t, wg_dns_name(t->family, t->remote));
	wg_proc_free(p);
}

static int on_packet(struct nflog_g_handle *gh, struct nfgenmsg *msg, struct nflog_data *nfa, void *data) {
	const int group = GPOINTER_TO_INT(data);
	char *payload = NULL;
	const int len = nflog_get_payload(nfa, &payload);
	WgTuple t = { 0 };
	const uint8_t *l4, *src, *dst;
	int l4len;
	if (len <= 0 || !parse((const uint8_t *)payload, len, &t, &l4, &l4len, &src, &dst)) {
		return 0;
	}
	if (group == GROUP_DNS) {
		if (t.proto == IPPROTO_UDP && l4len > 8) {
			wg_dns_feed(l4 + 8, l4len - 8);
		} else if (t.proto == IPPROTO_TCP && l4len > 20) {
			const int hl = (l4[12] >> 4) * 4;
			if (l4len > hl + 2) {
				wg_dns_feed(l4 + hl + 2, l4len - hl - 2);
			}
		}
		return 0;
	}
	uint32_t uid = 0;
	const bool have_uid = nflog_get_uid(nfa, &uid) == 0;
	note(group, src, dst, &t, l4, uid, have_uid);
	return 0;
}

static gboolean on_readable(gint fd, GIOCondition cond, gpointer data) {
	char buf[65536];
	for (;;) {
		const ssize_t n = recv(fd, buf, sizeof(buf), MSG_DONTWAIT);
		if (n > 0) {
			nflog_handle_packet(nflog, buf, n);
			continue;
		}
		if (n < 0 && errno == ENOBUFS) {
			continue; /* some were dropped; carry on */
		}
		break;
	}
	return G_SOURCE_CONTINUE;
}

static bool nflog_start(void) {
	nflog = nflog_open();
	if (!nflog) {
		g_warning("nflog_open: %s", g_strerror(errno));
		return false;
	}
	nflog_bind_pf(nflog, AF_INET);
	nflog_bind_pf(nflog, AF_INET6);
	const int groups[] = { GROUP_OUT, GROUP_IN, GROUP_DNS };
	for (int i = 0; i < 3; i++) {
		struct nflog_g_handle *gh = nflog_bind_group(nflog, groups[i]);
		if (!gh) {
			g_warning("nflog group %d: %s", groups[i], g_strerror(errno));
			return false;
		}
		nflog_set_mode(gh, NFULNL_COPY_PACKET, 0xffff);
		/* Each packet at once: a DNS answer must arrive before the
		 * connection it led to, not batched behind it. */
		nflog_set_qthresh(gh, 1);
		nflog_set_timeout(gh, 0);
		nflog_callback_register(gh, on_packet, GINT_TO_POINTER(groups[i]));
	}
	/* Room for bursts of new connections (a browser opening a page). */
	const int size = 4 * 1024 * 1024;
	if (setsockopt(nflog_fd(nflog), SOL_SOCKET, SO_RCVBUFFORCE, &size, sizeof(size)) < 0) {
		setsockopt(nflog_fd(nflog), SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));
	}
	g_unix_fd_add(nflog_fd(nflog), G_IO_IN, on_readable, NULL);
	return true;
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
	return G_SOURCE_CONTINUE;
}

static gboolean on_quit(gpointer data) {
	g_main_loop_quit(loop);
	return G_SOURCE_REMOVE;
}

int main(int argc, char **argv) {
	const char *state = g_getenv("STATE_DIRECTORY");
	if (!state) {
		state = "/var/lib/whitegate";
	}
	g_mkdir_with_parents(state, 0700);
	wg_dns_init();
	wg_appinfo_init();
	wg_store_init(state);
	if (!wg_sock_init()) {
		return 1;
	}
	loop = g_main_loop_new(NULL, FALSE);
	wg_dbus_init(loop);
	if (!nflog_start() || !wg_nft_apply()) {
		wg_nft_remove();
		return 1;
	}
	g_unix_signal_add(SIGTERM, on_quit, NULL);
	g_unix_signal_add(SIGINT, on_quit, NULL);
	g_timeout_add_seconds(1, on_tick, NULL);
	g_timeout_add_seconds(30, on_save, NULL);
	g_message("WhiteGate %s: log mode, watching connections", WG_VERSION);
	g_main_loop_run(loop);
	wg_nft_remove();
	wg_store_save();
	return 0;
}
