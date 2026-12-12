#include "Strings.h"

#include "Names.h"

#include <LocaleRoster.h>
#include <Message.h>
#include <string.h>
#include <time.h>

#include <map>
#include <string>

namespace {

struct Pair {
	const char *en, *ja;
};

/* RenkuOS's own first: they win over the shared ones. */
const Pair kRenku[] = {
#include "ja-renku.inc"
};

const Pair kShared[] = {
#include "ja.inc"
};

std::map<std::string, const char *> *sTable;

}

bool Japanese() {
	static int ja = -1;
	if (ja < 0) {
		BMessage languages;
		const char *first = NULL;
		ja = BLocaleRoster::Default()->GetPreferredLanguages(&languages) == B_OK
			&& languages.FindString("language", &first) == B_OK && strncmp(first, "ja", 2) == 0;
	}
	return ja;
}

const char *T(const char *english) {
	if (!Japanese()) {
		return english;
	}
	/* Made once, at the start (App's constructor), before any window's
	 * thread runs. */
	if (!sTable) {
		sTable = new std::map<std::string, const char *>;
		for (const Pair &p : kRenku) {
			sTable->emplace(p.en, p.ja);
		}
		for (const Pair &p : kShared) {
			sTable->emplace(p.en, p.ja);
		}
	}
	const auto it = sTable->find(english);
	return it == sTable->end() ? english : it->second;
}

BString Fmt(const char *format, const BString &a1, const BString &a2) {
	BString s(format);
	s.ReplaceAll("%1", a1.String());
	s.ReplaceAll("%2", a2.String());
	return s;
}

BString PortUse(int64 port, const char *proto) {
	const bool tcp = strcmp(proto, "tcp") == 0;
	switch (port) {
	case 443: return tcp ? T("Web pages (encrypted)") : T("Fast web (QUIC)");
	case 80: return T("Web pages");
	case 53: return T("Name lookup");
	case 123: return T("Setting the clock");
	case 22: return T("Remote login (SSH)");
	case 25: case 465: case 587: case 993: case 995: case 143: case 110: return T("Mail");
	case 5353: case 1900: case 3702: return T("Finding devices nearby");
	case 67: case 68: case 546: case 547: return T("Getting a network address");
	case 631: case 9100: case 515: return T("Printing");
	case 445: case 139: case 548: case 2049: return T("File sharing");
	case 5900: case 3389: return T("Screen sharing");
	default: return BString();
	}
}

BString UseOf(JsonObject *o, const char *portKey) {
	const int64 port = Int(o, portKey);
	BString use = PortUse(port, Str(o, "proto"));
	if (use.IsEmpty()) {
		use.SetToFormat("%lld/%s", (long long)port, Str(o, "proto"));
	}
	return use;
}

/* Plain names for RenkuOS's own services, as the Debian version names its
 * system's (plainService() in ui/words.cpp). */
static const char *plainService(const char *app) {
	static const char *const known[][2] = {
		{ "/boot/system/bin/sshd", "Remote login (SSH)" },
		{ "/boot/system/servers/net_server", "Network settings" },
		{ "/boot/system/servers/dns_resolver_server", "Name lookups (DNS)" },
		{ "/boot/system/servers/print_server", "Printing" },
		{ "/boot/system/servers/bluetooth_server", "Bluetooth" },
		{ "/boot/system/servers/mail_daemon", "Mail" },
		{ "/boot/system/servers/package_daemon", "Software updates" },
		{ "/boot/system/bin/pkgman", "Software updates" },
	};
	for (const auto &k : known) {
		if (strcmp(app, k[0]) == 0) {
			return T(k[1]);
		}
	}
	return NULL;
}

BString ProgramName(JsonObject *o) {
	const char *app = Str(o, "app");
	if (const char *plain = plainService(app)) {
		return plain;
	}
	if (strcmp(app, "(dns)") == 0) {
		return T("Name lookups (DNS)");
	}
	if (strcmp(app, "(unknown)") == 0) {
		return T("Unknown program");
	}
	if (strcmp(app, "(system)") == 0) {
		return T("System");
	}
	if (strcmp(app, "(closed)") == 0) {
		return T("Closed port");
	}
	if (Japanese() && *Str(o, "name_ja")) {
		return Str(o, "name_ja");
	}
	const char *name = Str(o, "name");
	return *name ? name : app;
}

BString PlaceOf(JsonObject *o) {
	return Bool(o, "lan") ? T("Local network") : T("Internet");
}

BString PeerName(JsonObject *o) {
	const char *host = Str(o, "host");
	return *host ? host : Str(o, "ip");
}

BString PlaceName(JsonObject *o) {
	const char *host = Str(o, "host");
	if (*host) {
		return host;
	}
	const char *ip = Str(o, "ip");
	const BString own = ReverseName(ip);
	return own.IsEmpty() ? BString(ip) : Fmt(Japanese() ? "%1（%2）" : "%1 (%2)", own, ip);
}

BString When(int64 secs) {
	if (secs <= 0) {
		return BString();
	}
	const time_t t = (time_t)secs, now = time(NULL);
	struct tm at, today;
	localtime_r(&t, &at);
	localtime_r(&now, &today);
	char hm[16];
	strftime(hm, sizeof(hm), "%H:%M", &at);
	const bool sameYear = at.tm_year == today.tm_year;
	if (sameYear && at.tm_yday == today.tm_yday) {
		return BString(T("Today")) << " " << hm;
	}
	if (sameYear && at.tm_yday == today.tm_yday - 1) {
		return BString(T("Yesterday")) << " " << hm;
	}
	char md[16];
	strftime(md, sizeof(md), "%m/%d ", &at);
	return BString(md) << hm;
}

JsonObject *RuleFor(JsonObject *rules, const char *section, const char *app, const char *package) {
	JsonObject *all = Obj(rules, section);
	if (JsonObject *r = Obj(all, app)) {
		return r;
	}
	if (package && *package) {
		BString key("package:");
		key << package;
		return Obj(all, key.String());
	}
	return NULL;
}
