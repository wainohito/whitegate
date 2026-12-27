/* WhiteGate on RenkuOS: what whitegated has in place of the Linux parts
 * (netfilter, sock_diag, /proc, D-Bus). Included at the end of wg.h. */
#pragma once

#include <OS.h>

#ifdef __cplusplus
extern "C" {
#endif

/* sockets.c: the sockets open now, from the kernel's socket list. */
typedef struct {
	WgTuple t;
	char state[32];  /* TCP: "listen", "syn-sent", "established", ... */
	team_id team;    /* the program that opened it */
} WgSock;
/* listeners: TCP listening and UDP bound but not connected; otherwise
 * TCP connecting or connected and UDP connected. */
GArray *wg_sock_dump(bool listeners);

/* team.cpp: who a team is. */
WgProc *wg_proc_for_team(team_id team);

/* policy.c: the decider of the kernel's connection policy. */
bool wg_policy_start(void);
/* The mode now in force: "off" detaches (nothing is stopped or seen). */
void wg_policy_apply(const char *mode);
/* The rules changed: the kernel forgets the answers it keeps. */
void wg_policy_flush(void);
/* Whether connections can be held: "ok"; "missing" (the kernel has no
 * network/policy module), "busy" (another firewall decides) or "failed". */
const char *wg_policy_state(void);
/* Stopping cleanly: everything is let through, as with no WhiteGate. */
void wg_policy_stop(void);

/* whitegated.c: ends, as on SIGTERM. */
void wg_quit(void);

/* ipc.c */
/* Opens whitegated's port; false if it can't (another one runs). */
bool wg_ipc_init(void);

#ifdef __cplusplus
}
#endif
