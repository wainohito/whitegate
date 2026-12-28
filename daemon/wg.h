/* WhiteGate: shared declarations of whitegated. */
#pragma once

#include <glib.h>
#include <json-glib/json-glib.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>

/* A connection as the kernel sees it: local and remote end, host byte order
 * ports, addresses as 4 or 16 bytes. */
typedef struct {
	int family;    /* AF_INET or AF_INET6 */
	uint8_t proto; /* IPPROTO_TCP or IPPROTO_UDP */
	uint8_t local[16], remote[16];
	uint16_t lport, rport;
} WgTuple;

/* Who a socket belongs to, as far as /proc tells. */
typedef struct {
	int pid;
	uid_t uid;
	char *exe;      /* the program (for a script, the script) */
	char *comm;
	char *cmdline;  /* arguments joined with spaces, shortened */
	char *unit;     /* systemd unit (NetworkManager.service), or NULL */
	char *kind;     /* "app", "system" or "unknown" */
	char *app_id;   /* what records are grouped by: the unit, or the program */
	char *desktop;  /* desktop file ID of the program, or NULL */
	char *name;     /* its Name=, or the program's base name */
	char *name_ja;  /* its Name[ja]=, or NULL */
	char *icon;
	char *package;  /* the Debian package of the program, or NULL */
	bool browser;   /* a web browser (its desktop file says WebBrowser) */
} WgProc;

/* addr.c */
char *wg_addr_str(int family, const uint8_t *addr);
bool wg_addr_is_loopback(int family, const uint8_t *addr);
bool wg_addr_is_lan(int family, const uint8_t *addr);
bool wg_addr_is_any(int family, const uint8_t *addr);
const char *wg_proto_name(uint8_t proto);

/* dns.c: IP address -> the name that was asked for, from DNS answers seen. */
void wg_dns_init(void);
void wg_dns_feed(const uint8_t *msg, size_t len);
const char *wg_dns_name(int family, const uint8_t *addr);
void wg_dns_remember(int family, const char *ip, const char *name);
size_t wg_dns_count(void);

#ifndef __HAIKU__
/* sockdiag.c */
typedef struct {
	WgTuple t;
	uint8_t state;
	uint32_t inode;
	uid_t uid;
} WgSock;
bool wg_sock_init(void);
bool wg_sock_lookup(const WgTuple *t, uint32_t *inode, uid_t *uid);
bool wg_sock_find(const WgTuple *t, uint32_t *inode, uid_t *uid);
/* Sockets of one family and protocol in the given states (1 << TCP_*). */
GArray *wg_sock_dump(int family, uint8_t proto, uint32_t states);

/* proc.c */
WgProc *wg_proc_for_inode(uint32_t inode);
WgProc *wg_proc_for_socket(uint32_t inode, uid_t uid);
WgProc *wg_proc_for_pid(int pid);
#endif

/* proc.c (RenkuOS: team.cpp) */
WgProc *wg_proc_unknown(uid_t uid, bool have_uid);
void wg_proc_free(WgProc *p);
WgProc *wg_proc_copy(const WgProc *p);
void wg_proc_to_json(const WgProc *p, JsonBuilder *b);

#ifndef __HAIKU__
/* appinfo.c */
void wg_appinfo_init(const char *state); /* NULL: nothing kept on disk */
void wg_appinfo_fill(WgProc *p);
void wg_appinfo_save(void);
#endif

/* store.c: what was seen, by program, direction and other end. */
void wg_store_init(const char *dir);
/* blocked: refused (counted apart from the times it went through). */
void wg_store_add(const WgProc *p, const char *dir, const WgTuple *t, const char *host, bool blocked);
char *wg_store_json(void);
void wg_store_clear(void);
void wg_store_save(void);
guint wg_store_generation(void);

/* traffic.c: how much each program sent and received, and to where, over
 * time (traffic.sqlite). */
typedef struct {
	const char *proto;     /* "tcp" or "udp" */
	const char *dir;       /* "out" or "in" */
	const char *remote;    /* what rows are grouped by: the name, else the address */
	int port;              /* the other end's port; for "in", the port here */
	const char *ip;
	const char *host;
	const char *host_from; /* "dns" */
	const char *place;     /* "local", "lan" or "internet" */
} WgTarget;
bool wg_traffic_init(const char *path);
void wg_traffic_add(gint64 t, const WgProc *p, const WgTarget *g, gint64 rx, gint64 tx, bool new_flow);
bool wg_traffic_flush(void);
void wg_traffic_clear(void);
void wg_traffic_usage(gint64 t, double cpu, gint64 memory, gint64 flows);
bool wg_traffic_ready(void);
void wg_traffic_close(void);
/* args: a JSON object (see dbus.c); admin: may see every user's programs,
 * else only uid's. NULL with *error set when args are wrong. */
char *wg_traffic_totals(const char *args, uid_t uid, bool admin, char **error);
char *wg_traffic_series(const char *args, uid_t uid, bool admin, char **error);
gint64 wg_traffic_day_start(gint64 t);

/* conntrack.c: the bytes of each connection, from the kernel's connection
 * tracking, counted to the program that opened it. */
bool wg_ct_start(void);
void wg_ct_stop(void);
void wg_ct_note(const WgProc *p, const char *dir, const WgTuple *t, const char *host);
/* whitegated's own load over the last minute (for GetStatus). */
void wg_ct_usage_json(JsonBuilder *b);

#ifndef __HAIKU__
/* nft.c: the table for a mode ("log", "normal", "hard"). */
bool wg_nft_apply(const char *mode);
void wg_nft_remove(void);

/* attrib.c */
bool wg_parse_packet(const uint8_t *p, int len, WgTuple *t, const uint8_t **l4, int *l4len,
	const uint8_t **src, const uint8_t **dst);
void wg_tuple_fill(WgTuple *t, const uint8_t *src, const uint8_t *dst, const uint8_t *l4, bool out);
bool wg_tcp_syn_only(const WgTuple *t, const uint8_t *l4, int l4len);
/* The program behind a connection, or a stand-in: never NULL. */
WgProc *wg_attribute(const WgTuple *t, bool out);
#endif

/* rules.c */
typedef enum { WG_ALLOW, WG_REJECT, WG_ASK } WgVerdict;
void wg_rules_init(const char *dir);
void wg_rules_save(void);
const char *wg_rules_mode(void);
bool wg_rules_valid_mode(const char *mode);
void wg_rules_set_mode(const char *mode);
char *wg_rules_json(void);
JsonObject *wg_rules_app(const char *app, bool create);
JsonObject *wg_rules_service(const char *service, bool create);
void wg_rules_set_host(const char *app, const char *host, const char *verdict);
void wg_rules_set_peer(const char *service, const char *ip, gint64 expires);
void wg_rules_forget(const char *app);
JsonObject *wg_rules_find_app(const WgProc *p);
const char *wg_rules_last_mode(void);
void wg_rules_set_agents(guint n);
guint wg_rules_agents(void);
void wg_rules_pause(guint seconds);
gint64 wg_rules_paused_until(void);
void wg_rules_allow_for(const char *name, guint seconds);
char *wg_rules_temporary_json(void);
bool wg_rules_resting(void);
WgVerdict wg_decide_out(const WgProc *p, const WgTuple *t, const char *host);
WgVerdict wg_decide_in(const WgProc *service, const WgTuple *t);

/* site.c */
char *wg_site(const char *host);
char *wg_place_rule(const WgProc *p, const char *host, const char *ip);

/* adblock.c */
void wg_adblock_init(const char *state);
void wg_adblock_save(void);
const char *wg_adblock_match(const char *host);
void wg_adblock_count(const char *host, const char *list, const char *program);
void wg_adblock_update(bool all);
char *wg_adblock_json(void);
bool wg_adblock_set(const char *json, char **error);

/* queue.c (RenkuOS: policy.c) */
#ifndef __HAIKU__
#define WG_QUEUE_OUT 2211
#define WG_QUEUE_IN 2212
#define WG_MARK_REJECT 0x5747aa02
bool wg_queue_start(void);
#endif
bool wg_queue_answer(guint id, const char *json, char **error);
char *wg_queue_pending_json(void);

/* dbus.c (RenkuOS: ipc.c, over ports; the names are kept for the shared
 * files) */
#ifndef __HAIKU__
void wg_dbus_init(GMainLoop *loop);
#endif
void wg_dbus_changed(const char *what);
void wg_dbus_ask(const char *json);
void wg_dbus_ask_done(guint id);
const char *wg_mode(void);

/* json helpers */
char *wg_json_finish(JsonBuilder *b);

#ifdef __HAIKU__
#include "../renku/daemon/haiku.h"
#endif
