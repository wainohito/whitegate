/* The site a host name belongs to: news.yahoo.co.jp -> yahoo.co.jp, by the
 * Public Suffix List (so co.jp, github.io and the like count as suffixes).
 * A browser's places are allowed site by site. */
#include "wg.h"

#include <libpsl.h>
#include <string.h>

static const psl_ctx_t *psl;

char *wg_site(const char *host) {
	if (!host || !*host || g_hostname_is_ip_address(host)) {
		return NULL;
	}
	if (!psl) {
		psl = psl_latest(NULL);
		if (!psl) {
			psl = psl_builtin();
		}
	}
	const char *site = psl ? psl_registrable_domain(psl, host) : NULL;
	return g_strdup(site ? site : host);
}

/* The rule a place is decided by: "*.yahoo.co.jp" for a browser, else the
 * host name (or the address, with no name). */
char *wg_place_rule(const WgProc *p, const char *host, const char *ip) {
	if (p->browser && host && *host) {
		char *site = wg_site(host);
		if (site) {
			char *r = g_strdup_printf("*.%s", site);
			g_free(site);
			return r;
		}
	}
	return g_strdup(host && *host ? host : ip);
}
