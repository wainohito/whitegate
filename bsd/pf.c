/* WhiteGate for NextBSD: who may connect from outside, with pf.
 * Not yet: the services' rules are kept (rules.json) but not applied. */
#include "wg.h"
#include "bsd.h"

bool wg_pf_apply(void) {
	return true;
}

void wg_pf_remove(void) {
}
