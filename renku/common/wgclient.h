/* WhiteGate on RenkuOS: asking whitegated, for its window, Deskbar icon
 * and whitegatectl (the protocol: wgipc.h). Plain C, no GLib. */
#ifndef WG_CLIENT_H
#define WG_CLIENT_H

#include <OS.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
	WG_OK = 0,
	WG_NOT_RUNNING,	/* no whitegated */
	WG_NOT_ALLOWED,	/* a change from a program not WhiteGate's own */
	WG_FAILED		/* refused (*result: the message) or no answer */
};

/* Calls METHOD with ARGS, a JSON array ("[]" or NULL for none). On WG_OK,
 * *result is the answer (JSON, or "" for none); otherwise the error's
 * message, or NULL. Free it with free(). Waits up to TIMEOUT. */
int wg_call(const char *method, const char *args, char **result, bigtime_t timeout);

/* A port of the caller's on which whitegated writes its events
 * (WG_MSG_EVENT, JSON {"signal", "arg"}). agent: this program asks the
 * person (one per desktop session). Delete the port to stop. */
port_id wg_watch(int agent, int *error);

/* Tells whitegated again about EVENTS (from wg_watch): after it started
 * again, it knows no one. */
int wg_register(port_id events, int agent);

/* S as a JSON string, quoted (free() it). */
char *wg_json_quote(const char *s);

#ifdef __cplusplus
}
#endif

#endif
