/* The nftables table whitegated keeps.
 *
 * Log mode: new connections and DNS answers are copied to whitegated
 * (NFLOG); nothing is stopped.
 *
 * Protecting (normal and strict): the first packet of each new connection
 * waits in a queue for whitegated (queue.c). If whitegated isn't there to
 * answer (it crashed and the table stayed: whitegated.service removes it
 * only when stopped cleanly):
 *   - going out, packets pass ("bypass"), so a crashed service never cuts
 *     the computer off (the network and apt keep working);
 *   - coming in, new connections are dropped: the services listening here
 *     are never opened to the network by a crash (fail closed).
 * Always let through, whatever the rules: this computer
 * talking to itself, name lookups (DNS) and getting a network address
 * (DHCP), so the network keeps working; ICMP is never queued (ping, and
 * IPv6's neighbour discovery). A packet refused by whitegated comes round
 * again marked, and is rejected at once (the program hears "refused"
 * rather than waiting). */
#include "wg.h"

#include <string.h>

#define FLUSH \
	"table inet whitegate\n" \
	"delete table inet whitegate\n"

#define LOG_RULES FLUSH \
	"table inet whitegate {\n" \
	"  chain out {\n" \
	"    type filter hook output priority filter; policy accept;\n" \
	"    oifname \"lo\" return\n" \
	"    ct state new meta l4proto { tcp, udp } log group 2201 snaplen 96\n" \
	"  }\n" \
	"  chain in {\n" \
	"    type filter hook input priority filter; policy accept;\n" \
	"    iifname \"lo\" return\n" \
	"    udp sport 53 log group 2203 snaplen 1500\n" \
	"    tcp sport 53 log group 2203 snaplen 1500\n" \
	"    ct state new meta l4proto { tcp, udp } log group 2202 snaplen 96\n" \
	"  }\n" \
	"}\n"

#define PROTECT_RULES FLUSH \
	"table inet whitegate {\n" \
	"  chain out {\n" \
	"    type filter hook output priority filter; policy accept;\n" \
	"    oifname \"lo\" return\n" \
	"    meta mark 0x5747aa02 meta l4proto tcp reject with tcp reset\n" \
	"    meta mark 0x5747aa02 reject with icmpx admin-prohibited\n" \
	"    ct state new meta l4proto { tcp, udp } th dport { 53, 67, 547 } log group 2201 snaplen 96 accept\n" \
	"    ct state new meta l4proto { tcp, udp } queue num 2211 bypass\n" \
	"  }\n" \
	"  chain in {\n" \
	"    type filter hook input priority filter; policy accept;\n" \
	"    iifname \"lo\" return\n" \
	"    udp sport 53 log group 2203 snaplen 1500\n" \
	"    tcp sport 53 log group 2203 snaplen 1500\n" \
	"    meta mark 0x5747aa02 meta l4proto tcp reject with tcp reset\n" \
	"    meta mark 0x5747aa02 reject with icmpx admin-prohibited\n" \
	"    udp dport { 68, 546 } accept\n" \
	"    ct state new meta l4proto { tcp, udp } queue num 2212\n" \
	"  }\n" \
	"}\n"

static bool nft(const char *input) {
	const char *argv[] = { "nft", "-f", "-", NULL };
	GError *err = NULL;
	GSubprocess *p = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_STDIN_PIPE |
		G_SUBPROCESS_FLAGS_STDERR_PIPE, &err);
	if (!p) {
		g_warning("nft: %s", err->message);
		g_error_free(err);
		return false;
	}
	char *errout = NULL;
	const bool ok = g_subprocess_communicate_utf8(p, input, NULL, NULL, &errout, &err) &&
		g_subprocess_get_if_exited(p) && g_subprocess_get_exit_status(p) == 0;
	if (!ok) {
		g_warning("nft: %s", err ? err->message : errout ? errout : "failed");
	}
	g_clear_error(&err);
	g_free(errout);
	g_object_unref(p);
	return ok;
}

bool wg_nft_apply(const char *mode) {
	if (strcmp(mode, "off") == 0) {
		nft(FLUSH); /* nothing at all: not even recorded */
		return true;
	}
	return nft(strcmp(mode, "log") == 0 ? LOG_RULES : PROTECT_RULES);
}

void wg_nft_remove(void) {
	nft(FLUSH);
}
