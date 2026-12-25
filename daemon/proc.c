/* From a socket to the program behind it, through /proc. */
#include "wg.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static GHashTable *inode_pid; /* inode -> pid */
static gint64 last_scan;

static void scan(void) {
	const gint64 now = g_get_monotonic_time();
	if (inode_pid && now - last_scan < 20 * 1000) {
		return; /* at most fifty full scans a second */
	}
	last_scan = now;
	if (!inode_pid) {
		inode_pid = g_hash_table_new(g_direct_hash, g_direct_equal);
	}
	g_hash_table_remove_all(inode_pid);
	DIR *proc = opendir("/proc");
	if (!proc) {
		return;
	}
	struct dirent *d;
	while ((d = readdir(proc))) {
		if (!isdigit((unsigned char)d->d_name[0])) {
			continue;
		}
		char path[300];
		snprintf(path, sizeof(path), "/proc/%s/fd", d->d_name);
		DIR *fds = opendir(path);
		if (!fds) {
			continue;
		}
		const int pid = atoi(d->d_name);
		struct dirent *f;
		while ((f = readdir(fds))) {
			char link[600], target[64];
			snprintf(link, sizeof(link), "%s/%s", path, f->d_name);
			const ssize_t n = readlink(link, target, sizeof(target) - 1);
			if (n > 9 && strncmp(target, "socket:[", 8) == 0) {
				target[n] = 0;
				const unsigned long inode = strtoul(target + 8, NULL, 10);
				if (inode) {
					g_hash_table_insert(inode_pid, GUINT_TO_POINTER(inode), GINT_TO_POINTER(pid));
				}
			}
		}
		closedir(fds);
	}
	closedir(proc);
}

/* The processes of one account only, searched directly: when a full scan
 * was made a moment ago and missed a socket opened since. */
static int search_uid(uint32_t inode, uid_t uid) {
	DIR *proc = opendir("/proc");
	if (!proc) {
		return 0;
	}
	char want[32];
	snprintf(want, sizeof(want), "socket:[%u]", inode);
	int found = 0;
	struct dirent *d;
	while (!found && (d = readdir(proc))) {
		if (!isdigit((unsigned char)d->d_name[0])) {
			continue;
		}
		char path[300];
		struct stat st;
		snprintf(path, sizeof(path), "/proc/%s", d->d_name);
		if (stat(path, &st) != 0 || st.st_uid != uid) {
			continue;
		}
		snprintf(path, sizeof(path), "/proc/%s/fd", d->d_name);
		DIR *fds = opendir(path);
		if (!fds) {
			continue;
		}
		struct dirent *f;
		while ((f = readdir(fds))) {
			char link[600], target[64];
			snprintf(link, sizeof(link), "%s/%s", path, f->d_name);
			const ssize_t n = readlink(link, target, sizeof(target) - 1);
			if (n > 0) {
				target[n] = 0;
				if (strcmp(target, want) == 0) {
					found = atoi(d->d_name);
					break;
				}
			}
		}
		closedir(fds);
	}
	closedir(proc);
	return found;
}

/* The programs that opened the last sockets looked up: most new
 * connections come from the same few (a browser, a mail program), and
 * their sockets are looked for there before all of /proc is read again
 * (some 1500 links on a desktop, for each new connection). */
#define RECENT 8
static int recent[RECENT];

static void remember(int pid) {
	int i = 0;
	while (i < RECENT - 1 && recent[i] != pid) {
		i++;
	}
	memmove(recent + 1, recent, i * sizeof(int));
	recent[0] = pid;
}

static bool owns(int pid, const char *want) {
	char path[64];
	snprintf(path, sizeof(path), "/proc/%d/fd", pid);
	DIR *fds = opendir(path);
	if (!fds) {
		return false;
	}
	bool found = false;
	struct dirent *f;
	while (!found && (f = readdir(fds))) {
		if (f->d_name[0] == '.') {
			continue;
		}
		char link[400], target[64];
		snprintf(link, sizeof(link), "%s/%s", path, f->d_name);
		const ssize_t n = readlink(link, target, sizeof(target) - 1);
		if (n > 0) {
			target[n] = 0;
			found = strcmp(target, want) == 0;
		}
	}
	closedir(fds);
	return found;
}

static int search_recent(uint32_t inode) {
	char want[32];
	snprintf(want, sizeof(want), "socket:[%u]", inode);
	for (int i = 0; i < RECENT && recent[i]; i++) {
		if (owns(recent[i], want)) {
			return recent[i];
		}
	}
	return 0;
}

static int pid_of(uint32_t inode) {
	if (inode_pid) {
		gpointer v;
		if (g_hash_table_lookup_extended(inode_pid, GUINT_TO_POINTER(inode), NULL, &v)) {
			return GPOINTER_TO_INT(v);
		}
	}
	int pid = search_recent(inode);
	if (pid) {
		remember(pid);
		if (inode_pid) {
			g_hash_table_insert(inode_pid, GUINT_TO_POINTER(inode), GINT_TO_POINTER(pid));
		}
		return pid;
	}
	scan();
	gpointer v;
	if (g_hash_table_lookup_extended(inode_pid, GUINT_TO_POINTER(inode), NULL, &v)) {
		remember(GPOINTER_TO_INT(v));
		return GPOINTER_TO_INT(v);
	}
	return 0;
}

static char *read_file(const char *path, gsize *len) {
	char *s = NULL;
	if (!g_file_get_contents(path, &s, len, NULL)) {
		return NULL;
	}
	return s;
}

/* Interpreters: the script they run names the program better. */
static bool interpreter(const char *base) {
	static const char *const names[] = { "python", "perl", "ruby", "node", "bash", "sh", "dash",
		"zsh", "lua", "php", "tclsh", "wish", NULL };
	for (int i = 0; names[i]; i++) {
		const size_t n = strlen(names[i]);
		if (strncmp(base, names[i], n) == 0 && (base[n] == 0 || isdigit((unsigned char)base[n]) || base[n] == '.')) {
			return true;
		}
	}
	return false;
}

WgProc *wg_proc_unknown(uid_t uid, bool have_uid) {
	WgProc *p = g_new0(WgProc, 1);
	p->uid = have_uid ? uid : (uid_t)-1;
	p->kind = g_strdup(have_uid && uid < 1000 ? "system" : "unknown");
	p->app_id = g_strdup(have_uid && uid == 0 ? "(system)" : "(unknown)");
	p->name = g_strdup(p->app_id);
	return p;
}

WgProc *wg_proc_for_pid(int pid) {
	char path[64];
	snprintf(path, sizeof(path), "/proc/%d/exe", pid);
	char exe[4096];
	const ssize_t n = readlink(path, exe, sizeof(exe) - 1);
	if (n <= 0) {
		return NULL;
	}
	exe[n] = 0;
	char *deleted = strstr(exe, " (deleted)");
	if (deleted) {
		*deleted = 0; /* upgraded while running */
	}
	WgProc *p = g_new0(WgProc, 1);
	p->pid = pid;
	p->exe = g_strdup(exe);

	snprintf(path, sizeof(path), "/proc/%d/comm", pid);
	p->comm = read_file(path, NULL);
	if (p->comm) {
		g_strstrip(p->comm);
	}
	gsize len = 0;
	snprintf(path, sizeof(path), "/proc/%d/cmdline", pid);
	char *cmd = read_file(path, &len);
	GPtrArray *argv = g_ptr_array_new();
	if (cmd) {
		for (gsize i = 0; i < len; i += strlen(cmd + i) + 1) {
			g_ptr_array_add(argv, cmd + i);
		}
		GString *joined = g_string_new(NULL);
		for (guint i = 0; i < argv->len && joined->len < 300; i++) {
			if (i) {
				g_string_append_c(joined, ' ');
			}
			g_string_append(joined, argv->pdata[i]);
		}
		p->cmdline = g_string_free(joined, FALSE);
	}
	/* A script: its path, if it is one. */
	char *base = g_path_get_basename(p->exe);
	if (interpreter(base)) {
		for (guint i = 1; i < argv->len; i++) {
			const char *a = argv->pdata[i];
			if (a[0] == '-') {
				if (strcmp(a, "-c") == 0 || strcmp(a, "-m") == 0) {
					break;
				}
				continue;
			}
			if (strchr(a, '/') && g_file_test(a, G_FILE_TEST_IS_REGULAR)) {
				g_free(p->exe);
				p->exe = g_strdup(a);
			}
			break;
		}
	}
	g_free(base);
	g_ptr_array_free(argv, TRUE);
	g_free(cmd);

	struct stat st;
	snprintf(path, sizeof(path), "/proc/%d", pid);
	p->uid = stat(path, &st) == 0 ? st.st_uid : (uid_t)-1;

	/* The systemd unit, if a service: system.slice/NAME.service. */
	snprintf(path, sizeof(path), "/proc/%d/cgroup", pid);
	char *cg = read_file(path, NULL);
	bool user_app = false;
	if (cg) {
		char *s = strstr(cg, "0::/");
		if (s) {
			s += 3;
			char *end = strchr(s, '\n');
			if (end) {
				*end = 0;
			}
			if (g_str_has_prefix(s, "/system.slice/")) {
				char *unit = g_strdup(s + strlen("/system.slice/"));
				char *slash = strchr(unit, '/');
				if (slash) {
					*slash = 0;
				}
				p->unit = unit;
			} else if (strstr(s, "/user.slice/")) {
				user_app = true;
			}
		}
		g_free(cg);
	}
	(void)user_app;
	/* A service, or a program of a system account (apt's downloads run as
	 * _apt): the system's. A person's programs are apps. */
	const bool system = p->unit || p->uid < 1000;
	p->kind = g_strdup(system ? "system" : "app");
	wg_appinfo_fill(p);
	if (p->unit) {
		p->app_id = g_strdup(p->unit);
	} else if (system && p->package && !p->desktop) {
		/* apt's http, https and gpgv methods are all apt. */
		p->app_id = g_strdup_printf("package:%s", p->package);
		g_free(p->name);
		p->name = g_strdup(p->package);
	} else {
		p->app_id = g_strdup(p->exe);
	}
	return p;
}

WgProc *wg_proc_for_inode(uint32_t inode) {
	const int pid = inode ? pid_of(inode) : 0;
	return pid ? wg_proc_for_pid(pid) : NULL;
}

WgProc *wg_proc_for_socket(uint32_t inode, uid_t uid) {
	WgProc *p = wg_proc_for_inode(inode);
	if (!p && inode) {
		const int pid = search_uid(inode, uid);
		p = pid ? wg_proc_for_pid(pid) : NULL;
	}
	return p;
}

WgProc *wg_proc_copy(const WgProc *p) {
	WgProc *c = g_new0(WgProc, 1);
	*c = *p;
	c->exe = g_strdup(p->exe);
	c->comm = g_strdup(p->comm);
	c->cmdline = g_strdup(p->cmdline);
	c->unit = g_strdup(p->unit);
	c->kind = g_strdup(p->kind);
	c->app_id = g_strdup(p->app_id);
	c->desktop = g_strdup(p->desktop);
	c->name = g_strdup(p->name);
	c->name_ja = g_strdup(p->name_ja);
	c->icon = g_strdup(p->icon);
	c->package = g_strdup(p->package);
	return c;
}

void wg_proc_free(WgProc *p) {
	if (!p) {
		return;
	}
	g_free(p->exe);
	g_free(p->comm);
	g_free(p->cmdline);
	g_free(p->unit);
	g_free(p->kind);
	g_free(p->app_id);
	g_free(p->desktop);
	g_free(p->name);
	g_free(p->name_ja);
	g_free(p->icon);
	g_free(p->package);
	g_free(p);
}

static void member(JsonBuilder *b, const char *k, const char *v) {
	if (v) {
		json_builder_set_member_name(b, k);
		json_builder_add_string_value(b, v);
	}
}

void wg_proc_to_json(const WgProc *p, JsonBuilder *b) {
	member(b, "app", p->app_id);
	member(b, "kind", p->kind);
	member(b, "name", p->name);
	member(b, "name_ja", p->name_ja);
	member(b, "desktop", p->desktop);
	member(b, "icon", p->icon);
	member(b, "exe", p->exe);
	member(b, "unit", p->unit);
	member(b, "package", p->package);
	member(b, "cmdline", p->cmdline);
	if (p->browser) {
		json_builder_set_member_name(b, "browser");
		json_builder_add_boolean_value(b, TRUE);
	}
	if (p->uid != (uid_t)-1) {
		json_builder_set_member_name(b, "uid");
		json_builder_add_int_value(b, p->uid);
	}
	if (p->pid) {
		json_builder_set_member_name(b, "pid");
		json_builder_add_int_value(b, p->pid);
	}
}
