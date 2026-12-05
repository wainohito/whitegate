/* See cnames.h. */
#include "cnames.h"

#include <netinet/in.h>
#include <pcap/pcap.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

struct wg_names {
	pcap_t *pc;
	int linktype;
	wg_name_callback cb;
	void *ctx;
	atomic_int stop;
	atomic_int dead;
};

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

/* A DNS name at off (following compression pointers) into out. Returns the
 * offset after the name where it started, or -1. */
static int dns_name(const uint8_t *m, int len, int off, char *out, int outlen) {
	int o = off, end = -1, jumps = 0, n = 0;
	out[0] = 0;
	while (o < len) {
		uint8_t l = m[o];
		if (l == 0) {
			if (end < 0) end = o + 1;
			return end;
		}
		if ((l & 0xc0) == 0xc0) {
			if (o + 1 >= len || ++jumps > 20) return -1;
			if (end < 0) end = o + 2;
			o = ((l & 0x3f) << 8) | m[o + 1];
			continue;
		}
		if ((l & 0xc0) || o + 1 + l > len || n + l + 2 >= outlen) return -1;
		if (n) out[n++] = '.';
		memcpy(out + n, m + o + 1, l);
		n += l;
		out[n] = 0;
		o += 1 + l;
	}
	return -1;
}

/* A plain host name: what is shown must be letters, digits, '-', '_', '.'. */
static int plain(const char *s) {
	if (!*s) return 0;
	for (; *s; s++) {
		char c = *s;
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.'))
			return 0;
	}
	return 1;
}

/* The addresses in a DNS answer, named by the question (the name the
 * program asked for, not the CNAMEs on the way). */
static void dns(wg_names *w, const uint8_t *m, int len) {
	if (len < 12 || !(m[2] & 0x80) || (m[3] & 0x0f)) return; /* answers without errors */
	int qd = be16(m + 4), an = be16(m + 6), o = 12;
	if (qd != 1) return;
	wg_name n = {.kind = WG_NAME_DNS};
	char other[256];
	o = dns_name(m, len, o, n.name, sizeof n.name);
	if (o < 0 || o + 4 > len || !plain(n.name)) return;
	o += 4;
	for (int i = 0; i < an; i++) {
		o = dns_name(m, len, o, other, sizeof other);
		if (o < 0 || o + 10 > len) return;
		int type = be16(m + o), rdlen = be16(m + o + 8);
		o += 10;
		if (o + rdlen > len) return;
		if ((type == 1 && rdlen == 4) || (type == 28 && rdlen == 16)) {
			n.family = type == 1 ? AF_INET : AF_INET6;
			memset(n.addr, 0, sizeof n.addr);
			memcpy(n.addr, m + o, rdlen);
			w->cb(&n, w->ctx);
		}
		o += rdlen;
	}
}

/* The server name of a TLS ClientHello at the start of a TCP payload. Only
 * what is in this one segment: a long ClientHello may have it in the next. */
static void sni(wg_names *w, const uint8_t *p, int len, int family, const uint8_t *dst, uint16_t lport) {
	if (len < 43 || p[0] != 0x16 || p[1] != 0x03 || p[5] != 0x01) return;
	int o = 5 + 4 + 2 + 32;
	o += 1 + p[o]; /* session id */
	if (o + 2 > len) return;
	o += 2 + be16(p + o); /* cipher suites */
	if (o + 1 > len) return;
	o += 1 + p[o]; /* compression */
	if (o + 2 > len) return;
	int end = o + 2 + be16(p + o);
	o += 2;
	if (end > len) end = len;
	while (o + 4 <= end) {
		int type = be16(p + o), elen = be16(p + o + 2);
		o += 4;
		if (type == 0) {
			if (o + 5 > end) return;
			int nlen = be16(p + o + 3);
			if (p[o + 2] != 0 || o + 5 + nlen > end || nlen <= 0 || nlen >= 256) return;
			wg_name n = {.kind = WG_NAME_SNI, .family = family, .lport = lport};
			memcpy(n.addr, dst, family == AF_INET ? 4 : 16);
			memcpy(n.name, p + o + 5, nlen);
			n.name[nlen] = 0;
			if (plain(n.name)) w->cb(&n, w->ctx);
			return;
		}
		o += elen;
	}
}

static void packet(u_char *user, const struct pcap_pkthdr *h, const u_char *bytes) {
	wg_names *w = (wg_names *)user;
	const uint8_t *p = bytes;
	int len = (int)h->caplen, family = 0;
	switch (w->linktype) {
	case DLT_EN10MB:
		if (len < 14) return;
		family = be16(p + 12) == 0x0800 ? 4 : be16(p + 12) == 0x86dd ? 6 : 0;
		p += 14, len -= 14;
		break;
	case DLT_NULL: {
		if (len < 4) return;
		uint32_t af;
		memcpy(&af, p, 4);
		family = af == AF_INET ? 4 : af == AF_INET6 ? 6 : 0;
		p += 4, len -= 4;
		break;
	}
	case DLT_RAW:
		if (len < 1) return;
		family = p[0] >> 4;
		break;
	default:
		return;
	}
	int proto, hl;
	const uint8_t *dst;
	if (family == 4) {
		if (len < 20) return;
		hl = (p[0] & 0x0f) * 4;
		proto = p[9];
		dst = p + 16;
	} else if (family == 6) {
		if (len < 40) return;
		hl = 40;
		proto = p[6]; /* extension headers are not followed */
		dst = p + 24;
	} else {
		return;
	}
	if (hl > len) return;
	const uint8_t *t = p + hl;
	int tlen = len - hl;
	if (proto == IPPROTO_UDP && tlen >= 8) {
		if (be16(t) == 53) dns(w, t + 8, tlen - 8);
	} else if (proto == IPPROTO_TCP && tlen >= 20) {
		int thl = (t[12] >> 4) * 4;
		if (thl < 20 || thl > tlen) return;
		if (be16(t + 2) == 443)
			sni(w, t + thl, tlen - thl, family == 4 ? AF_INET : AF_INET6, dst, be16(t));
	}
}

static void *run(void *arg) {
	wg_names *w = arg;
	while (!atomic_load(&w->stop)) {
		if (pcap_dispatch(w->pc, -1, packet, (u_char *)w) < 0) {
			atomic_store(&w->dead, 1);
			while (!atomic_load(&w->stop)) usleep(200000);
		}
	}
	pcap_close(w->pc);
	free(w);
	return NULL;
}

wg_names *wg_names_start(const char *ifname, wg_name_callback cb, void *ctx, char *err, int errlen) {
	char perr[PCAP_ERRBUF_SIZE] = "";
	pcap_t *pc = pcap_create(ifname, perr);
	if (!pc) {
		snprintf(err, errlen, "%s", perr);
		return NULL;
	}
	pcap_set_snaplen(pc, 4096);
	pcap_set_promisc(pc, 0);
	pcap_set_timeout(pc, 500);
	pcap_set_immediate_mode(pc, 1);
	if (pcap_activate(pc) < 0) {
		snprintf(err, errlen, "%s", pcap_geterr(pc));
		pcap_close(pc);
		return NULL;
	}
	struct bpf_program prog;
	if (pcap_compile(pc, &prog, "udp src port 53 or tcp dst port 443", 1, PCAP_NETMASK_UNKNOWN) != 0 ||
		pcap_setfilter(pc, &prog) != 0) {
		snprintf(err, errlen, "%s", pcap_geterr(pc));
		pcap_close(pc);
		return NULL;
	}
	pcap_freecode(&prog);
	wg_names *w = calloc(1, sizeof *w);
	w->pc = pc;
	w->linktype = pcap_datalink(pc);
	w->cb = cb;
	w->ctx = ctx;
	pthread_t th;
	if (pthread_create(&th, NULL, run, w) != 0) {
		snprintf(err, errlen, "cannot start a thread");
		pcap_close(pc);
		free(w);
		return NULL;
	}
	pthread_detach(th);
	return w;
}

int wg_names_alive(wg_names *w) { return !atomic_load(&w->dead); }

/* The thread sees it within the read timeout (500 ms), then frees w: w is
 * not touched here after the flag is set. */
void wg_names_stop(wg_names *w) { atomic_store(&w->stop, 1); }
