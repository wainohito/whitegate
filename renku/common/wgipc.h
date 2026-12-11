/* WhiteGate on RenkuOS: how programs talk to whitegated, over ports.
 *
 * A request is a message on the daemon's port (found by name):
 *   code WG_MSG_REQUEST, body: JSON {"method": NAME, "args": [...],
 *   "reply": PORT}
 * with the methods of the Debian version's D-Bus interface (GetStatus,
 * SetMode, Answer, ...; docs in daemon/dbus.c) and their arguments in
 * order. The answer comes on PORT, which the asking team must own:
 *   WG_MSG_PART   a piece of a long answer (more follow);
 *   WG_MSG_REPLY  the (last piece of the) answer: JSON, or empty;
 *   WG_MSG_ERROR  {"error": "NotAllowed" | "Invalid" | "Unknown",
 *                  "message": TEXT}.
 *
 * Events: "Watch" (any window) or "RegisterAgent" (the one that asks the
 * person, in the desktop session) with args [PORT] make the daemon write
 *   WG_MSG_EVENT  {"signal": "Changed" | "Ask" | "AskDone", "arg": ...}
 * to PORT until it is deleted (its team quits). While an agent's port
 * lives, someone can be asked.
 */
#ifndef WG_IPC_H
#define WG_IPC_H

#define WG_DAEMON_PORT_NAME	"WhiteGate daemon"

#define WG_MSG_REQUEST		0x77675271	/* 'wgRq' */
#define WG_MSG_PART			0x77675074	/* 'wgPt' */
#define WG_MSG_REPLY		0x77674f4b	/* 'wgOK' */
#define WG_MSG_ERROR		0x77674572	/* 'wgEr' */
#define WG_MSG_EVENT		0x77674576	/* 'wgEv' */

/* The largest message written: answers are cut into pieces of this. */
#define WG_MSG_CHUNK		(64 * 1024)

#endif
