/* What to call a program: its desktop file's name and icon, and the Debian
 * package it came in. Both are looked up once per program and kept.
 *
 * The package and a service's description are also kept on disk
 * (appinfo.json in the state directory): "dpkg-query -S" reads every
 * package's file list, seconds on a slow disk, and the first connections
 * after boot would otherwise pay for it again each time. A package is
 * taken from there only while the program file has the same time and size.
 *
 * So are the desktop files' names (about 0.13 s to read them all on a
 * VAIO P at each start): read again only when one of their directories
 * changed (time of the directory: a file added, removed, or replaced as
 * dpkg does). */
#include "wg.h"

#include <string.h>
#include <sys/stat.h>

typedef struct {
	char *desktop, *name, *name_ja, *icon;
	bool browser;
} Desktop;

typedef struct {
	char *package; /* "" for none */
	gint64 mtime, size; /* of the program file when looked up; -1 if missing */
	bool keep; /* a real answer of dpkg-query: kept on disk too */
} Package;

static GHashTable *by_exec;   /* program base name -> Desktop */
static GHashTable *packages;  /* path -> Package */
static GHashTable *unit_names; /* unit -> Description */
static char *cache_path;
static bool cache_dirty;
static const char *const DESKTOP_DIRS[] = {
	"/usr/local/share/applications",
	"/usr/share/applications",
	"/var/lib/flatpak/exports/share/applications",
};
static gint64 dir_stamps[G_N_ELEMENTS(DESKTOP_DIRS)]; /* time of each, -1 if missing */
static bool desktops_cached; /* by_exec came from appinfo.json, still right */

static void package_free(gpointer p) {
	Package *k = p;
	g_free(k->package);
	g_free(k);
}

static void file_stamp(const char *path, gint64 *mtime, gint64 *size) {
	struct stat st;
	if (stat(path, &st) == 0) {
		*mtime = (gint64)st.st_mtime;
		*size = (gint64)st.st_size;
	} else {
		*mtime = *size = -1;
	}
}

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

static void cache_load(void) {
	JsonParser *parser = json_parser_new();
	if (!json_parser_load_from_file(parser, cache_path, NULL)) {
		g_object_unref(parser);
		return;
	}
	JsonNode *root = json_parser_get_root(parser);
	JsonObject *o = root && JSON_NODE_HOLDS_OBJECT(root) ? json_node_get_object(root) : NULL;
	JsonObject *pk = o && json_object_has_member(o, "packages") ?
		json_object_get_object_member(o, "packages") : NULL;
	GList *names = pk ? json_object_get_members(pk) : NULL;
	for (GList *l = names; l; l = l->next) {
		JsonObject *e = json_object_get_object_member(pk, l->data);
		const char *name = e ? json_object_get_string_member_with_default(e, "package", NULL) : NULL;
		if (!name) {
			continue;
		}
		Package *k = g_new0(Package, 1);
		k->package = g_strdup(name);
		k->mtime = json_object_get_int_member_with_default(e, "mtime", -2);
		k->size = json_object_get_int_member_with_default(e, "size", -2);
		k->keep = true;
		g_hash_table_replace(packages, g_strdup(l->data), k);
	}
	g_list_free(names);
	JsonObject *un = o && json_object_has_member(o, "units") ?
		json_object_get_object_member(o, "units") : NULL;
	names = un ? json_object_get_members(un) : NULL;
	for (GList *l = names; l; l = l->next) {
		const char *desc = json_object_get_string_member_with_default(un, l->data, NULL);
		if (desc && *desc) {
			g_hash_table_replace(unit_names, g_strdup(l->data), g_strdup(desc));
		}
	}
	g_list_free(names);
	/* The desktop files' names, if none of their directories changed */
	JsonObject *dk = o && json_object_has_member(o, "desktops") ?
		json_object_get_object_member(o, "desktops") : NULL;
	JsonArray *st = dk && json_object_has_member(dk, "dirs") ?
		json_object_get_array_member(dk, "dirs") : NULL;
	JsonObject *pr = dk && json_object_has_member(dk, "programs") ?
		json_object_get_object_member(dk, "programs") : NULL;
	bool same = st && pr && json_array_get_length(st) == G_N_ELEMENTS(DESKTOP_DIRS);
	for (guint i = 0; same && i < G_N_ELEMENTS(DESKTOP_DIRS); i++) {
		same = json_array_get_int_element(st, i) == dir_stamps[i];
	}
	names = same ? json_object_get_members(pr) : NULL;
	for (GList *l = names; l; l = l->next) {
		JsonObject *e = json_object_get_object_member(pr, l->data);
		if (!e) {
			continue;
		}
		Desktop *d = g_new0(Desktop, 1);
		d->desktop = g_strdup(json_object_get_string_member_with_default(e, "desktop", NULL));
		d->name = g_strdup(json_object_get_string_member_with_default(e, "name", NULL));
		d->name_ja = g_strdup(json_object_get_string_member_with_default(e, "name_ja", NULL));
		d->icon = g_strdup(json_object_get_string_member_with_default(e, "icon", NULL));
		d->browser = json_object_get_boolean_member_with_default(e, "browser", FALSE);
		g_hash_table_replace(by_exec, g_strdup(l->data), d);
	}
	g_list_free(names);
	desktops_cached = same;
	g_object_unref(parser);
}

static void add_opt_str(JsonBuilder *b, const char *k, const char *v) {
	if (v) {
		json_builder_set_member_name(b, k);
		json_builder_add_string_value(b, v);
	}
}

void wg_appinfo_init(const char *state) {
	by_exec = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, desktop_free);
	packages = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, package_free);
	unit_names = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
	g_free(cache_path);
	cache_path = state ? g_build_filename(state, "appinfo.json", NULL) : NULL;
	cache_dirty = false;
	desktops_cached = false;
	for (guint i = 0; i < G_N_ELEMENTS(DESKTOP_DIRS); i++) {
		gint64 size;
		file_stamp(DESKTOP_DIRS[i], &dir_stamps[i], &size);
	}
	if (cache_path) {
		cache_load();
	}
	if (!desktops_cached) {
		for (guint i = 0; i < G_N_ELEMENTS(DESKTOP_DIRS); i++) {
			index_dir(DESKTOP_DIRS[i]);
		}
		cache_dirty = true; /* saved with the new names */
	}
}

void wg_appinfo_save(void) {
	if (!cache_path || !cache_dirty) {
		return;
	}
	JsonBuilder *b = json_builder_new();
	json_builder_begin_object(b);
	json_builder_set_member_name(b, "packages");
	json_builder_begin_object(b);
	GHashTableIter it;
	gpointer key, value;
	g_hash_table_iter_init(&it, packages);
	while (g_hash_table_iter_next(&it, &key, &value)) {
		const Package *k = value;
		if (!k->keep) {
			continue;
		}
		json_builder_set_member_name(b, key);
		json_builder_begin_object(b);
		json_builder_set_member_name(b, "package");
		json_builder_add_string_value(b, k->package);
		json_builder_set_member_name(b, "mtime");
		json_builder_add_int_value(b, k->mtime);
		json_builder_set_member_name(b, "size");
		json_builder_add_int_value(b, k->size);
		json_builder_end_object(b);
	}
	json_builder_end_object(b);
	json_builder_set_member_name(b, "units");
	json_builder_begin_object(b);
	g_hash_table_iter_init(&it, unit_names);
	while (g_hash_table_iter_next(&it, &key, &value)) {
		if (*(const char *)value) {
			json_builder_set_member_name(b, key);
			json_builder_add_string_value(b, value);
		}
	}
	json_builder_end_object(b);
	json_builder_set_member_name(b, "desktops");
	json_builder_begin_object(b);
	json_builder_set_member_name(b, "dirs");
	json_builder_begin_array(b);
	for (guint i = 0; i < G_N_ELEMENTS(DESKTOP_DIRS); i++) {
		json_builder_add_int_value(b, dir_stamps[i]);
	}
	json_builder_end_array(b);
	json_builder_set_member_name(b, "programs");
	json_builder_begin_object(b);
	g_hash_table_iter_init(&it, by_exec);
	while (g_hash_table_iter_next(&it, &key, &value)) {
		const Desktop *d = value;
		json_builder_set_member_name(b, key);
		json_builder_begin_object(b);
		add_opt_str(b, "desktop", d->desktop);
		add_opt_str(b, "name", d->name);
		add_opt_str(b, "name_ja", d->name_ja);
		add_opt_str(b, "icon", d->icon);
		if (d->browser) {
			json_builder_set_member_name(b, "browser");
			json_builder_add_boolean_value(b, TRUE);
		}
		json_builder_end_object(b);
	}
	json_builder_end_object(b);
	json_builder_end_object(b);
	json_builder_end_object(b);
	char *s = wg_json_finish(b);
	GError *err = NULL;
	if (g_file_set_contents_full(cache_path, s, -1, G_FILE_SET_CONTENTS_CONSISTENT, 0600, &err)) {
		cache_dirty = false;
	} else {
		g_warning("could not save %s: %s", cache_path, err->message);
		g_error_free(err);
	}
	g_free(s);
}

/* dpkg -S, once per path (and again when the file changes). */
static char *package_of(const char *path) {
	gint64 mtime, size;
	file_stamp(path, &mtime, &size);
	const Package *known = g_hash_table_lookup(packages, path);
	if (known && known->mtime == mtime && known->size == size) {
		return *known->package ? g_strdup(known->package) : NULL;
	}
	char *out = NULL;
	int status = 1;
	const char *argv[] = { "dpkg-query", "-S", path, NULL };
	char *pkg = NULL;
	/* Not "not from a package" when dpkg-query could not even be run. */
	bool answered = false;
	if (g_spawn_sync(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL,
			NULL, NULL, &out, NULL, &status, NULL)) {
		answered = true;
	}
	if (answered && status == 0 && out) {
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
	Package *k = g_new0(Package, 1);
	k->package = g_strdup(pkg ? pkg : "");
	/* Kept for this run either way; on disk only a real answer. */
	k->mtime = mtime;
	k->size = size;
	k->keep = answered;
	g_hash_table_replace(packages, g_strdup(path), k);
	if (answered) {
		cache_dirty = true;
	}
	return pkg;
}

/* systemctl show -p Description, once per unit (kept on disk too). */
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
	if (desc) {
		cache_dirty = true; /* an empty answer is asked again next run */
	}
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
