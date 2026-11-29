/* Names for addresses, from the DNS answers the computer receives: the
 * name a program asked for (www.example.com), not the CNAME it led to. */
#include "wg.h"

#include <arpa/inet.h>
#include <string.h>
#include <sys/socket.h>

typedef struct {
	char *name;
	gint64 expires; /* monotonic µs */
} Entry;

static GHashTable *names; /* "family:hex" -> Entry */
static const gint64 MIN_TTL = 3600LL * G_USEC_PER_SEC; /* a program may connect much later */

static char *key(int family, const uint8_t *addr) {
	const size_t n = family == AF_INET ? 4 : 16;
	GString *s = g_string_new(family == AF_INET ? "4:" : "6:");
	for (size_t i = 0; i < n; i++) {
		g_string_append_printf(s, "%02x", addr[i]);
	}
	return g_string_free(s, FALSE);
}

static void entry_free(gpointer p) {
	Entry *e = p;
	g_free(e->name);
	g_free(e);
}

void wg_dns_init(void) {
	names = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, entry_free);
}

/* A name known from before (the saved record): used until a fresh DNS
 * answer says otherwise. A program may still connect to an address it
 * looked up before whitegated started, and the person should see a name. */
void wg_dns_remember(int family, const char *ip, const char *name) {
	uint8_t a[16];
	if (!names || !ip || !name || !*name || inet_pton(family, ip, a) != 1) {
		return;
	}
	char *k = key(family, a);
	if (g_hash_table_contains(names, k)) {
		g_free(k);
		return;
	}
	Entry *e = g_new0(Entry, 1);
	e->name = g_strdup(name);
	e->expires = 0;
	g_hash_table_replace(names, k, e);
}

size_t wg_dns_count(void) {
	return names ? g_hash_table_size(names) : 0;
}

/* A name at msg[*pos], with compression; *pos moves past it. */
static bool read_name(const uint8_t *msg, size_t len, size_t *pos, char *out, size_t outlen) {
	size_t p = *pos, o = 0;
	bool jumped = false;
	int hops = 0;
	while (p < len) {
		const uint8_t c = msg[p];
		if (c == 0) {
			if (!jumped) {
				*pos = p + 1;
			}
			if (o == 0 && outlen > 1) {
				out[o++] = '.';
			}
			out[o > 0 && out[o - 1] == '.' && o > 1 ? o - 1 : o] = 0;
			return true;
		}
		if ((c & 0xc0) == 0xc0) {
			if (p + 1 >= len || ++hops > 16) {
				return false;
			}
			if (!jumped) {
				*pos = p + 2;
			}
			jumped = true;
			p = ((c & 0x3f) << 8) | msg[p + 1];
			continue;
		}
		if (c > 63 || p + 1 + c > len || o + c + 1 >= outlen) {
			return false;
		}
		memcpy(out + o, msg + p + 1, c);
		o += c;
		out[o++] = '.';
		p += 1 + c;
	}
	return false;
}

void wg_dns_feed(const uint8_t *msg, size_t len) {
	if (len < 12 || !(msg[2] & 0x80)) { /* not a response */
		return;
	}
	const unsigned qd = (msg[4] << 8) | msg[5], an = (msg[6] << 8) | msg[7];
	if (qd != 1 || an == 0) {
		return;
	}
	size_t pos = 12;
	char qname[256];
	if (!read_name(msg, len, &pos, qname, sizeof(qname)) || pos + 4 > len) {
		return;
	}
	pos += 4; /* QTYPE, QCLASS */
	const gint64 now = g_get_monotonic_time();
	for (unsigned i = 0; i < an && pos < len; i++) {
		char rname[256];
		if (!read_name(msg, len, &pos, rname, sizeof(rname)) || pos + 10 > len) {
			return;
		}
		const unsigned type = (msg[pos] << 8) | msg[pos + 1];
		const uint32_t ttl = ((uint32_t)msg[pos + 4] << 24) | (msg[pos + 5] << 16) |
			(msg[pos + 6] << 8) | msg[pos + 7];
		const unsigned rdlen = (msg[pos + 8] << 8) | msg[pos + 9];
		pos += 10;
		if (pos + rdlen > len) {
			return;
		}
		if ((type == 1 && rdlen == 4) || (type == 28 && rdlen == 16)) {
			Entry *e = g_new0(Entry, 1);
			e->name = g_ascii_strdown(qname, -1);
			const gint64 life = MAX((gint64)ttl * G_USEC_PER_SEC, MIN_TTL);
			e->expires = now + life;
			char *k = key(type == 1 ? AF_INET : AF_INET6, msg + pos);
			if (g_getenv("WG_DEBUG")) {
				g_message("dns: %s -> %s", k, e->name);
			}
			g_hash_table_replace(names, k, e);
		}
		pos += rdlen;
	}
	/* Keep the table from growing without end. */
	if (g_hash_table_size(names) > 20000) {
		GHashTableIter it;
		gpointer k, v;
		g_hash_table_iter_init(&it, names);
		while (g_hash_table_iter_next(&it, &k, &v)) {
			if (((Entry *)v)->expires < now) {
				g_hash_table_iter_remove(&it);
			}
		}
	}
}

const char *wg_dns_name(int family, const uint8_t *addr) {
	if (!names) {
		return NULL;
	}
	char *k = key(family, addr);
	Entry *e = g_hash_table_lookup(names, k);
	g_free(k);
	/* An expired answer still names the address better than nothing. */
	return e ? e->name : NULL;
}
