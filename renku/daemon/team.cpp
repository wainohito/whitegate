/* Who a team is, on RenkuOS: its program, the application signature and
 * the localized name the program's file carries, and the package it came
 * in. In place of proc.c and appinfo.c (/proc, desktop files, dpkg).
 *
 * The app_id records and rules are kept by is the program's path (for a
 * script, the script's). "system": the system's servers
 * (/boot/system/servers); everything else is an app. */
#include <glib.h>
#include <json-glib/json-glib.h>

extern "C" {
#include "wg.h"
}

#include <AppFileInfo.h>
#include <Directory.h>
#include <Path.h>
#include <Entry.h>
#include <File.h>
#include <LocaleRoster.h>
#include <Mime.h>
#include <Node.h>
#include <OS.h>
#include <String.h>
#include <image.h>

#include <ctype.h>
#include <string.h>
#include <sys/stat.h>

#include <map>
#include <string>


namespace {

struct FileInfo {
	char *signature;
	char *name;
	char *package;
	bool browser;
};

/* Per program file, looked up once: by path and time of change, so that
 * a program updated since is read again. */
GHashTable *sFiles;


void
file_info_free(gpointer data)
{
	FileInfo *f = (FileInfo *)data;
	g_free(f->signature);
	g_free(f->name);
	g_free(f->package);
	g_free(f);
}


/* "curl-8.21.0-1" -> "curl": package names have no '-'. */
char *
package_name(const BString &attribute)
{
	const int32 dash = attribute.FindFirst('-');
	return g_strndup(attribute.String(), dash < 0 ? attribute.Length() : dash);
}


FileInfo *
file_info(const char *path)
{
	if (sFiles == NULL)
		sFiles = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, file_info_free);
	struct stat st;
	char *key = g_strdup_printf("%s\n%lld", path,
		stat(path, &st) == 0 ? (long long)st.st_mtime : 0LL);
	FileInfo *f = (FileInfo *)g_hash_table_lookup(sFiles, key);
	if (f != NULL) {
		g_free(key);
		return f;
	}

	f = g_new0(FileInfo, 1);
	BNode node(path);
	BString attribute;
	if (node.InitCheck() == B_OK && node.ReadAttrString("SYS:PACKAGE", &attribute) == B_OK)
		f->package = package_name(attribute);

	BFile file(path, B_READ_ONLY);
	BAppFileInfo info;
	if (file.InitCheck() == B_OK && info.SetTo(&file) == B_OK) {
		char signature[B_MIME_TYPE_LENGTH];
		if (info.GetSignature(signature) == B_OK && signature[0] != '\0')
			f->signature = g_strdup(signature);
		// A web browser opens web addresses.
		BMessage types;
		if (info.GetSupportedTypes(&types) == B_OK) {
			const char *type;
			for (int32 i = 0; types.FindString("types", i, &type) == B_OK; i++) {
				if (strcasecmp(type, "application/x-vnd.Be.URL.http") == 0
					|| strcasecmp(type, "application/x-vnd.Be.URL.https") == 0) {
					f->browser = true;
					break;
				}
			}
		}
	}

	// The name the person sees in Tracker, in the system's language.
	entry_ref ref;
	BString localized;
	if (get_ref_for_path(path, &ref) == B_OK
		&& BLocaleRoster::Default()->GetLocalizedFileName(localized, ref) == B_OK
		&& localized.Length() > 0) {
		f->name = g_strdup(localized.String());
	}

	g_hash_table_insert(sFiles, key, f);
	return f;
}


/* Interpreters: the script they run names the program better. */
bool
interpreter(const char *base)
{
	static const char *const names[] = { "python", "perl", "ruby", "node", "bash", "sh",
		"zsh", "lua", "php", "tclsh", NULL };
	for (int i = 0; names[i]; i++) {
		const size_t n = strlen(names[i]);
		if (strncmp(base, names[i], n) == 0
			&& (base[n] == 0 || isdigit((unsigned char)base[n]) || base[n] == '.'))
			return true;
	}
	return false;
}


/* The script an interpreter runs, from its arguments: the first that isn't
 * an option and is a file. team_info keeps only the start of them. */
char *
script_of(const char *args)
{
	char **argv = NULL;
	if (!g_shell_parse_argv(args, NULL, &argv, NULL))
		return NULL;
	char *script = NULL;
	for (int i = 1; argv[i] != NULL && script == NULL; i++) {
		if (argv[i][0] == '-') {
			if (strcmp(argv[i], "-e") == 0 || strcmp(argv[i], "-c") == 0)
				break; // code on the command line: no script
			continue;
		}
		struct stat st;
		if (stat(argv[i], &st) == 0 && S_ISREG(st.st_mode))
			script = g_canonicalize_filename(argv[i], NULL);
		break;
	}
	g_strfreev(argv);
	return script;
}

} // namespace


extern "C" WgProc *
wg_proc_unknown(uid_t uid, bool have_uid)
{
	WgProc *p = g_new0(WgProc, 1);
	p->uid = have_uid ? uid : (uid_t)-1;
	p->kind = g_strdup("unknown");
	p->app_id = g_strdup("(unknown)");
	p->name = g_strdup(p->app_id);
	return p;
}


/* What is known of a team: kept after it ends (team IDs are not used
 * again soon), so a program that connected and quit at once is still
 * named. */
struct TeamFacts {
	std::string exe;
	std::string args;
	uid_t uid = 0;
	team_id parent = -1;
	bigtime_t seen = 0;
};

static std::map<team_id, TeamFacts> sTeams;

static bool
team_facts(team_id team, TeamFacts *out)
{
	team_info info;
	if (team >= 0 && get_team_info(team, &info) == B_OK) {
		image_info image;
		int32 cookie = 0;
		while (get_next_image_info(team, &cookie, &image) == B_OK) {
			if (image.type != B_APP_IMAGE)
				continue;
			TeamFacts &f = sTeams[team];
			f.exe = image.name;
			f.args.assign(info.args, strnlen(info.args, sizeof(info.args)));
			f.uid = info.uid;
			f.parent = info.parent;
			f.seen = system_time();
			*out = f;
			/* Forgotten an hour after last seen. */
			if (sTeams.size() > 512) {
				for (auto it = sTeams.begin(); it != sTeams.end();) {
					if (system_time() - it->second.seen > 3600000000LL)
						it = sTeams.erase(it);
					else
						++it;
				}
			}
			return true;
		}
	}
	const auto known = sTeams.find(team);
	if (known == sTeams.end())
		return false; // still starting, or gone before it was seen
	*out = known->second;
	return true;
}

/* A program kept among libraries, not one a person starts. */
static bool
helper(const std::string &exe)
{
	return exe.find("/lib/") != std::string::npos || exe.find("/libexec/") != std::string::npos;
}

/* For a program with no application signature directly in a folder under
 * an apps directory (…/apps/Firefox/pingsender): the folder's application
 * (…/apps/Firefox/Firefox), else "". */
static std::string
app_in_folder(const std::string &exe)
{
	const size_t slash = exe.rfind('/');
	if (slash == std::string::npos || exe.find("/apps/") == std::string::npos)
		return std::string();
	const std::string folder = exe.substr(0, slash);
	if (folder.size() < 6 || folder.compare(folder.size() - 5, 5, "/apps") == 0)
		return std::string(); // in apps/ itself: an app of its own
	if (file_info(exe.c_str())->signature != NULL)
		return std::string();
	/* The folder's application: the file named as the folder, else the
	 * one with a signature. */
	const std::string named = folder + folder.substr(folder.rfind('/'));
	if (named != exe && file_info(named.c_str())->signature != NULL)
		return named;
	BDirectory dir(folder.c_str());
	BEntry entry;
	while (dir.GetNextEntry(&entry) == B_OK) {
		BPath path;
		if (entry.GetPath(&path) != B_OK || !entry.IsFile() || exe == path.Path())
			continue;
		struct stat st;
		if (entry.GetStat(&st) == B_OK && (st.st_mode & S_IXUSR) != 0
				&& file_info(path.Path())->signature != NULL)
			return path.Path();
	}
	return std::string();
}


extern "C" WgProc *
wg_proc_for_team(team_id team)
{
	TeamFacts facts;
	if (!team_facts(team, &facts))
		return NULL;
	/* A helper program kept among libraries (QtWebEngineProcess, say)
	 * connects for the app that started it: it is shown, and allowed or
	 * not, as that app. */
	for (int depth = 0; depth < 4 && helper(facts.exe); depth++) {
		TeamFacts parent;
		if (facts.parent <= 1 || !team_facts(facts.parent, &parent))
			break;
		facts = parent;
	}
	/* A program without an application signature kept in an app's own
	 * folder (Firefox's pingsender, say) is part of that app. */
	const std::string owner = app_in_folder(facts.exe);
	if (!owner.empty())
		facts.exe = owner;
	const char *exe = facts.exe.c_str();

	WgProc *p = g_new0(WgProc, 1);
	p->pid = team;
	p->uid = facts.uid;
	p->comm = g_path_get_basename(exe);
	p->cmdline = g_strdup(facts.args.c_str());
	p->exe = g_strdup(exe);

	if (interpreter(p->comm)) {
		char *script = script_of(p->cmdline);
		if (script != NULL) {
			g_free(p->exe);
			p->exe = script;
		}
	}

	FileInfo *f = file_info(p->exe);
	p->package = g_strdup(f->package);
	p->desktop = g_strdup(f->signature);
	p->browser = f->browser;
	p->icon = g_strdup(p->exe); // the window draws the file's own icon
	p->name = f->name != NULL ? g_strdup(f->name) : g_path_get_basename(p->exe);

	const bool system = g_str_has_prefix(exe, "/boot/system/servers/");
	p->kind = g_strdup(system ? "system" : "app");
	p->app_id = g_strdup(p->exe);
	return p;
}


extern "C" void
wg_proc_free(WgProc *p)
{
	if (p == NULL)
		return;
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


static void
member(JsonBuilder *b, const char *k, const char *v)
{
	if (v != NULL) {
		json_builder_set_member_name(b, k);
		json_builder_add_string_value(b, v);
	}
}


extern "C" void
wg_proc_to_json(const WgProc *p, JsonBuilder *b)
{
	member(b, "app", p->app_id);
	member(b, "kind", p->kind);
	member(b, "name", p->name);
	member(b, "name_ja", p->name_ja);
	member(b, "desktop", p->desktop);
	member(b, "icon", p->icon);
	member(b, "exe", p->exe);
	member(b, "package", p->package);
	member(b, "cmdline", p->cmdline);
	if (p->browser) {
		json_builder_set_member_name(b, "browser");
		json_builder_add_boolean_value(b, TRUE);
	}
	if (p->pid) {
		json_builder_set_member_name(b, "pid");
		json_builder_add_int_value(b, p->pid);
	}
}
