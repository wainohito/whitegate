/* WhiteGate: the names of the other ends, read from what passes one network
 * interface (libpcap, as root): the answers to DNS questions, and the site
 * a TLS or QUIC connection asks for (its ClientHello's server name). Nothing else is
 * read, and nothing is kept here. */
#pragma once

#include <stdint.h>

enum {
	WG_NAME_DNS = 1, /* addr is an answer to a DNS question for name */
	WG_NAME_SNI = 2, /* a TLS connection to addr asked for name */
	WG_NAME_QUIC = 3, /* a QUIC connection to addr asked for name */
};

typedef struct {
	int kind;
	int family;       /* AF_INET or AF_INET6 */
	uint8_t addr[16]; /* 4 or 16 bytes */
	uint16_t lport;   /* SNI: the connection's own port */
	char name[256];
} wg_name;

typedef void (*wg_name_callback)(const wg_name *n, void *ctx);

typedef struct wg_names wg_names;

/* Starts reading on the interface, on a thread of its own; the callback runs
 * there. NULL, with a reason in err, if it cannot be opened. */
wg_names *wg_names_start(const char *ifname, wg_name_callback cb, void *ctx, char *err, int errlen);

/* Whether it still reads (the interface may have gone). */
int wg_names_alive(wg_names *w);

/* The keys of a client's Initial packets (for the tests); 0 for a QUIC
 * version not known. */
int wg_names_quic_keys(uint32_t version, const uint8_t *dcid, int dcidlen, uint8_t key[16], uint8_t iv[12], uint8_t hp[16]);

/* For the tests: reads one or two client Initial packets (UDP payloads; p2
 * may be NULL) as from the network; 1 with the server name in out. */
int wg_names_test_quic(const uint8_t *p1, int len1, const uint8_t *p2, int len2, char out[256]);

/* Stops reading; w is freed by its thread. */
void wg_names_stop(wg_names *w);
