/* WhiteGate for NextBSD: what to call a program. A GNUstep application is
 * named by its bundle (Info-gnustep.plist, and the Japanese name in
 * Japanese.lproj/InfoPlist.strings); other programs by their desktop file,
 * as on Linux. Looked up once per program and kept. Takes the place of
 * appinfo.c. */
#include "wg.h"
#include "bsd.h"

#include <string.h>

typedef struct {
	char *desktop, *name, *name_ja, *icon;
	bool browser;
} Desktop;

static GHashTable *by_exec;    /* program base name -> Desktop */
static GHashTable *bundles;    /* bundle path -> Desktop */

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
	bundles = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, desktop_free);
	index_dir("/usr/local/share/applications");
	index_dir("/usr/share/applications");
}

char *wg_bsd_bundle_of(const char *exe) {
	const char *app = exe ? strstr(exe, ".app/") : NULL;
	return app ? g_strndup(exe, app + 4 - exe) : NULL;
}

/* One value of an old-style property list or strings file: KEY = "value";
 * or KEY = value; with \Uxxxx and the usual escapes. Also the XML form,
 * <key>KEY</key><string>value</string>. */
static char *plist_value(const char *text, const char *key) {
	char *xml = g_strdup_printf("<key>%s</key>", key);
	const char *x = strstr(text, xml);
	g_free(xml);
	if (x) {
		const char *s = strstr(x, "<string>");
		const char *e = s ? strstr(s, "</string>") : NULL;
		return e ? g_strndup(s + 8, e - s - 8) : NULL;
	}
	const size_t kl = strlen(key);
	for (const char *p = text; (p = strstr(p, key)); p += kl) {
		/* The whole key, optionally quoted, at the start of an entry. */
		const char *before = p;
		if (before > text && before[-1] == '"') {
			before--;
		}
		if (before > text && !strchr(" \t\n\r{;", before[-1])) {
			continue;
		}
		const char *q = p + kl;
		if (*q == '"') {
			q++;
		}
		while (*q == ' ' || *q == '\t') {
			q++;
		}
		if (*q != '=') {
			continue;
		}
		q++;
		while (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r') {
			q++;
		}
		GString *v = g_string_new(NULL);
		if (*q == '"') {
			for (q++; *q && *q != '"'; q++) {
				if (*q == '\\' && q[1]) {
					q++;
					if ((*q == 'U' || *q == 'u') && g_ascii_isxdigit(q[1])) {
						gunichar c = (gunichar)g_ascii_strtoull(q + 1, NULL, 16);
						g_string_append_unichar(v, c);
						int n = 0;
						while (n < 4 && g_ascii_isxdigit(q[1])) {
							q++;
							n++;
						}
					} else if (*q == 'n') {
						g_string_append_c(v, '\n');
					} else {
						g_string_append_c(v, *q);
					}
				} else {
					g_string_append_c(v, *q);
				}
			}
		} else {
			while (*q && *q != ';' && *q != ' ' && *q != '\n') {
				g_string_append_c(v, *q++);
			}
		}
		return g_string_free(v, FALSE);
	}
	return NULL;
}

static char *file_value(const char *path, const char *key) {
	char *text = NULL;
	gsize len = 0;
	if (!g_file_get_contents(path, &text, &len, NULL)) {
		return NULL;
	}
	/* InfoPlist.strings may be UTF-16 with a byte order mark. */
	if (len >= 2 && (guchar)text[0] == 0xff && (guchar)text[1] == 0xfe) {
		char *u = g_convert(text + 2, len - 2, "UTF-8", "UTF-16LE", NULL, NULL, NULL);
		g_free(text);
		text = u;
	} else if (len >= 2 && (guchar)text[0] == 0xfe && (guchar)text[1] == 0xff) {
		char *u = g_convert(text + 2, len - 2, "UTF-8", "UTF-16BE", NULL, NULL, NULL);
		g_free(text);
		text = u;
	}
	char *v = text ? plist_value(text, key) : NULL;
	g_free(text);
	return v;
}

static Desktop *bundle_info(const char *bundle) {
	Desktop *d = g_hash_table_lookup(bundles, bundle);
	if (d) {
		return d;
	}
	d = g_new0(Desktop, 1);
	char *res = g_build_filename(bundle, "Resources", NULL);
	char *info = g_build_filename(res, "Info-gnustep.plist", NULL);
	if (!g_file_test(info, G_FILE_TEST_EXISTS)) {
		g_free(info);
		info = g_build_filename(res, "Info.plist", NULL);
	}
	d->name = file_value(info, "ApplicationName");
	if (!d->name) {
		d->name = file_value(info, "CFBundleName");
	}
	if (!d->name) {
		char *base = g_path_get_basename(bundle);
		d->name = g_strndup(base, strlen(base) - 4);
		g_free(base);
	}
	char *strings = g_build_filename(res, "Japanese.lproj", "InfoPlist.strings", NULL);
	d->name_ja = file_value(strings, "ApplicationName");
	if (!d->name_ja) {
		d->name_ja = file_value(strings, "CFBundleName");
	}
	if (d->name_ja && strcmp(d->name_ja, d->name) == 0) {
		g_clear_pointer(&d->name_ja, g_free);
	}
	char *icon = file_value(info, "NSIcon");
	if (!icon) {
		icon = file_value(info, "ApplicationIcon");
	}
	if (icon) {
		char *path = g_build_filename(res, icon, NULL);
		const char *const ext[] = { "", ".tiff", ".tif", ".png", NULL };
		for (int i = 0; ext[i] && !d->icon; i++) {
			char *try = g_strconcat(path, ext[i], NULL);
			if (g_file_test(try, G_FILE_TEST_IS_REGULAR)) {
				d->icon = try;
			} else {
				g_free(try);
			}
		}
		g_free(path);
		g_free(icon);
	}
	g_free(strings);
	g_free(info);
	g_free(res);
	g_hash_table_insert(bundles, g_strdup(bundle), d);
	return d;
}

void wg_appinfo_fill(WgProc *p) {
	char *bundle = wg_bsd_bundle_of(p->exe);
	const Desktop *d = NULL;
	if (bundle) {
		d = bundle_info(bundle);
		g_free(bundle);
	} else {
		char *base = p->exe ? g_path_get_basename(p->exe) : NULL;
		d = base ? g_hash_table_lookup(by_exec, base) : NULL;
		if (!d && p->comm) {
			d = g_hash_table_lookup(by_exec, p->comm);
		}
		g_free(base);
	}
	if (d) {
		p->desktop = g_strdup(d->desktop);
		p->name = g_strdup(d->name);
		p->name_ja = g_strdup(d->name_ja);
		p->icon = g_strdup(d->icon);
		p->browser = d->browser;
	}
	if (!p->name) {
		p->name = p->exe ? g_path_get_basename(p->exe) : g_strdup(p->comm ? p->comm : "?");
	}
}
