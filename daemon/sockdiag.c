/* Sockets from the kernel (sock_diag): which socket a connection is, and
 * the sockets listening or connected now. */
#include "wg.h"

#include <errno.h>
#include <libmnl/libmnl.h>
#include <linux/inet_diag.h>
#include <linux/sock_diag.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>

static struct mnl_socket *nl;
static unsigned seq;

bool wg_sock_init(void) {
	nl = mnl_socket_open(NETLINK_SOCK_DIAG);
	if (!nl || mnl_socket_bind(nl, 0, MNL_SOCKET_AUTOPID) < 0) {
		g_warning("sock_diag: %s", g_strerror(errno));
		return false;
	}
	return true;
}

static void put_addr(__be32 *dst, int family, const uint8_t *addr) {
	memcpy(dst, addr, family == AF_INET ? 4 : 16);
}

typedef struct {
	GArray *out;
	int family;
	uint8_t proto;
	bool one;
	bool found;
	uint32_t inode;
	uid_t uid;
} Collect;

static int on_msg(const struct nlmsghdr *nlh, void *data) {
	Collect *c = data;
	const struct inet_diag_msg *m = mnl_nlmsg_get_payload(nlh);
	if (c->one) {
		c->found = true;
		c->inode = m->idiag_inode;
		c->uid = m->idiag_uid;
		return MNL_CB_OK;
	}
	WgSock s = { 0 };
	s.t.family = m->idiag_family;
	s.t.proto = c->proto;
	memcpy(s.t.local, m->id.idiag_src, m->idiag_family == AF_INET ? 4 : 16);
	memcpy(s.t.remote, m->id.idiag_dst, m->idiag_family == AF_INET ? 4 : 16);
	s.t.lport = ntohs(m->id.idiag_sport);
	s.t.rport = ntohs(m->id.idiag_dport);
	s.state = m->idiag_state;
	s.inode = m->idiag_inode;
	s.uid = m->idiag_uid;
	g_array_append_val(c->out, s);
	return MNL_CB_OK;
}

static bool request(Collect *c, int family, uint8_t proto, uint32_t states,
		const uint8_t *src, uint16_t sport, const uint8_t *dst, uint16_t dport, bool dump) {
	char buf[MNL_SOCKET_BUFFER_SIZE];
	struct nlmsghdr *nlh = mnl_nlmsg_put_header(buf);
	nlh->nlmsg_type = SOCK_DIAG_BY_FAMILY;
	nlh->nlmsg_flags = NLM_F_REQUEST | (dump ? NLM_F_DUMP : 0);
	nlh->nlmsg_seq = ++seq;
	struct inet_diag_req_v2 *req = mnl_nlmsg_put_extra_header(nlh, sizeof(*req));
	req->sdiag_family = family;
	req->sdiag_protocol = proto;
	req->idiag_states = states;
	req->id.idiag_cookie[0] = INET_DIAG_NOCOOKIE;
	req->id.idiag_cookie[1] = INET_DIAG_NOCOOKIE;
	if (!dump) {
		put_addr(req->id.idiag_src, family, src);
		put_addr(req->id.idiag_dst, family, dst);
		req->id.idiag_sport = htons(sport);
		req->id.idiag_dport = htons(dport);
	}
	if (mnl_socket_sendto(nl, nlh, nlh->nlmsg_len) < 0) {
		return false;
	}
	const unsigned portid = mnl_socket_get_portid(nl);
	int ret;
	while ((ret = mnl_socket_recvfrom(nl, buf, sizeof(buf))) > 0) {
		ret = mnl_cb_run(buf, ret, seq, portid, on_msg, c);
		if (ret <= MNL_CB_STOP) {
			break;
		}
		if (!dump) {
			break;
		}
	}
	return ret >= 0;
}

/* The socket listening on a local port (for a connection still in its
 * handshake, which has no socket of its own yet). */
static bool listener_of(const WgTuple *t, uint32_t *inode, uid_t *uid) {
	const int families[] = { t->family, t->family == AF_INET ? AF_INET6 : AF_INET };
	for (int f = 0; f < 2; f++) {
		GArray *socks = wg_sock_dump(families[f], IPPROTO_TCP, 1u << 10 /* TCP_LISTEN */);
		bool hit = false;
		for (guint i = 0; i < socks->len && !hit; i++) {
			const WgSock *s = &g_array_index(socks, WgSock, i);
			if (s->t.lport == t->lport && s->inode) {
				*inode = s->inode;
				*uid = s->uid;
				hit = true;
			}
		}
		g_array_free(socks, TRUE);
		if (hit) {
			return true;
		}
	}
	return false;
}

/* The socket of a connection, looked for among all of them: one bound to
 * a device (SO_BINDTODEVICE; NetworkManager's connectivity check, for
 * one) isn't found by the exact request, which would need its interface. */
static bool dumped(const WgTuple *t, uint32_t *inode, uid_t *uid) {
	const size_t n = t->family == AF_INET ? 4 : 16;
	GArray *socks = wg_sock_dump(t->family, t->proto, ~0u);
	bool hit = false;
	for (guint i = 0; i < socks->len && !hit; i++) {
		const WgSock *s = &g_array_index(socks, WgSock, i);
		if (s->inode && s->t.lport == t->lport && s->t.rport == t->rport &&
				memcmp(s->t.local, t->local, n) == 0 && memcmp(s->t.remote, t->remote, n) == 0) {
			*inode = s->inode;
			*uid = s->uid;
			hit = true;
		}
	}
	g_array_free(socks, TRUE);
	return hit;
}

/* Only the exact requests (cheap: no list of all sockets). */
bool wg_sock_find(const WgTuple *t, uint32_t *inode, uid_t *uid) {
	Collect c = { .one = true, .proto = t->proto };
	if (nl && ((request(&c, t->family, t->proto, ~0u, t->local, t->lport, t->remote, t->rport, false) && c.inode) ||
			(t->proto != IPPROTO_TCP &&
			 request(&c, t->family, t->proto, ~0u, t->remote, t->rport, t->local, t->lport, false) && c.inode))) {
		*inode = c.inode;
		*uid = c.uid;
		return true;
	}
	return false;
}

bool wg_sock_lookup(const WgTuple *t, uint32_t *inode, uid_t *uid) {
	if (!nl) {
		return false;
	}
	Collect c = { .one = true, .proto = t->proto };
	/* TCP finds a socket by (local, remote); UDP by the way a packet would
	 * arrive, (remote, local), so for UDP either order may be the one. Not
	 * the other way round for TCP: the kernel then falls back to a socket
	 * listening on the remote port, and a connection out to port 80 was
	 * taken for the local web server listening on port 80. */
	if ((request(&c, t->family, t->proto, ~0u, t->local, t->lport, t->remote, t->rport, false) && c.inode) ||
			(t->proto != IPPROTO_TCP &&
			 request(&c, t->family, t->proto, ~0u, t->remote, t->rport, t->local, t->lport, false) && c.inode)) {
		*inode = c.inode;
		*uid = c.uid;
		return true;
	}
	if (dumped(t, inode, uid)) {
		return true;
	}
	/* Found, but a request socket (SYN_RECV) without an inode: its
	 * listener is the service. */
	if (t->proto == IPPROTO_TCP) {
		return listener_of(t, inode, uid);
	}
	return false;
}

GArray *wg_sock_dump(int family, uint8_t proto, uint32_t states) {
	Collect c = { .out = g_array_new(FALSE, TRUE, sizeof(WgSock)), .proto = proto, .family = family };
	if (nl) {
		request(&c, family, proto, states, NULL, 0, NULL, 0, true);
	}
	return c.out;
}
