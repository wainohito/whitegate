#include "wg.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>

char *wg_addr_str(int family, const uint8_t *addr) {
	char buf[INET6_ADDRSTRLEN];
	if (!inet_ntop(family, addr, buf, sizeof(buf))) {
		return g_strdup("?");
	}
	return g_strdup(buf);
}

bool wg_addr_is_loopback(int family, const uint8_t *a) {
	if (family == AF_INET) {
		return a[0] == 127;
	}
	static const uint8_t one[16] = { [15] = 1 };
	if (memcmp(a, one, 16) == 0) {
		return true;
	}
	/* ::ffff:127.x.x.x */
	static const uint8_t mapped[12] = { [10] = 0xff, [11] = 0xff };
	return memcmp(a, mapped, 12) == 0 && a[12] == 127;
}

bool wg_addr_is_any(int family, const uint8_t *a) {
	static const uint8_t zero[16];
	return memcmp(a, zero, family == AF_INET ? 4 : 16) == 0;
}

/* Private, link-local and multicast addresses: the local network. */
bool wg_addr_is_lan(int family, const uint8_t *a) {
	if (family == AF_INET) {
		return a[0] == 10 || (a[0] == 172 && (a[1] & 0xf0) == 16) ||
			(a[0] == 192 && a[1] == 168) || (a[0] == 169 && a[1] == 254) ||
			(a[0] >= 224 && a[0] <= 239) || (a[0] == 100 && (a[1] & 0xc0) == 64) ||
			a[0] == 127 || (a[0] == 255 && a[1] == 255 && a[2] == 255 && a[3] == 255);
	}
	return (a[0] & 0xfe) == 0xfc ||                 /* fc00::/7 */
		(a[0] == 0xfe && (a[1] & 0xc0) == 0x80) ||  /* fe80::/10 */
		a[0] == 0xff || wg_addr_is_loopback(family, a);
}

const char *wg_proto_name(uint8_t proto) {
	return proto == IPPROTO_TCP ? "tcp" : proto == IPPROTO_UDP ? "udp" : "?";
}

char *wg_json_finish(JsonBuilder *b) {
	JsonGenerator *g = json_generator_new();
	JsonNode *root = json_builder_get_root(b);
	json_generator_set_root(g, root);
	char *s = json_generator_to_data(g, NULL);
	json_node_unref(root);
	g_object_unref(g);
	g_object_unref(b);
	return s;
}
