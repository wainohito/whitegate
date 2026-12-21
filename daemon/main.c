/* whitegated: WhiteGate's service. In log mode it notes which program
 * opens which connection, to where, and which services wait for
 * connections. In the protecting modes it also decides each new connection
 * (queue.c) by the rules (rules.c). */
#include "wg.h"

#include <errno.h>
#include <fcntl.h>
#include <glib-unix.h>
#include <libnetfilter_log/libnetfilter_log.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <unistd.h>

#define GROUP_OUT 2201
#define GROUP_IN 2202
#define GROUP_DNS 2203

static GMainLoop *loop;
static struct nflog_handle *nflog;
static guint sent_generation;

/* Whether a local port has a TCP listener: a connection to it was made
 * from outside. */
static bool listening(uint16_t port) {
	const int families[] = { AF_INET, AF_INET6 };
	bool hit = false;
	for (int f = 0; f < 2 && !hit; f++) {
		GArray *socks = wg_sock_dump(families[f], IPPROTO_TCP, 1u << 10 /* TCP_LISTEN */);
		for (guint i = 0; i < socks->len && !hit; i++) {
			hit = g_array_index(socks, WgSock, i).t.lport == port;
		}
		g_array_free(socks, TRUE);
	}
	return hit;
}

static void note(int group, const uint8_t *src, const uint8_t *dst, WgTuple *t,
		const uint8_t *l4, int l4len) {
	bool out = group == GROUP_OUT;
	/* A TCP connection already open when WhiteGate started is first seen
	 * half-way, by any packet but its SYN: an answer from a local service
	 * means it came from outside. */
	if (out && t->proto == IPPROTO_TCP && l4len >= 14 && !(l4[13] & 0x02) &&
			listening((l4[0] << 8) | l4[1])) {
		out = false;
		const uint8_t *tmp = src;
		src = dst;
		dst = tmp;
		wg_tuple_fill(t, src, dst, l4, false);
		/* l4 is the local end's header: its ports the other way round */
		const uint16_t lp = t->lport;
		t->lport = t->rport;
		t->rport = lp;
	} else {
		wg_tuple_fill(t, src, dst, l4, out);
	}
	WgProc *p = wg_attribute(t, out);
	if (g_getenv("WG_DEBUG")) {
		char *ip = wg_addr_str(t->family, t->remote);
		g_message("%s %s:%u app=%s host=%s", out ? "out" : "in", ip, t->rport, p->app_id,
			wg_dns_name(t->family, t->remote) ? wg_dns_name(t->family, t->remote) : "-");
		g_free(ip);
	}
	wg_store_add(p, out ? "out" : "in", t, wg_dns_name(t->family, t->remote), false);
	wg_proc_free(p);
}

static int on_packet(struct nflog_g_handle *gh, struct nfgenmsg *msg, struct nflog_data *nfa, void *data) {
	const int group = GPOINTER_TO_INT(data);
	char *payload = NULL;
	const int len = nflog_get_payload(nfa, &payload);
	WgTuple t = { 0 };
	const uint8_t *l4, *src, *dst;
	int l4len;
	if (len <= 0 || !wg_parse_packet((const uint8_t *)payload, len, &t, &l4, &l4len, &src, &dst)) {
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
	note(group, src, dst, &t, l4, l4len);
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
	wg_adblock_save();
	wg_appinfo_save();
	return G_SOURCE_CONTINUE;
}

static gboolean on_quit(gpointer data) {
	g_main_loop_quit(loop);
	return G_SOURCE_REMOVE;
}

static bool single_instance(const char *state) {
	char *lock = g_build_filename(state, "whitegated.lock", NULL);
	const int fd = open(lock, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
	g_free(lock);
	if (fd < 0) {
		g_warning("lock: %s", g_strerror(errno));
		return false;
	}
	if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
		g_printerr("whitegated is already running.\n");
		close(fd);
		return false;
	}
	return true; /* fd kept open: the lock lasts as long as the process */
}

int main(int argc, char **argv) {
	const char *state = g_getenv("STATE_DIRECTORY");
	if (!state) {
		state = "/var/lib/whitegate";
	}
	g_mkdir_with_parents(state, 0700);
	/* One whitegated at a time: a second one would find the queues taken
	 * and, going, delete the table of the one running. */
	if (!single_instance(state)) {
		return 1;
	}
	wg_dns_init();
	wg_appinfo_init(state);
	wg_store_init(state);
	wg_rules_init(state);
	wg_adblock_init(state);
	if (!wg_sock_init()) {
		return 1;
	}
	loop = g_main_loop_new(NULL, FALSE);
	wg_dbus_init(loop);
	if (!nflog_start() || !wg_queue_start() || !wg_nft_apply(wg_rules_mode())) {
		wg_nft_remove();
		return 1;
	}
	/* The traffic: not needed for the rest, so a failure only stops it. */
	char *traffic = g_build_filename(state, "traffic.sqlite", NULL);
	if (wg_traffic_init(traffic)) {
		wg_ct_start();
	}
	g_free(traffic);
	g_unix_signal_add(SIGTERM, on_quit, NULL);
	g_unix_signal_add(SIGINT, on_quit, NULL);
	g_timeout_add_seconds(1, on_tick, NULL);
	g_timeout_add_seconds(30, on_save, NULL);
	g_message("WhiteGate %s: %s mode", WG_VERSION, wg_rules_mode());
	g_main_loop_run(loop);
	wg_ct_stop();
	wg_traffic_close();
	wg_nft_remove();
	wg_store_save();
	wg_adblock_save();
	wg_appinfo_save();
	return 0;
}
