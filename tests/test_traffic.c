/* traffic.c: counting, the totals and the series, who may see what. */
#include "../daemon/wg.h"

#include <assert.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static WgProc *proc(const char *app, const char *name, uid_t uid) {
	WgProc *p = wg_proc_unknown(uid, true);
	g_free(p->app_id);
	g_free(p->name);
	g_free(p->kind);
	p->app_id = g_strdup(app);
	p->name = g_strdup(name);
	p->kind = g_strdup("app");
	return p;
}

static JsonObject *parse(char *s, JsonParser *p) {
	assert(s);
	assert(json_parser_load_from_data(p, s, -1, NULL));
	g_free(s);
	return json_node_get_object(json_parser_get_root(p));
}

int main(void) {
	assert(wg_traffic_init(":memory:"));
	const gint64 now = time(NULL);
	WgProc *firefox = proc("/usr/lib/firefox-esr/firefox-esr", "Firefox", 1000);
	WgProc *other = proc("/usr/bin/wget", "wget", 1001);
	const WgTarget deb = { "tcp", "out", "deb.debian.org", 443, "199.232.162.132", "deb.debian.org", "dns", "internet" };
	const WgTarget nas = { "tcp", "out", "192.168.1.5", 445, "192.168.1.5", NULL, NULL, "lan" };
	wg_traffic_add(now - 30, firefox, &deb, 1000, 100, true);
	wg_traffic_add(now - 20, firefox, &deb, 500, 50, false);
	wg_traffic_add(now - 10, firefox, &nas, 10, 20, true);
	wg_traffic_add(now - 10, other, &deb, 7000, 70, true);
	assert(wg_traffic_flush());
	wg_traffic_add(now - 5, firefox, &deb, 1, 1, false); /* still pending: read all the same */

	char *error = NULL;
	JsonParser *p = json_parser_new();
	JsonObject *t = parse(wg_traffic_totals("{\"since\":-600}", 0, true, &error), p);
	assert(json_object_get_int_member(t, "rx") == 1000 + 500 + 10 + 7000 + 1);
	JsonArray *rows = json_object_get_array_member(t, "rows");
	assert(json_array_get_length(rows) == 2);
	JsonObject *first = json_array_get_object_element(rows, 0);
	assert(strcmp(json_object_get_string_member(first, "name"), "wget") == 0); /* most first */
	JsonObject *ff = json_array_get_object_element(rows, 1);
	assert(json_object_get_int_member(ff, "rx") == 1511 && json_object_get_int_member(ff, "flows") == 2);
	assert(json_object_get_int_member(ff, "remote_count") == 2);
	JsonObject *r0 = json_array_get_object_element(json_object_get_array_member(ff, "remotes"), 0);
	assert(strcmp(json_object_get_string_member(r0, "remote"), "deb.debian.org") == 0);
	assert(strcmp(json_object_get_string_member(r0, "where"), "internet") == 0);
	JsonObject *port = json_array_get_object_element(json_object_get_array_member(ff, "ports"), 0);
	assert(json_object_get_int_member(port, "port") == 443);
	puts("ok: the totals by program, with their other ends and ports");

	t = parse(wg_traffic_totals("{\"since\":-600,\"where\":[\"lan\"]}", 0, true, &error), p);
	assert(json_object_get_int_member(t, "rx") == 10);
	t = parse(wg_traffic_totals("{\"since\":-600,\"by\":\"remote\"}", 0, true, &error), p);
	first = json_array_get_object_element(json_object_get_array_member(t, "rows"), 0);
	assert(strcmp(json_object_get_string_member(first, "remote"), "deb.debian.org") == 0);
	assert(json_object_get_int_member(first, "app_count") == 2);
	puts("ok: by the place and by the other end");

	t = parse(wg_traffic_totals("{\"since\":-600}", 1001, false, &error), p);
	assert(json_object_get_int_member(t, "rx") == 7000 && json_object_get_boolean_member(t, "only_yours"));
	puts("ok: someone not an administrator sees only their own programs");

	t = parse(wg_traffic_series("{\"since\":-600,\"by\":\"total\"}", 0, true, &error), p);
	JsonArray *series = json_object_get_array_member(t, "series");
	assert(json_array_get_length(series) == 1);
	JsonArray *points = json_object_get_array_member(json_array_get_object_element(series, 0), "points");
	gint64 sum = 0;
	for (guint i = 0; i < json_array_get_length(points); i++) {
		sum += json_array_get_int_element(json_array_get_array_element(points, i), 1);
	}
	assert(sum == 8511);
	t = parse(wg_traffic_series("{\"since\":-600,\"by\":\"app\",\"app\":\"/usr/bin/wget\"}", 0, true, &error), p);
	assert(json_array_get_length(json_object_get_array_member(t, "series")) == 1);
	puts("ok: the series");

	assert(!wg_traffic_totals("{\"by\":\"nothing\"}", 0, true, &error) && error);

	g_free(error);
	wg_traffic_clear();
	t = parse(wg_traffic_totals("{\"since\":-600}", 0, true, &error), p);
	assert(json_object_get_int_member(t, "rx") == 0);
	puts("ok: wrong questions refused, everything forgotten");

	assert(wg_traffic_day_start(now) <= now && now - wg_traffic_day_start(now) < 86400 + 3600);
	wg_traffic_close();
	assert(!wg_traffic_ready());

	/* On disk: closing writes what is pending and leaves no -wal behind. */
	char *dir = g_dir_make_tmp("wg-traffic-XXXXXX", NULL);
	char *path = g_build_filename(dir, "traffic.sqlite", NULL);
	char *wal = g_strconcat(path, "-wal", NULL);
	assert(wg_traffic_init(path));
	wg_traffic_add(now - 5, firefox, &deb, 1234, 56, true); /* pending, not flushed */
	wg_traffic_close();
	assert(!g_file_test(wal, G_FILE_TEST_EXISTS));
	assert(wg_traffic_init(path));
	t = parse(wg_traffic_totals("{\"since\":-600}", 0, true, &error), p);
	assert(json_object_get_int_member(t, "rx") == 1234);
	wg_traffic_close();
	puts("ok: closed with nothing left in -wal, nothing lost");
	g_unlink(path);
	g_rmdir(dir);
	g_free(wal);
	g_free(path);
	g_free(dir);

	g_object_unref(p);
	wg_proc_free(firefox);
	wg_proc_free(other);
	return 0;
}
