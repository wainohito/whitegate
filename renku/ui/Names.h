/* The names addresses give themselves (reverse lookups), for places
 * whitegated knows only by number: looked up in the background. */
#ifndef WG_NAMES_H
#define WG_NAMES_H

#include <Messenger.h>
#include <String.h>

/* IP's name if known yet, else "" (and it is looked up). */
BString ReverseName(const char *ip);
/* Who is told (MSG_CHANGED, "what": "names") when names arrive. */
void SetNamesListener(const BMessenger &listener);

#endif
