/* What to call a program: its desktop file's name and icon, and the Debian
 * package it came in. Both are looked up once per program and kept. */
#include "wg.h"

#include <string.h>

typedef struct {
	char *desktop, *name, *name_ja, *icon;
	bool browser;
} Desktop;

static GHashTable *by_exec;   /* program base name -> Desktop */
static GHashTable *packages;  /* path -> package ("" for none) */
static GHashTable *unit_names; /* unit -> Description */

static void desktop_free(gpointer p) {
	Desktop *d = p;
	g_free(d->desktop);
	g_free(d->name);
	g_free(d->name_ja);
	g_free(d->icon);
	g_free(d);
}

static char *exec_program(const char *exec) {
	int argc = 0;
	char **argv = NULL;
	if (!exec || !g_shell_parse_argv(exec, &argc, &argv, NULL)) {
		return NULL;
	}
	char *prog = NULL;
	for (int i = 0; i < argc; i++) {
		const char *a = argv[i];
		if (strcmp(a, "env") == 0 || strchr(a, '=')) {
			continue;
		}
		prog = g_path_get_basename(a);
		break;
	}
	g_strfreev(argv);
	return prog;
}

static void index_dir(const char *dir) {
	GDir *d = g_dir_open(dir, 0, NULL);
	if (!d) {
		return;
	}
	const char *f;
	while ((f = g_dir_read_name(d))) {
		if (!g_str_has_suffix(f, ".desktop")) {
			continue;
		}
		char *path = g_build_filename(dir, f, NULL);
		GKeyFile *kf = g_key_file_new();
		if (g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL)) {
			char *exec = g_key_file_get_string(kf, "Desktop Entry", "Exec", NULL);
			char *tryexec = g_key_file_get_string(kf, "Desktop Entry", "TryExec", NULL);
			char *prog = tryexec ? g_path_get_basename(tryexec) : exec_program(exec);
			if (prog && *prog && !g_hash_table_contains(by_exec, prog)) {
				Desktop *e = g_new0(Desktop, 1);
				e->desktop = g_strdup(f);
				e->name = g_key_file_get_string(kf, "Desktop Entry", "Name", NULL);
				e->name_ja = g_key_file_get_locale_string(kf, "Desktop Entry", "Name", "ja", NULL);
				if (e->name_ja && e->name && strcmp(e->name_ja, e->name) == 0) {
					g_clear_pointer(&e->name_ja, g_free);
				}
				e->icon = g_key_file_get_string(kf, "Desktop Entry", "Icon", NULL);
				char *cats = g_key_file_get_string(kf, "Desktop Entry", "Categories", NULL);
				e->browser = cats && strstr(cats, "WebBrowser");
				g_free(cats);
				g_hash_table_insert(by_exec, g_strdup(prog), e);
			}
			g_free(prog);
			g_free(exec);
			g_free(tryexec);
		}
		g_key_file_unref(kf);
		g_free(path);
	}
	g_dir_close(d);
}

void wg_appinfo_init(void) {
	by_exec = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, desktop_free);
	packages = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
	unit_names = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
	index_dir("/usr/local/share/applications");
	index_dir("/usr/share/applications");
	index_dir("/var/lib/flatpak/exports/share/applications");
}

/* dpkg -S, once per path. */
static char *package_of(const char *path) {
	const char *known = g_hash_table_lookup(packages, path);
	if (known) {
		return *known ? g_strdup(known) : NULL;
	}
	char *out = NULL;
	int status = 1;
	const char *argv[] = { "dpkg-query", "-S", path, NULL };
	char *pkg = NULL;
	if (g_spawn_sync(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL,
			NULL, NULL, &out, NULL, &status, NULL) && status == 0 && out) {
		char *colon = strstr(out, ": ");
		if (colon) {
			*colon = 0;
			char *comma = strchr(out, ',');
			if (comma) {
				*comma = 0;
			}
			char *arch = strchr(out, ':');
			if (arch) {
				*arch = 0;
			}
			pkg = g_strdup(g_strstrip(out));
		}
	}
	g_free(out);
	g_hash_table_insert(packages, g_strdup(path), g_strdup(pkg ? pkg : ""));
	return pkg;
}

/* systemctl show -p Description, once per unit. */
static char *unit_description(const char *unit) {
	const char *known = g_hash_table_lookup(unit_names, unit);
	if (known) {
		return *known ? g_strdup(known) : NULL;
	}
	char *out = NULL;
	int status = 1;
	const char *argv[] = { "systemctl", "show", "-p", "Description", "--value", unit, NULL };
	char *desc = NULL;
	if (g_spawn_sync(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL,
			NULL, NULL, &out, NULL, &status, NULL) && status == 0 && out) {
		g_strstrip(out);
		if (*out) {
			desc = g_strdup(out);
		}
	}
	g_free(out);
	g_hash_table_insert(unit_names, g_strdup(unit), g_strdup(desc ? desc : ""));
	return desc;
}

void wg_appinfo_fill(WgProc *p) {
	char *base = p->exe ? g_path_get_basename(p->exe) : NULL;
	const Desktop *d = base ? g_hash_table_lookup(by_exec, base) : NULL;
	if (!d && p->comm) {
		d = g_hash_table_lookup(by_exec, p->comm);
	}
	if (d) {
		p->desktop = g_strdup(d->desktop);
		p->name = g_strdup(d->name);
		p->name_ja = g_strdup(d->name_ja);
		p->icon = g_strdup(d->icon);
		p->browser = d->browser;
	} else if (p->unit) {
		p->name = unit_description(p->unit);
	}
	if (!p->name) {
		p->name = g_strdup(base ? base : p->comm ? p->comm : "?");
	}
	if (p->exe && p->exe[0] == '/') {
		p->package = package_of(p->exe);
	}
	g_free(base);
}
