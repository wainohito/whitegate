/* The sockets open now, from the kernel's socket list (as netstat reads
 * it), on RenkuOS. In place of sockdiag.c. */
#include "wg.h"

#include <net_stat.h>
#include <netinet/in.h>
#include <string.h>
#include <syscalls.h>

static bool to_addr(const struct sockaddr_storage *s, uint8_t *addr, uint16_t *port) {
	if (s->ss_family == AF_INET) {
		const struct sockaddr_in *in = (const struct sockaddr_in *)s;
		memcpy(addr, &in->sin_addr, 4);
		*port = ntohs(in->sin_port);
		return true;
	}
	if (s->ss_family == AF_INET6) {
		const struct sockaddr_in6 *in6 = (const struct sockaddr_in6 *)s;
		memcpy(addr, &in6->sin6_addr, 16);
		*port = ntohs(in6->sin6_port);
		return true;
	}
	/* not bound or connected yet: all zero */
	memset(addr, 0, 16);
	*port = 0;
	return true;
}

GArray *wg_sock_dump(bool listeners) {
	GArray *out = g_array_new(FALSE, TRUE, sizeof(WgSock));
	const int families[] = { AF_INET, AF_INET6 };
	for (int f = 0; f < 2; f++) {
		uint32 cookie = 0;
		struct net_stat stat;
		while (_kern_get_next_socket_stat(families[f], &cookie, &stat) == B_OK) {
			if (stat.protocol != IPPROTO_TCP && stat.protocol != IPPROTO_UDP) {
				continue;
			}
			WgSock s;
			memset(&s, 0, sizeof(s));
			s.t.family = families[f];
			s.t.proto = stat.protocol;
			s.team = stat.owner;
			g_strlcpy(s.state, stat.state, sizeof(s.state));
			to_addr(&stat.address, s.t.local, &s.t.lport);
			to_addr(&stat.peer, s.t.remote, &s.t.rport);
			bool want;
			if (stat.protocol == IPPROTO_TCP) {
				want = listeners ? strcmp(s.state, "listen") == 0
					: strcmp(s.state, "established") == 0 || strcmp(s.state, "syn-sent") == 0;
			} else {
				const bool connected = s.t.rport != 0;
				want = listeners ? !connected && s.t.lport != 0 : connected;
			}
			if (want) {
				g_array_append_val(out, s);
			}
		}
	}
	return out;
}
