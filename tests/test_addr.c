#include "../daemon/wg.h"

#include <arpa/inet.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <sys/socket.h>

static bool lan(const char *s) {
	uint8_t a[16];
	const int f = strchr(s, ':') ? AF_INET6 : AF_INET;
	inet_pton(f, s, a);
	return wg_addr_is_lan(f, a);
}

int main(void) {
	assert(lan("192.168.1.5") && lan("10.0.0.1") && lan("172.20.3.4") && lan("169.254.1.1"));
	assert(lan("224.0.0.251") && lan("fe80::1") && lan("fd00::5") && lan("ff02::fb"));
	assert(!lan("93.184.216.34") && !lan("172.32.0.1") && !lan("2606:2800:220:1::1"));
	puts("ok: the local network is told from the Internet");
	return 0;
}
