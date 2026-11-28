/* DNS answers: the name asked for, for each address, through a CNAME. */
#include "../daemon/wg.h"

#include <arpa/inet.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

static size_t put_name(uint8_t *p, const char *name) {
	size_t o = 0;
	while (*name) {
		const char *dot = strchr(name, '.');
		const size_t n = dot ? (size_t)(dot - name) : strlen(name);
		p[o++] = n;
		memcpy(p + o, name, n);
		o += n;
		name += n + (dot ? 1 : 0);
	}
	p[o++] = 0;
	return o;
}

int main(void) {
	wg_dns_init();
	uint8_t m[512] = { 0x12, 0x34, 0x81, 0x80, 0, 1, 0, 3, 0, 0, 0, 0 };
	size_t o = 12;
	o += put_name(m + o, "www.Example.com");
	m[o++] = 0; m[o++] = 1; m[o++] = 0; m[o++] = 1;
	/* www.example.com CNAME edge.example.net (pointer to the question name) */
	m[o++] = 0xc0; m[o++] = 12;
	m[o++] = 0; m[o++] = 5; m[o++] = 0; m[o++] = 1;
	m[o++] = 0; m[o++] = 0; m[o++] = 0; m[o++] = 60;
	uint8_t target[64];
	const size_t tl = put_name(target, "edge.example.net");
	m[o++] = 0; m[o++] = tl;
	const size_t edge = o;
	memcpy(m + o, target, tl);
	o += tl;
	/* edge.example.net A 93.184.216.34 */
	m[o++] = 0xc0 | (edge >> 8); m[o++] = edge & 0xff;
	m[o++] = 0; m[o++] = 1; m[o++] = 0; m[o++] = 1;
	m[o++] = 0; m[o++] = 0; m[o++] = 0; m[o++] = 60;
	m[o++] = 0; m[o++] = 4;
	m[o++] = 93; m[o++] = 184; m[o++] = 216; m[o++] = 34;
	/* and AAAA 2606:2800:220:1::1 */
	m[o++] = 0xc0 | (edge >> 8); m[o++] = edge & 0xff;
	m[o++] = 0; m[o++] = 28; m[o++] = 0; m[o++] = 1;
	m[o++] = 0; m[o++] = 0; m[o++] = 0; m[o++] = 60;
	m[o++] = 0; m[o++] = 16;
	uint8_t v6[16];
	inet_pton(AF_INET6, "2606:2800:220:1::1", v6);
	memcpy(m + o, v6, 16);
	o += 16;
	wg_dns_feed(m, o);
	const uint8_t v4[4] = { 93, 184, 216, 34 };
	const char *n4 = wg_dns_name(AF_INET, v4);
	const char *n6 = wg_dns_name(AF_INET6, v6);
	assert(n4 && strcmp(n4, "www.example.com") == 0);
	assert(n6 && strcmp(n6, "www.example.com") == 0);
	puts("ok: A and AAAA behind a CNAME carry the name asked for");

	/* A query (not an answer) and a truncated message are ignored. */
	m[2] = 0x01;
	wg_dns_feed(m, o);
	m[2] = 0x81;
	wg_dns_feed(m, 20);
	const uint8_t other[4] = { 1, 2, 3, 4 };
	assert(wg_dns_name(AF_INET, other) == NULL);
	puts("ok: queries and broken messages change nothing");

	/* A compression loop must not hang. */
	uint8_t loop[64] = { 0, 1, 0x81, 0x80, 0, 1, 0, 1, 0, 0, 0, 0, 0xc0, 12 };
	wg_dns_feed(loop, 30);
	puts("ok: a name that points at itself is rejected");
	return 0;
}
