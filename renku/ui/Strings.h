/* What the windows say, in the person's language (Japanese or English),
 * and plain names for the technical things they show. The Japanese is
 * the Debian version's (ui/words.cpp), with RenkuOS's own added. */
#ifndef WG_STRINGS_H
#define WG_STRINGS_H

#include <String.h>

#include "Json.h"

bool Japanese();
const char *T(const char *english);
/* FORMAT with %1 and %2 replaced. */
BString Fmt(const char *format, const BString &a1, const BString &a2 = BString());

/* "Web pages (encrypted)" for 443/tcp; empty if not known. */
BString PortUse(int64 port, const char *proto);
/* PortUse, else "8080/tcp". */
BString UseOf(JsonObject *o, const char *portKey = "port");
/* The name to show for a program record or socket. */
BString ProgramName(JsonObject *o);
/* "Internet", "Local network". */
BString PlaceOf(JsonObject *o);
/* The other end: its host name, else its address. */
BString PeerName(JsonObject *o);
/* PeerName for lists: an address without a known name is shown with the
 * name it gives itself, once looked up ("server.example.net (1.2.3.4)"). */
BString PlaceName(JsonObject *o);
/* "Today 14:03", "Yesterday 09:12", "11/27 08:00". */
BString When(int64 secs);
/* The rule a program or service goes by, found as whitegated finds it:
 * its own, else its package's. section: "apps" or "services". */
JsonObject *RuleFor(JsonObject *rules, const char *section, const char *app, const char *package);

#endif
