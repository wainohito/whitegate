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
size_t wg_dns_count(void);

/* sockdiag.c */
typedef struct {
	WgTuple t;
	uint8_t state;
	uint32_t inode;
	uid_t uid;
} WgSock;
bool wg_sock_init(void);
bool wg_sock_lookup(const WgTuple *t, uint32_t *inode, uid_t *uid);
/* Sockets of one family and protocol in the given states (1 << TCP_*). */
GArray *wg_sock_dump(int family, uint8_t proto, uint32_t states);

/* proc.c */
WgProc *wg_proc_for_inode(uint32_t inode);
WgProc *wg_proc_for_socket(uint32_t inode, uid_t uid);
WgProc *wg_proc_for_pid(int pid);
WgProc *wg_proc_unknown(uid_t uid, bool have_uid);
void wg_proc_free(WgProc *p);
void wg_proc_to_json(const WgProc *p, JsonBuilder *b);

/* appinfo.c */
void wg_appinfo_init(void);
void wg_appinfo_fill(WgProc *p);

/* store.c: what was seen, by program, direction and other end. */
void wg_store_init(const char *dir);
void wg_store_add(const WgProc *p, const char *dir, const WgTuple *t, const char *host);
char *wg_store_json(void);
void wg_store_clear(void);
void wg_store_save(void);
guint wg_store_generation(void);

/* nft.c */
bool wg_nft_apply(void);
void wg_nft_remove(void);

/* dbus.c */
void wg_dbus_init(GMainLoop *loop);
void wg_dbus_changed(const char *what);
const char *wg_mode(void);

/* json helpers */
char *wg_json_finish(JsonBuilder *b);
