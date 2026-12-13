/* WhiteGate for NextBSD: the sockets of the computer, from the kernel's
 * lists (net.inet.tcp.pcblist, net.inet.udp.pcblist), and which process
 * holds each (kern.file). Takes the place of sockdiag.c.
 *
 * Linux names a socket by its inode; here a socket is the kernel address
 * of its struct socket. The rest of whitegated keeps a 32-bit "inode", so
 * each address gets a small number of its own (ids), which proc.c turns
 * back into the address to find the process. */
#include "wg.h"
#include "bsd.h"

/* In this order: in_pcb.h shows struct xinpcb only after socketvar.h. */
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/socketvar.h>
#include <sys/file.h>
#include <sys/sysctl.h>
#include <net/route.h>
#include <netinet/in.h>
#include <netinet/in_pcb.h>
#include <netinet/tcp_fsm.h>
#include <netinet/tcp_var.h>
#include <string.h>

static GHashTable *addr_id;  /* kernel address -> id */
static GHashTable *id_addr;  /* id -> kernel address */
static guint32 next_id = 1;

static GHashTable *addr_pid; /* kernel address of a socket -> pid */
static gint64 files_read;    /* when kern.file was last read */

/* The Linux TCP states that dbus.c and main.c ask for. */
static uint8_t linux_state(int s) {
	switch (s) {
	case TCPS_LISTEN: return TCP_LISTEN;
	case TCPS_SYN_SENT: return TCP_SYN_SENT;
	case TCPS_SYN_RECEIVED: return 3;
	case TCPS_ESTABLISHED: return TCP_ESTABLISHED;
	case TCPS_CLOSE_WAIT: return 8;
	case TCPS_FIN_WAIT_1: return 4;
	case TCPS_CLOSING: return 11;
	case TCPS_LAST_ACK: return 9;
	case TCPS_FIN_WAIT_2: return 5;
	case TCPS_TIME_WAIT: return 6;
	default: return 7; /* closed */
	}
}

static guint32 id_for(uint64_t addr) {
	gpointer v = g_hash_table_lookup(addr_id, &addr);
	if (v) {
		return GPOINTER_TO_UINT(v);
	}
	/* Forget the oldest when there are many: closed sockets' numbers. */
	if (g_hash_table_size(addr_id) > 65536) {
		g_hash_table_remove_all(addr_id);
		g_hash_table_remove_all(id_addr);
	}
	const guint32 id = next_id++;
	if (next_id == 0) {
		next_id = 1;
	}
	uint64_t *k = g_new(uint64_t, 1);
	*k = addr;
	g_hash_table_insert(addr_id, k, GUINT_TO_POINTER(id));
	uint64_t *v2 = g_new(uint64_t, 1);
	*v2 = addr;
	g_hash_table_insert(id_addr, GUINT_TO_POINTER(id), v2);
	return id;
}

bool wg_sock_init(void) {
	addr_id = g_hash_table_new_full(g_int64_hash, g_int64_equal, g_free, NULL);
	id_addr = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
	addr_pid = g_hash_table_new_full(g_int64_hash, g_int64_equal, g_free, NULL);
	return true;
}

static void *read_sysctl(const char *name, size_t *len) {
	for (int tries = 0; tries < 5; tries++) {
		size_t n = 0;
		if (sysctlbyname(name, NULL, &n, NULL, 0) != 0) {
			return NULL;
		}
		n += n / 4 + 4096; /* room for what opens meanwhile */
		void *buf = g_malloc(n);
		if (sysctlbyname(name, buf, &n, NULL, 0) == 0) {
			*len = n;
			return buf;
		}
		g_free(buf);
		if (errno != ENOMEM) {
			return NULL;
		}
	}
	return NULL;
}

static void fill_tuple(WgSock *s, const struct xinpcb *xi, uint8_t proto) {
	const struct in_conninfo *c = &xi->inp_inc;
	s->t.proto = proto;
	s->t.lport = ntohs(c->inc_lport);
	s->t.rport = ntohs(c->inc_fport);
	if (xi->inp_vflag & INP_IPV6) {
		s->t.family = AF_INET6;
		memcpy(s->t.local, &c->inc6_laddr, 16);
		memcpy(s->t.remote, &c->inc6_faddr, 16);
	} else {
		s->t.family = AF_INET;
		memcpy(s->t.local, &c->inc_laddr, 4);
		memcpy(s->t.remote, &c->inc_faddr, 4);
	}
}

GArray *wg_sock_dump(int family, uint8_t proto, uint32_t states) {
	GArray *out = g_array_new(FALSE, TRUE, sizeof(WgSock));
	size_t len = 0;
	char *buf = read_sysctl(proto == IPPROTO_TCP ? "net.inet.tcp.pcblist" : "net.inet.udp.pcblist", &len);
	if (!buf || len < sizeof(struct xinpgen)) {
		g_free(buf);
		return out;
	}
	const struct xinpgen *head = (const struct xinpgen *)buf;
	size_t off = head->xig_len;
	while (off + sizeof(struct xinpgen) <= len) {
		const ksize_t rec = *(const ksize_t *)(buf + off);
		if (rec <= sizeof(struct xinpgen)) {
			break; /* the closing xinpgen */
		}
		const struct xinpcb *xi;
		int state = TCPS_ESTABLISHED;
		if (proto == IPPROTO_TCP) {
			const struct xtcpcb *xt = (const struct xtcpcb *)(buf + off);
			xi = &xt->xt_inp;
			state = xt->t_state;
		} else {
			xi = (const struct xinpcb *)(buf + off);
		}
		off += rec;
		const int fam = (xi->inp_vflag & INP_IPV6) ? AF_INET6 : AF_INET;
		if (fam != family) {
			/* A dual-stack socket bound to :: shows as IPv6 only. */
			continue;
		}
		WgSock s = { 0 };
		fill_tuple(&s, xi, proto);
		s.state = proto == IPPROTO_TCP ? linux_state(state) : 7;
		if (proto == IPPROTO_TCP && !(states & (1u << s.state))) {
			continue;
		}
		s.uid = xi->xi_socket.so_uid;
		s.inode = id_for(xi->xi_socket.xso_so);
		g_array_append_val(out, s);
	}
	g_free(buf);
	return out;
}

/* Matching ends: the same addresses and ports, a wildcard local address
 * matching any (a UDP socket bound to *:port answers from the one used). */
static bool same(const WgTuple *want, const WgTuple *have, bool exact) {
	if (want->proto != have->proto || want->lport != have->lport) {
		return false;
	}
	if (exact) {
		const size_t n = want->family == AF_INET ? 4 : 16;
		return want->family == have->family && want->rport == have->rport
			&& memcmp(want->remote, have->remote, n) == 0
			&& (memcmp(want->local, have->local, n) == 0 || wg_addr_is_any(have->family, have->local));
	}
	/* Unconnected UDP: bound to the port, sending to anyone. */
	return have->rport == 0 && (have->family == want->family || have->family == AF_INET6);
}

static bool lookup(const WgTuple *t, uint32_t *inode, uid_t *uid, bool loose) {
	const int families[] = { t->family, t->family == AF_INET ? AF_INET6 : AF_INET };
	for (int pass = 0; pass < (loose ? 2 : 1); pass++) {
		for (int f = 0; f < 2; f++) {
			GArray *socks = wg_sock_dump(families[f], t->proto, ~0u);
			for (guint i = 0; i < socks->len; i++) {
				const WgSock *s = &g_array_index(socks, WgSock, i);
				if (same(t, &s->t, pass == 0)) {
					*inode = s->inode;
					*uid = s->uid;
					g_array_free(socks, TRUE);
					return true;
				}
			}
			g_array_free(socks, TRUE);
		}
	}
	return false;
}

bool wg_sock_lookup(const WgTuple *t, uint32_t *inode, uid_t *uid) {
	return lookup(t, inode, uid, t->proto == IPPROTO_UDP);
}

bool wg_sock_find(const WgTuple *t, uint32_t *inode, uid_t *uid) {
	return lookup(t, inode, uid, true);
}

/* kern.file: every open descriptor, with the data it points to (for a
 * socket, its struct socket). Read again at most ten times a second. */
static void read_files(void) {
	const gint64 now = g_get_monotonic_time();
	if (now - files_read < 100 * 1000) {
		return;
	}
	files_read = now;
	g_hash_table_remove_all(addr_pid);
	size_t len = 0;
	char *buf = read_sysctl("kern.file", &len);
	if (!buf) {
		return;
	}
	for (size_t off = 0; off + sizeof(struct xfile) <= len;) {
		const struct xfile *xf = (const struct xfile *)(buf + off);
		if (xf->xf_size <= 0) {
			break;
		}
		off += xf->xf_size;
		if (xf->xf_type != DTYPE_SOCKET || !xf->xf_data) {
			continue;
		}
		/* The first holder: a socket passed down to children (a
		 * service's workers) is named after the one that made it. */
		if (!g_hash_table_contains(addr_pid, &xf->xf_data)) {
			uint64_t *k = g_new(uint64_t, 1);
			*k = xf->xf_data;
			g_hash_table_insert(addr_pid, k, GINT_TO_POINTER(xf->xf_pid));
		}
	}
	g_free(buf);
}

int wg_bsd_pid_of(uint32_t id) {
	const uint64_t *addr = g_hash_table_lookup(id_addr, GUINT_TO_POINTER(id));
	if (!addr) {
		return 0;
	}
	/* Kernel addresses are used again as soon as a socket closes: a
	 * reading older than a moment may name a process long gone. */
	read_files();
	gpointer v;
	if (!g_hash_table_lookup_extended(addr_pid, addr, NULL, &v)) {
		files_read = 0; /* opened since the last reading */
		read_files();
		if (!g_hash_table_lookup_extended(addr_pid, addr, NULL, &v)) {
			return 0;
		}
	}
	return GPOINTER_TO_INT(v);
}

void wg_bsd_files_refresh(void) {
	read_files();
}

void wg_bsd_files_refresh_now(void) {
	files_read = 0;
	read_files();
}
