/* See cnames.h. */
#include "cnames.h"

#include <CommonCrypto/CommonCrypto.h>

#include <netinet/in.h>
#include <pcap/pcap.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

#define WG_QUIC_HELLO 4096 /* enough of a ClientHello for its server name */
#define WG_QUIC_SLOTS 8

struct wg_quic {
	int used;
	uint64_t stamp;
	uint8_t dcid[20];
	int dcidlen;
	uint8_t buf[WG_QUIC_HELLO];
	uint8_t have[WG_QUIC_HELLO];
};

struct wg_names {
	struct wg_quic quic[WG_QUIC_SLOTS];
	uint64_t quic_stamp;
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

/* The server name in a ClientHello, h at its handshake header (type 1).
 * 1: found (in out), 0: there is none, -1: h is cut short before it. */
static int hello_sni(const uint8_t *h, int len, char *out, int outlen) {
	if (len < 4) return -1;
	if (h[0] != 0x01) return 0;
	int o = 4 + 2 + 32; /* the handshake header, the version, random */
	if (o + 1 > len) return -1;
	o += 1 + h[o]; /* session id */
	if (o + 2 > len) return -1;
	o += 2 + be16(h + o); /* cipher suites */
	if (o + 1 > len) return -1;
	o += 1 + h[o]; /* compression */
	if (o + 2 > len) return -1;
	int end = o + 2 + be16(h + o);
	o += 2;
	while (o < end) {
		if (o + 4 > len) return -1;
		int type = be16(h + o), elen = be16(h + o + 2);
		o += 4;
		if (type == 0) {
			if (o + 5 > len) return -1;
			int nlen = be16(h + o + 3);
			if (h[o + 2] != 0 || nlen <= 0 || nlen >= outlen) return 0;
			if (o + 5 + nlen > len) return -1;
			memcpy(out, h + o + 5, nlen);
			out[nlen] = 0;
			return plain(out) ? 1 : 0;
		}
		o += elen;
	}
	return 0;
}

static void emit_sni(wg_names *w, int kind, const char *name, int family, const uint8_t *dst, uint16_t lport) {
	wg_name n = {.kind = kind, .family = family, .lport = lport};
	memcpy(n.addr, dst, family == AF_INET ? 4 : 16);
	snprintf(n.name, sizeof n.name, "%s", name);
	w->cb(&n, w->ctx);
}

/* The server name of a TLS ClientHello at the start of a TCP payload. Only
 * what is in this one segment: a long ClientHello may have it in the next. */
static void sni(wg_names *w, const uint8_t *p, int len, int family, const uint8_t *dst, uint16_t lport) {
	if (len < 9 || p[0] != 0x16 || p[1] != 0x03) return;
	char name[256];
	if (hello_sni(p + 5, len - 5, name, sizeof name) == 1) emit_sni(w, WG_NAME_SNI, name, family, dst, lport);
}

/* --- QUIC: the ClientHello in a client's Initial packets (RFC 9000, 9001,
 * 9369). Their keys come from the connection ID the client chose, so anyone
 * can read them; only the server name is taken. The tag is not checked: what
 * comes out must still be a ClientHello. */

static void hmac256(const uint8_t *key, int klen, const uint8_t *msg, int mlen, uint8_t out[32]) {
	CCHmac(kCCHmacAlgSHA256, key, klen, msg, mlen, out);
}

/* HKDF-Expand-Label (RFC 8446), for outputs of 32 bytes at most. */
static void expand_label(const uint8_t secret[32], const char *label, uint8_t *out, int outlen) {
	uint8_t info[100];
	int ll = (int)strlen(label), n = 0;
	info[n++] = 0, info[n++] = (uint8_t)outlen;
	info[n++] = (uint8_t)(6 + ll);
	memcpy(info + n, "tls13 ", 6), n += 6;
	memcpy(info + n, label, ll), n += ll;
	info[n++] = 0; /* no context */
	info[n++] = 1; /* the first block */
	uint8_t t[32];
	hmac256(secret, 32, info, n, t);
	memcpy(out, t, outlen);
}

static int aes_block(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]) {
	size_t moved = 0;
	return CCCrypt(kCCEncrypt, kCCAlgorithmAES, kCCOptionECBMode, key, 16, NULL, in, 16, out, 16, &moved) == kCCSuccess;
}

int wg_names_quic_keys(uint32_t version, const uint8_t *dcid, int dcidlen, uint8_t key[16], uint8_t iv[12], uint8_t hp[16]) {
	static const uint8_t salt1[20] = {0x38, 0x76, 0x2c, 0xf7, 0xf5, 0x59, 0x34, 0xb3, 0x4d, 0x17,
		0x9a, 0xe6, 0xa4, 0xc8, 0x0c, 0xad, 0xcc, 0xbb, 0x7f, 0x0a};
	static const uint8_t salt2[20] = {0x0d, 0xed, 0xe3, 0xde, 0xf7, 0x00, 0xa6, 0xdb, 0x81, 0x93,
		0x81, 0xbe, 0x6e, 0x26, 0x9d, 0xcb, 0xf9, 0xbd, 0x2e, 0xd9};
	int v2 = version == 0x6b3343cf;
	if (version != 1 && !v2) return 0;
	uint8_t initial[32], client[32];
	hmac256(v2 ? salt2 : salt1, 20, dcid, dcidlen, initial); /* HKDF-Extract */
	expand_label(initial, "client in", client, 32);
	expand_label(client, v2 ? "quicv2 key" : "quic key", key, 16);
	expand_label(client, v2 ? "quicv2 iv" : "quic iv", iv, 12);
	expand_label(client, v2 ? "quicv2 hp" : "quic hp", hp, 16);
	return 1;
}

static int varint(const uint8_t *p, int len, int *o, uint64_t *v) {
	if (*o >= len) return 0;
	int n = 1 << (p[*o] >> 6);
	if (*o + n > len) return 0;
	uint64_t x = p[*o] & 0x3f;
	for (int i = 1; i < n; i++) x = x << 8 | p[*o + i];
	*o += n;
	*v = x;
	return 1;
}

/* A ClientHello being put together from CRYPTO frames, which may come out
 * of order and in more than one packet. */
static void quic_crypto(wg_names *w, const uint8_t *dcid, int dcidlen, const uint8_t *data, uint64_t off, uint64_t n,
	int family, const uint8_t *dst, uint16_t lport) {
	if (off >= WG_QUIC_HELLO || n == 0) return;
	if (off + n > WG_QUIC_HELLO) n = WG_QUIC_HELLO - off;
	struct wg_quic *q = NULL, *oldest = &w->quic[0];
	for (int i = 0; i < WG_QUIC_SLOTS; i++) {
		struct wg_quic *s = &w->quic[i];
		if (s->used && s->dcidlen == dcidlen && !memcmp(s->dcid, dcid, dcidlen)) q = s;
		if (!s->used || (oldest->used && s->stamp < oldest->stamp)) oldest = s;
	}
	if (!q) {
		q = oldest;
		memset(q, 0, sizeof *q);
		q->used = 1;
		q->dcidlen = dcidlen;
		memcpy(q->dcid, dcid, dcidlen);
	}
	q->stamp = ++w->quic_stamp;
	memcpy(q->buf + off, data, n);
	memset(q->have + off, 1, n);
	int have = 0;
	while (have < WG_QUIC_HELLO && q->have[have]) have++;
	char name[256];
	int r = hello_sni(q->buf, have, name, sizeof name);
	if (r == -1 && have < WG_QUIC_HELLO) return; /* more to come */
	if (r == 1) emit_sni(w, WG_NAME_QUIC, name, family, dst, lport);
	q->used = 0;
}

static void quic(wg_names *w, const uint8_t *p, int len, int family, const uint8_t *dst, uint16_t lport) {
	if (len < 1200 || (p[0] & 0xc0) != 0xc0) return; /* a client's Initial is padded to 1200 */
	uint32_t version = (uint32_t)p[1] << 24 | p[2] << 16 | p[3] << 8 | p[4];
	int type = (p[0] >> 4) & 3;
	if (!((version == 1 && type == 0) || (version == 0x6b3343cf && type == 1))) return;
	int o = 5, dcidlen = p[o++];
	if (dcidlen > 20 || o + dcidlen + 1 > len) return;
	const uint8_t *dcid = p + o;
	o += dcidlen;
	o += 1 + p[o]; /* the source connection ID */
	uint64_t tokenlen, length;
	if (!varint(p, len, &o, &tokenlen) || o + tokenlen > (uint64_t)len) return;
	o += (int)tokenlen;
	if (!varint(p, len, &o, &length) || o + length > (uint64_t)len || length < 20 + 16) return;
	int pn_off = o;

	uint8_t key[16], iv[12], hp[16], mask[16];
	if (!wg_names_quic_keys(version, dcid, dcidlen, key, iv, hp)) return;
	if (!aes_block(hp, p + pn_off + 4, mask)) return; /* header protection: its sample */
	uint8_t first = p[0] ^ (mask[0] & 0x0f);
	int pnlen = (first & 3) + 1;
	uint8_t nonce[12];
	memcpy(nonce, iv, 12);
	for (int i = 0; i < pnlen; i++) nonce[12 - pnlen + i] ^= p[pn_off + i] ^ mask[1 + i];

	/* AES-GCM's payload is AES-CTR from counter 2: no tag check (see above). */
	int start = pn_off + pnlen, n = (int)length - pnlen - 16;
	if (n <= 0 || n > 1500) return;
	uint8_t pt[1500], ctr[16], ks[16];
	memcpy(ctr, nonce, 12);
	for (int b = 0; b * 16 < n; b++) {
		uint32_t c = (uint32_t)b + 2;
		ctr[12] = c >> 24, ctr[13] = c >> 16, ctr[14] = c >> 8, ctr[15] = (uint8_t)c;
		if (!aes_block(key, ctr, ks)) return;
		for (int i = 0; i < 16 && b * 16 + i < n; i++) pt[b * 16 + i] = p[start + b * 16 + i] ^ ks[i];
	}

	/* The frames: CRYPTO taken, PADDING, PING and ACK passed over. */
	o = 0;
	while (o < n) {
		uint64_t ftype, a, b, c;
		if (!varint(pt, n, &o, &ftype)) return;
		switch (ftype) {
		case 0x00: case 0x01:
			break;
		case 0x02: case 0x03: {
			uint64_t ranges;
			if (!varint(pt, n, &o, &a) || !varint(pt, n, &o, &b) || !varint(pt, n, &o, &ranges) ||
				!varint(pt, n, &o, &c)) return;
			for (uint64_t i = 0; i < ranges * 2; i++) if (!varint(pt, n, &o, &a)) return;
			if (ftype == 0x03) for (int i = 0; i < 3; i++) if (!varint(pt, n, &o, &a)) return;
			break;
		}
		case 0x06:
			if (!varint(pt, n, &o, &a) || !varint(pt, n, &o, &b) || o + b > (uint64_t)n) return;
			quic_crypto(w, dcid, dcidlen, pt + o, a, b, family, dst, lport);
			o += (int)b;
			break;
		default:
			return;
		}
	}
}

static void test_name(const wg_name *n, void *ctx) { snprintf((char *)ctx, 256, "%s", n->name); }

int wg_names_test_quic(const uint8_t *p1, int len1, const uint8_t *p2, int len2, char out[256]) {
	wg_names *w = calloc(1, sizeof *w);
	if (!w) return 0;
	uint8_t dst[16] = {0};
	w->cb = test_name;
	w->ctx = out;
	out[0] = 0;
	quic(w, p1, len1, AF_INET, dst, 50000);
	if (p2) quic(w, p2, len2, AF_INET, dst, 50000);
	free(w);
	return out[0] != 0;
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
		else if (be16(t + 2) == 443) quic(w, t + 8, tlen - 8, family == 4 ? AF_INET : AF_INET6, dst, be16(t));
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
	if (pcap_compile(pc, &prog, "udp src port 53 or tcp dst port 443 or (udp dst port 443 and greater 1200)", 1,
		PCAP_NETMASK_UNKNOWN) != 0 ||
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
