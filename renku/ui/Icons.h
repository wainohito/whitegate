/* Programs' icons, as Tracker shows them (kept once read). */
#ifndef WG_ICONS_H
#define WG_ICONS_H

#include <Bitmap.h>
#include <Mime.h>

#include "Json.h"

/* The icon of a record's program (its "icon": the program file), else a
 * plain program's. Owned by the cache: never delete it. */
BBitmap *ProgramIcon(JsonObject *o, icon_size size);

#endif
