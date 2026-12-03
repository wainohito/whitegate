/* wg_sock_lookup finds a connection's socket, also one bound to a device
 * (SO_BINDTODEVICE), as NetworkManager's connectivity check is: the
 * kernel's exact lookup misses those unless told the interface. Binding
 * to a device needs CAP_NET_RAW: without it the test is skipped. */
#include "../daemon/wg.h"

#include <arpa/inet.h>
#include <assert.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

/* Connects to a listener on 127.0.0.1 (bound to lo if asked) and checks
 * that its socket is the one found. 77: couldn't bind (skip). */
static int check(int server_port, bool bind_device) {
	const int c = socket(AF_INET, SOCK_STREAM, 0);
	assert(c >= 0);
	if (bind_device && setsockopt(c, SOL_SOCKET, SO_BINDTODEVICE, "lo", 3) < 0) {
		printf("skip: can't bind to a device (%s)\n", strerror(errno));
		close(c);
		return 77;
	}
	struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(server_port) };
	inet_pton(AF_INET, "127.0.0.1", &to.sin_addr);
	assert(connect(c, (struct sockaddr *)&to, sizeof(to)) == 0);
	struct sockaddr_in me;
	socklen_t len = sizeof(me);
	assert(getsockname(c, (struct sockaddr *)&me, &len) == 0);
	WgTuple t = { .family = AF_INET, .proto = IPPROTO_TCP };
	memcpy(t.local, &me.sin_addr, 4);
	memcpy(t.remote, &to.sin_addr, 4);
	t.lport = ntohs(me.sin_port);
	t.rport = server_port;
	struct stat st;
	assert(fstat(c, &st) == 0);
	uint32_t inode = 0;
	uid_t uid = 0;
	const bool found = wg_sock_lookup(&t, &inode, &uid);
	printf("%s: found=%d inode=%u (want %lu) uid=%u\n", bind_device ? "bound to lo" : "not bound",
		found, inode, (unsigned long)st.st_ino, uid);
	assert(found && inode == st.st_ino && uid == getuid());
	close(c);
	return 0;
}

/* A connection out to a port that a local service also listens on (a web
 * server on port 80, apt fetching from port 80) isn't taken for that
 * service when its own socket isn't found. */
static void not_the_listener(void) {
	const int l = socket(AF_INET, SOCK_STREAM, 0);
	struct sockaddr_in any = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_ANY) };
	socklen_t len = sizeof(any);
	assert(bind(l, (struct sockaddr *)&any, sizeof(any)) == 0 && listen(l, 4) == 0);
	assert(getsockname(l, (struct sockaddr *)&any, &len) == 0);
	struct stat st;
	assert(fstat(l, &st) == 0);
	/* No such connection: 127.0.0.1:9 to 127.0.0.9, the listener's port. */
	WgTuple t = { .family = AF_INET, .proto = IPPROTO_TCP, .lport = 9, .rport = ntohs(any.sin_port) };
	inet_pton(AF_INET, "127.0.0.1", t.local);
	inet_pton(AF_INET, "127.0.0.9", t.remote);
	uint32_t inode = 0;
	uid_t uid = 0;
	const bool found = wg_sock_lookup(&t, &inode, &uid);
	printf("out to a listened port: found=%d inode=%u (listener %lu)\n", found, inode, (unsigned long)st.st_ino);
	assert(!found || inode != st.st_ino);
	close(l);
}

int main(void) {
	if (!wg_sock_init()) {
		puts("skip: no sock_diag");
		return 77;
	}
	not_the_listener();
	const int s = socket(AF_INET, SOCK_STREAM, 0);
	struct sockaddr_in a = { .sin_family = AF_INET };
	inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
	socklen_t len = sizeof(a);
	assert(bind(s, (struct sockaddr *)&a, sizeof(a)) == 0 && listen(s, 4) == 0);
	assert(getsockname(s, (struct sockaddr *)&a, &len) == 0);
	const int port = ntohs(a.sin_port);
	assert(check(port, false) == 0);
	const int bound = check(port, true);
	close(s);
	if (bound == 0) {
		puts("ok: a connection's socket is found, also one bound to a device");
	}
	return bound;
}
