/* What the person has had explained about a program ("Ask an AI"), kept so
 * the window can show it next time: notes.json in the state directory, by
 * the program's record key ("app"):
 *
 *   { APP: { "plain": "a plain name" (or absent), "about": "...",
 *            "source": "Claude", "saved": 1797140000 } }
 *
 * Kept apart from anything WhiteGate itself says about a program, and
 * always shown as someone's answer (source). Same as WhiteGate Lite for
 * macOS (Notes.swift). */
#include "wg.h"

#include <string.h>
#include <time.h>

static char *path;
static JsonObject *notes;

void wg_notes_init(const char *state) {
	path = g_build_filename(state, "notes.json", NULL);
	JsonParser *p = json_parser_new();
	if (json_parser_load_from_file(p, path, NULL) && JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))) {
		notes = json_object_ref(json_node_get_object(json_parser_get_root(p)));
	} else {
		notes = json_object_new();
	}
	g_object_unref(p);
}

static bool save(char **error) {
	JsonNode *root = json_node_new(JSON_NODE_OBJECT);
	json_node_set_object(root, notes);
	JsonGenerator *g = json_generator_new();
	json_generator_set_pretty(g, TRUE);
	json_generator_set_root(g, root);
	GError *e = NULL;
	bool ok = json_generator_to_file(g, path, &e);
	if (!ok) {
		*error = g_strdup(e->message);
		g_error_free(e);
	}
	g_object_unref(g);
	json_node_unref(root);
	return ok;
}

/* The value after "Name:" / "名前：" and the like, or NULL. */
static const char *value(const char *line, const char *const *labels) {
	for (int i = 0; labels[i]; i++) {
		const size_t n = strlen(labels[i]);
		if (strncmp(line, labels[i], n) != 0) {
			continue;
		}
		const char *rest = line + n;
		if (g_str_has_prefix(rest, "：")) {
			rest += strlen("：");
		} else if (*rest == ':') {
			rest++;
		} else {
			continue;
		}
		while (*rest == ' ' || *rest == '\t') {
			rest++;
		}
		return rest;
	}
	return NULL;
}

/* Reads an answer in the form the question asks for:
 *   名前：…  /  Name: …
 *   説明：…  /  About: … (and the lines after it)
 * Anything else is taken whole as the explanation. */
static bool parse(const char *text, char **plain, char **about) {
	static const char *const name_labels[] = { "名前", "Name", NULL };
	static const char *const about_labels[] = { "説明", "About", NULL };
	*plain = NULL;
	GString *a = g_string_new(NULL);
	bool in_about = false;
	char **lines = g_strsplit(text, "\n", -1);
	for (char **l = lines; *l; l++) {
		char *line = g_strstrip(*l);
		const char *v;
		if ((v = value(line, name_labels))) {
			g_free(*plain);
			*plain = *v ? g_strdup(v) : NULL;
			in_about = false;
		} else if ((v = value(line, about_labels))) {
			g_string_assign(a, v);
			in_about = true;
		} else if (in_about && *line) {
			if (a->len) {
				g_string_append_c(a, ' ');
			}
			g_string_append(a, line);
		}
	}
	g_strfreev(lines);
	if (a->len == 0) {
		char *whole = g_strstrip(g_strdup(text));
		g_string_assign(a, whole);
		g_free(whole);
	}
	*about = g_string_free(a, FALSE);
	if (!**about) {
		g_clear_pointer(about, g_free);
		g_clear_pointer(plain, g_free);
		return false;
	}
	return true;
}

/* Keeps answer as what source said about app; an empty answer forgets. */
bool wg_notes_save(const char *app, const char *answer, const char *source, char **error) {
	if (!app || !*app) {
		*error = g_strdup("no program");
		return false;
	}
	char *plain = NULL, *about = NULL;
	if (!answer || !parse(answer, &plain, &about)) {
		if (json_object_has_member(notes, app)) {
			json_object_remove_member(notes, app);
		}
		return save(error);
	}
	JsonObject *n = json_object_new();
	if (plain) {
		json_object_set_string_member(n, "plain", plain);
	}
	json_object_set_string_member(n, "about", about);
	json_object_set_string_member(n, "source", source && *source ? source : "?");
	json_object_set_int_member(n, "saved", (gint64)time(NULL));
	json_object_set_object_member(notes, app, n);
	g_free(plain);
	g_free(about);
	return save(error);
}

char *wg_notes_json(void) {
	JsonNode *root = json_node_new(JSON_NODE_OBJECT);
	json_node_set_object(root, notes);
	char *s = json_to_string(root, FALSE);
	json_node_unref(root);
	return s;
}
