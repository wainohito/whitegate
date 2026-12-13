/* WhiteGate for NextBSD: from a socket to the program behind it, through
 * sysctl (kern.proc.*). Takes the place of proc.c. */
#include "wg.h"
#include "bsd.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/user.h>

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

char *wg_bsd_exe_of_pid(int pid) {
	int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_PATHNAME, pid };
	char path[4096];
	size_t len = sizeof(path);
	if (sysctl(mib, 4, path, &len, NULL, 0) != 0 || len <= 1) {
		return NULL;
	}
	path[sizeof(path) - 1] = 0;
	return g_strdup(path);
}

/* The arguments, NUL-separated. */
static GPtrArray *args_of(int pid, char **storage) {
	int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_ARGS, pid };
	size_t len = 0;
	GPtrArray *argv = g_ptr_array_new();
	*storage = NULL;
	if (sysctl(mib, 4, NULL, &len, NULL, 0) != 0 || len == 0) {
		return argv;
	}
	char *buf = g_malloc0(len + 1);
	if (sysctl(mib, 4, buf, &len, NULL, 0) != 0) {
		g_free(buf);
		return argv;
	}
	for (size_t i = 0; i < len; i += strlen(buf + i) + 1) {
		g_ptr_array_add(argv, buf + i);
	}
	*storage = buf;
	return argv;
}

static bool proc_info(int pid, struct kinfo_proc *kp) {
	int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_PID, pid };
	size_t len = sizeof(*kp);
	return sysctl(mib, 4, kp, &len, NULL, 0) == 0 && len == sizeof(*kp);
}

/* Programs of the system: those under these folders, run by a system
 * account or started by launchd for the system. */
/* Folders of the system's services, whoever runs them (sshd-session runs
 * as the person who logged in). */
static bool service_path(const char *exe) {
	static const char *const dirs[] = { "/sbin/", "/usr/sbin/", "/usr/libexec/", "/libexec/",
		"/System/Library/Tools/", "/usr/local/sbin/", "/usr/local/libexec/", NULL };
	for (int i = 0; dirs[i]; i++) {
		if (g_str_has_prefix(exe, dirs[i])) {
			return true;
		}
	}
	return false;
}

static bool system_path(const char *exe) {
	static const char *const dirs[] = { "/sbin/", "/usr/sbin/", "/usr/libexec/", "/bin/", "/usr/bin/",
		"/System/Library/CoreServices/", "/System/Library/Tools/", "/System/Library/Libraries/",
		"/usr/local/sbin/", "/usr/local/libexec/", NULL };
	for (int i = 0; dirs[i]; i++) {
		if (g_str_has_prefix(exe, dirs[i])) {
			return true;
		}
	}
	return false;
}

WgProc *wg_proc_for_pid(int pid) {
	struct kinfo_proc kp;
	if (pid <= 0 || !proc_info(pid, &kp)) {
		return NULL;
	}
	WgProc *p = g_new0(WgProc, 1);
	p->pid = pid;
	p->uid = kp.ki_uid;
	p->comm = g_strdup(kp.ki_comm);
	p->exe = wg_bsd_exe_of_pid(pid);
	char *storage = NULL;
	GPtrArray *argv = args_of(pid, &storage);
	if (argv->len) {
		GString *joined = g_string_new(NULL);
		for (guint i = 0; i < argv->len && joined->len < 300; i++) {
			if (i) {
				g_string_append_c(joined, ' ');
			}
			g_string_append(joined, argv->pdata[i]);
		}
		p->cmdline = g_string_free(joined, FALSE);
	}
	if (!p->exe) {
		p->exe = g_strdup(argv->len ? argv->pdata[0] : p->comm);
	}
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
	g_free(storage);
	/* A person's programs are apps; a system account's, a program from a
	 * folder of services, or one started by launchd (parent 1) from a
	 * system folder, the system's. */
	const bool by_launchd = kp.ki_ppid == 1;
	const bool system = p->uid < 1000 || service_path(p->exe) ||
		(by_launchd && system_path(p->exe) && !strstr(p->exe, ".app/"));
	p->kind = g_strdup(system ? "system" : "app");
	wg_appinfo_fill(p);
	/* A GNUstep application is its bundle, whichever program in it runs. */
	char *bundle = wg_bsd_bundle_of(p->exe);
	p->app_id = bundle ? bundle : g_strdup(p->exe);
	return p;
}

WgProc *wg_proc_for_inode(uint32_t inode) {
	const int pid = inode ? wg_bsd_pid_of(inode) : 0;
	WgProc *p = pid ? wg_proc_for_pid(pid) : NULL;
	if (pid && !p) {
		/* Gone since kern.file was read: read it again. */
		wg_bsd_files_refresh_now();
		const int again = wg_bsd_pid_of(inode);
		p = again && again != pid ? wg_proc_for_pid(again) : NULL;
	}
	return p;
}

WgProc *wg_proc_for_socket(uint32_t inode, uid_t uid) {
	return wg_proc_for_inode(inode);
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
