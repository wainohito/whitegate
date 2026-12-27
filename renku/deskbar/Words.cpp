/* T() for the icon by itself (gcc 2: ../ui/Strings.cpp can't be used). */
#include <LocaleRoster.h>
#include <Message.h>
#include <string.h>

struct Pair {
	const char *en, *ja;
};

static const Pair kWords[] = {
#include "../ui/ja-renku.inc"
#include "ja.inc"
	{ NULL, NULL }
};

const char *T(const char *english) {
	static int japanese = -1;
	if (japanese < 0) {
		BMessage languages;
		const char *first = NULL;
		japanese = BLocaleRoster::Default()->GetPreferredLanguages(&languages) == B_OK
			&& languages.FindString("language", &first) == B_OK && strncmp(first, "ja", 2) == 0;
	}
	for (const Pair *p = kWords; japanese && p->en != NULL; p++) {
		if (strcmp(p->en, english) == 0) {
			return p->ja;
		}
	}
	return english;
}
