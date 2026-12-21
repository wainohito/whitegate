/* appinfo.c: the package and a service's description kept on disk, and
 * taken from there only while the program file is unchanged; the desktop
 * files' names, while their directories are. */
#include "../daemon/wg.h"

#include <assert.h>
#include <glib/gstdio.h>
#include <string.h>
#include <sys/stat.h>

static WgProc *proc(const char *exe, const char *unit) {
	WgProc *p = g_new0(WgProc, 1);
	p->exe = g_strdup(exe);
	p->comm = g_path_get_basename(exe);
	p->unit = g_strdup(unit);
	return p;
}

static JsonObject *load(const char *path, JsonParser *parser) {
	assert(json_parser_load_from_file(parser, path, NULL));
	return json_node_get_object(json_parser_get_root(parser));
}

int main(void) {
	char *dir = g_dir_make_tmp("wg-appinfo-XXXXXX", NULL);
	assert(dir);
	char *cache = g_build_filename(dir, "appinfo.json", NULL);
	/* Two real files: one as it was looked up, one changed since. */
	const char *same = "/usr/bin/env", *changed = "/usr/bin/ls";
	struct stat a, b;
	assert(stat(same, &a) == 0 && stat(changed, &b) == 0);
	char *json = g_strdup_printf(
		"{\"packages\": {"
		" \"%s\": {\"package\": \"seeded-pkg\", \"mtime\": %lld, \"size\": %lld},"
		" \"%s\": {\"package\": \"stale-pkg\", \"mtime\": %lld, \"size\": %lld}},"
		" \"units\": {\"seeded.service\": \"Seeded service\"}}",
		same, (long long)a.st_mtime, (long long)a.st_size,
		changed, (long long)b.st_mtime, (long long)b.st_size + 1);
	assert(g_file_set_contents(cache, json, -1, NULL));
	g_free(json);

	wg_appinfo_init(dir);

	/* Unchanged: from the file, dpkg-query not asked (it would never say "seeded-pkg"). */
	WgProc *p = proc(same, NULL);
	wg_appinfo_fill(p);
	assert(p->package && strcmp(p->package, "seeded-pkg") == 0);
	wg_proc_free(p);

	/* Changed: asked again, whatever the answer (coreutils, or none without dpkg). */
	p = proc(changed, NULL);
	wg_appinfo_fill(p);
	assert(!p->package || strcmp(p->package, "stale-pkg") != 0);
	wg_proc_free(p);

	/* A service's description from the file. */
	p = proc("/nonexistent/seeded-daemon", "seeded.service");
	wg_appinfo_fill(p);
	assert(p->name && strcmp(p->name, "Seeded service") == 0);
	wg_proc_free(p);

	/* Saved: the unchanged entry and the description are still there, the
	 * changed one no longer says stale-pkg. */
	wg_appinfo_save();
	JsonParser *parser = json_parser_new();
	JsonObject *o = load(cache, parser);
	JsonObject *pk = json_object_get_object_member(o, "packages");
	JsonObject *e = json_object_get_object_member(pk, same);
	assert(e && strcmp(json_object_get_string_member(e, "package"), "seeded-pkg") == 0);
	e = json_object_has_member(pk, changed) ? json_object_get_object_member(pk, changed) : NULL;
	assert(!e || strcmp(json_object_get_string_member(e, "package"), "stale-pkg") != 0);
	JsonObject *un = json_object_get_object_member(o, "units");
	assert(strcmp(json_object_get_string_member(un, "seeded.service"), "Seeded service") == 0);
	g_object_unref(parser);

	/* Read back by a new start: the same answers without asking. */
	wg_appinfo_init(dir);
	p = proc(same, NULL);
	wg_appinfo_fill(p);
	assert(p->package && strcmp(p->package, "seeded-pkg") == 0);
	wg_proc_free(p);

	/* The desktop files' names: kept too, and taken from the file while
	 * their directories are unchanged (an edited name shows it is). */
	parser = json_parser_new();
	o = load(cache, parser);
	JsonObject *dk = json_object_get_object_member(o, "desktops");
	assert(dk && json_object_get_array_member(dk, "dirs"));
	JsonObject *progs = json_object_get_object_member(dk, "programs");
	JsonObject *seeded = json_object_new();
	json_object_set_string_member(seeded, "name", "Cached name");
	json_object_set_object_member(progs, "wg-seeded-program", seeded);
	JsonGenerator *g = json_generator_new();
	JsonNode *root = json_parser_get_root(parser);
	json_generator_set_root(g, root);
	assert(json_generator_to_file(g, cache, NULL));
	wg_appinfo_init(dir);
	p = proc("/nonexistent/wg-seeded-program", NULL);
	wg_appinfo_fill(p);
	assert(p->name && strcmp(p->name, "Cached name") == 0);
	wg_proc_free(p);

	/* A directory changed: read again from the desktop files. */
	JsonArray *dirs = json_object_get_array_member(dk, "dirs");
	JsonNode *n = json_array_get_element(dirs, 1);
	json_node_set_int(n, json_node_get_int(n) - 1);
	assert(json_generator_to_file(g, cache, NULL));
	g_object_unref(g);
	g_object_unref(parser);
	wg_appinfo_init(dir);
	p = proc("/nonexistent/wg-seeded-program", NULL);
	wg_appinfo_fill(p);
	assert(p->name && strcmp(p->name, "Cached name") != 0);
	wg_proc_free(p);

	g_unlink(cache);
	g_rmdir(dir);
	g_free(cache);
	g_free(dir);
	return 0;
}
