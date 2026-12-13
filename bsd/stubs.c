/* WhiteGate for NextBSD (Lite): the parts of whitegated that stop
 * connections. The kernel here has no way to hold a connection while a
 * program asks (Linux's NFQUEUE), so nothing is asked and nothing going
 * out is stopped; who may connect from outside is pf.c's. Ad and tracker
 * blocking needs the protection too, so it is not offered. */
#include "wg.h"
#include "bsd.h"

bool wg_queue_start(void) {
	return true;
}

bool wg_queue_answer(guint id, const char *json, char **error) {
	*error = g_strdup("WhiteGate Lite does not ask");
	return false;
}

char *wg_queue_pending_json(void) {
	return g_strdup("[]");
}

/* Only recording: the modes that stop connections are not there. */
bool wg_nft_apply(const char *mode) {
	return wg_pf_apply();
}

void wg_nft_remove(void) {
	wg_pf_remove();
}

void wg_adblock_init(const char *state) {
}

void wg_adblock_save(void) {
}

const char *wg_adblock_match(const char *host) {
	return NULL;
}

void wg_adblock_count(const char *host, const char *list, const char *program) {
}

void wg_adblock_update(bool all) {
}

char *wg_adblock_json(void) {
	return g_strdup("{\"available\":false,\"lists\":[]}");
}

bool wg_adblock_set(const char *json, char **error) {
	*error = g_strdup("WhiteGate Lite does not block ads");
	return false;
}
