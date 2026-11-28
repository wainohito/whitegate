/* The nftables table whitegated keeps: in log mode it only copies new
 * connections and DNS answers to whitegated (NFLOG); nothing is stopped. */
#include "wg.h"

#include <string.h>

/* NFLOG groups: new outgoing connections, new incoming ones, DNS answers. */
#define RULES \
	"table inet whitegate\n" \
	"delete table inet whitegate\n" \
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

bool wg_nft_apply(void) {
	return nft(RULES);
}

void wg_nft_remove(void) {
	nft("table inet whitegate\ndelete table inet whitegate\n");
}
