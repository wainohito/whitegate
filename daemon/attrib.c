/* From a packet to the program it belongs to: shared by the log (NFLOG)
 * and by protection (NFQUEUE). */
#include "wg.h"

#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>

bool wg_parse_packet(const uint8_t *p, int len, WgTuple *t, const uint8_t **l4, int *l4len,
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

void wg_tuple_fill(WgTuple *t, const uint8_t *src, const uint8_t *dst, const uint8_t *l4, bool out) {
	const size_t alen = t->family == AF_INET ? 4 : 16;
	const uint16_t sport = (l4[0] << 8) | l4[1], dport = (l4[2] << 8) | l4[3];
	memcpy(t->local, out ? src : dst, alen);
	memcpy(t->remote, out ? dst : src, alen);
	t->lport = out ? sport : dport;
	t->rport = out ? dport : sport;
}

bool wg_tcp_syn_only(const WgTuple *t, const uint8_t *l4, int l4len) {
	return t->proto == IPPROTO_TCP && l4len >= 14 && (l4[13] & 0x12) == 0x02;
}

static WgProc *named(const char *app, const char *name, const char *kind) {
	WgProc *p = wg_proc_unknown(0, false);
	g_free(p->app_id);
	g_free(p->name);
	g_free(p->kind);
	p->app_id = g_strdup(app);
	p->name = g_strdup(name);
	p->kind = g_strdup(kind);
	return p;
}

WgProc *wg_attribute(const WgTuple *t, bool out) {
	uint32_t inode = 0;
	uid_t suid = 0;
	WgProc *p = NULL;
	if (wg_sock_lookup(t, &inode, &suid)) {
		p = wg_proc_for_socket(inode, suid);
	}
	if (p) {
		return p;
	}
	if (out && t->rport == 53) {
		/* A name lookup by a program already gone: the system's. */
		return named("(dns)", "DNS lookups", "system");
	}
	if (inode) {
		return wg_proc_unknown(suid, true);
	}
	if (out) {
		return wg_proc_unknown(0, false);
	}
	/* Nothing listens there: someone tried a closed door. */
	return named("(closed)", "(closed)", "none");
}
