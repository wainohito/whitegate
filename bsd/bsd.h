/* WhiteGate for NextBSD: what the BSD parts share. */
#pragma once

#include <errno.h>
#include <stdint.h>

/* The TCP states in Linux's numbering, which the shared code asks for
 * (dbus.c, main.c); sock.c translates the BSD ones. */
#ifndef TCP_ESTABLISHED
#define TCP_ESTABLISHED 1
#define TCP_SYN_SENT 2
#define TCP_LISTEN 10
#endif

/* sock.c: the process holding a socket (by sock.c's id), 0 if none. */
int wg_bsd_pid_of(uint32_t id);
void wg_bsd_files_refresh(void);
void wg_bsd_files_refresh_now(void);

/* flows.c: packets seen on the interfaces (bpf), for DNS answers and the
 * bytes of each connection. */
bool wg_flows_start(void);
void wg_flows_stop(void);

/* pf.c: who may connect from outside. */
void wg_pf_init(const char *state);
bool wg_pf_apply(void);
void wg_pf_remove(void);
char *wg_pf_json(bool admin);
void wg_pf_set_on(bool on);
bool wg_pf_set_rule(const char *app, const char *accept, guint minutes, char **error);

/* appinfo.c: the .app bundle a program is in, or NULL. */
char *wg_bsd_bundle_of(const char *exe);

/* proc.c: the program a process runs (dbus.c asks for its callers). */
char *wg_bsd_exe_of_pid(int pid);
