/* Lists the TCP sockets of this computer with the process holding each:
 * a check of sock.c and proc.c against sockstat. Run as root. */
#include "wg.h"
#include "bsd.h"

#include <stdio.h>
#include <sys/socket.h>
#include <netinet/in.h>

int main(void) {
	wg_sock_init();
	wg_appinfo_init();
	const int families[] = { AF_INET, AF_INET6 };
	int named = 0, total = 0;
	for (int f = 0; f < 2; f++) {
		GArray *socks = wg_sock_dump(families[f], IPPROTO_TCP, ~0u);
		for (guint i = 0; i < socks->len; i++) {
			const WgSock *s = &g_array_index(socks, WgSock, i);
			WgProc *p = wg_proc_for_inode(s->inode);
			char *l = wg_addr_str(s->t.family, s->t.local), *r = wg_addr_str(s->t.family, s->t.remote);
			printf("%-28s %s:%u %s:%u state=%u uid=%u pid=%d\n", p ? p->app_id : "-", l, s->t.lport, r,
				s->t.rport, s->state, s->uid, wg_bsd_pid_of(s->inode));
			total++;
			named += p != NULL;
			g_free(l);
			g_free(r);
			wg_proc_free(p);
		}
		g_array_free(socks, TRUE);
	}
	printf("%d of %d sockets named\n", named, total);
	return named == total ? 0 : 1;
}
