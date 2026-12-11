#include "Icons.h"

#include <Entry.h>
#include <Autolock.h>
#include <Locker.h>
#include <NodeInfo.h>
#include <string.h>

#include <map>
#include <string>

static BLocker sLock("icons");
static std::map<std::string, BBitmap *> sIcons;

static BBitmap *fresh(icon_size size) {
	BBitmap *b = new BBitmap(BRect(0, 0, size - 1, size - 1), B_RGBA32);
	memset(b->Bits(), 0, b->BitsLength());
	return b;
}

BBitmap *ProgramIcon(JsonObject *o, icon_size size) {
	const char *path = Str(o, "icon");
	if (!*path) {
		path = Str(o, "exe");
	}
	std::string key = std::string(path) + "\n" + std::to_string((int)size);
	BAutolock locker(sLock);
	const auto found = sIcons.find(key);
	if (found != sIcons.end()) {
		return found->second;
	}
	BBitmap *b = fresh(size);
	entry_ref ref;
	if (!(*path == '/' && get_ref_for_path(path, &ref) == B_OK
			&& BNodeInfo::GetTrackerIcon(&ref, b, size) == B_OK)) {
		/* None of its own (or a stand-in such as name lookups). */
		BMimeType program(B_APP_MIME_TYPE);
		if (program.GetIcon(b, size) != B_OK) {
			memset(b->Bits(), 0, b->BitsLength());
		}
	}
	sIcons[key] = b;
	return b;
}
