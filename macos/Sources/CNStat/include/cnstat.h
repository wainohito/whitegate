/* WhiteGate: every TCP and UDP flow of the system, from the private
 * NetworkStatistics framework (what nettop and Activity Monitor use).
 * Run as root to see the flows of every user. */
#pragma once

#include <stdint.h>
#include <sys/socket.h>

enum {
	WG_NSTAT_DESCRIBED = 1, /* a new flow, or news of one: sent again as it changes */
	WG_NSTAT_REMOVED = 2,   /* the flow is gone */
};

typedef struct {
	uint64_t source; /* the same for one flow while it lives */
	int event;
	int pid;
	int epid;        /* the process it works for, if another (0 otherwise) */
	char name[64];   /* the process's short name */
	char proto[8];   /* "tcp" or "udp" */
	char state[24];  /* TCP: Listen, SynSent, Established, Closed…; UDP: "" */
	int has_local, has_remote;
	struct sockaddr_storage local, remote;
	uint64_t rx, tx; /* bytes so far */
} wg_nstat_flow;

typedef void (*wg_nstat_callback)(const wg_nstat_flow *flow, void *ctx);

/* Starts watching; the callback runs on a private serial queue. Returns 0,
 * or -1 with a reason in err. */
int wg_nstat_start(wg_nstat_callback callback, void *ctx, char *err, int errlen);

/* Asks every live flow for a fresh description (counters, state). */
void wg_nstat_refresh(void);
