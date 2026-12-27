#include "DeskbarView.h"

#include <AppFileInfo.h>
#include <Application.h>
#include <Bitmap.h>
#include <Deskbar.h>
#include <Entry.h>
#include <File.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <Window.h>
#include <image.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../common/wgclient.h"
#include "WhiteGate.h"

extern const char *T(const char *english); /* Strings.h */

enum {
	MSG_POLL = 'dPol',
	MSG_OPEN = 'dOpn',
	MSG_PAUSE = 'dPau',
	MSG_RESUME = 'dRes'
};

/* What the icon needs of whitegated's answers, without a JSON library (gcc 2
 * has none): the text or number after "KEY":, and an array's length. */
static const char *after(const char *json, const char *key) {
	BString quoted("\"");
	quoted << key << "\":";
	const char *at = json ? strstr(json, quoted.String()) : NULL;
	return at ? at + quoted.Length() : NULL;
}

static BString text(const char *json, const char *key) {
	const char *at = after(json, key);
	if (at == NULL || *at != '"') {
		return BString();
	}
	return BString(at + 1, strcspn(at + 1, "\""));
}

static int32 count(const char *json) {
	int32 depth = 0, n = 0;
	bool quoted = false;
	for (const char *p = json ? json : ""; *p; p++) {
		if (quoted) {
			if (*p == '\\' && p[1]) {
				p++;
			} else if (*p == '"') {
				quoted = false;
			}
		} else if (*p == '"') {
			quoted = true;
		} else if (*p == '{' || *p == '[') {
			n += *p == '{' && depth == 1;
			depth++;
		} else if (*p == '}' || *p == ']') {
			depth--;
		}
	}
	return n;
}

DeskbarView::DeskbarView(BRect frame)
		: BView(frame, WG_DESKBAR_NAME, B_FOLLOW_NONE, B_WILL_DRAW) {
	_Init();
}

DeskbarView::DeskbarView(BMessage *archive) : BView(archive) {
	_Init();
}

void DeskbarView::_Init() {
	fIcon = NULL;
	fPoll = NULL;
	fPaused = false;
	fWaiting = 0;
	T("WhiteGate");
}

DeskbarView::~DeskbarView() {
	delete fIcon;
}

BArchivable *DeskbarView::Instantiate(BMessage *archive) {
	if (!validate_instantiation(archive, "DeskbarView")) {
		return NULL;
	}
	return new DeskbarView(archive);
}

status_t DeskbarView::Archive(BMessage *archive, bool deep) const {
	status_t status = BView::Archive(archive, deep);
	if (status == B_OK) {
		status = archive->AddString("add_on", WG_DESKBAR_SIGNATURE);
	}
	if (status == B_OK) {
		status = archive->AddString("class", "DeskbarView");
	}
	return status;
}

/* The icon from WhiteGate's program file. */
static BBitmap *appIcon(float size) {
	entry_ref ref;
	if (be_roster->FindApp(WG_APP_SIGNATURE, &ref) != B_OK) {
		return NULL;
	}
	BFile file(&ref, B_READ_ONLY);
	BAppFileInfo info(&file);
	BBitmap *icon = new BBitmap(BRect(0, 0, size - 1, size - 1), B_RGBA32);
	if (info.GetIcon(icon, (icon_size)(int)size) != B_OK) {
		delete icon;
		return NULL;
	}
	return icon;
}

void DeskbarView::AttachedToWindow() {
	BView::AttachedToWindow();
	AdoptParentColors();
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	fIcon = appIcon(Bounds().Height() + 1);
	BMessage poll(MSG_POLL);
	fPoll = new BMessageRunner(BMessenger(this), &poll, 3000000);
	_Poll();
}

void DeskbarView::DetachedFromWindow() {
	delete fPoll;
	fPoll = NULL;
	BView::DetachedFromWindow();
}

void DeskbarView::_Poll() {
	/* Briefly: the Deskbar waits meanwhile. */
	char *result = NULL;
	BString mode;
	bool paused = false;
	int32 waiting = 0;
	if (wg_call("GetStatus", NULL, &result, 500000) == WG_OK) {
		mode = text(result, "mode");
		const char *until = after(result, "paused_until");
		paused = until && atoll(until) > 0;
		/* Nothing can be stopped (see MainWindow): shown as a mode of its own. */
		const BString policy = text(result, "policy");
		if (mode != "off" && policy != "" && policy != "ok") {
			mode = "!";
		}
	}
	free(result);
	result = NULL;
	if (mode.Length() > 0 && wg_call("GetPending", NULL, &result, 500000) == WG_OK) {
		waiting = count(result);
	}
	free(result);
	if (mode != fMode || paused != fPaused || waiting != fWaiting) {
		fMode = mode;
		fPaused = paused;
		fWaiting = waiting;
		Invalidate();
		BString tip(T("WhiteGate"));
		tip << ": ";
		if (fMode.Length() == 0) {
			tip << T("The WhiteGate service isn't running.");
		} else if (fMode == "!") {
			tip << T("Not protecting: this system can't hold connections.");
		} else if (fMode == "off") {
			tip << T("Off");
		} else if (fPaused) {
			tip << T("Paused");
		} else if (fMode == "log") {
			tip << T("Log only");
		} else if (fMode == "hard") {
			tip << T("Strict");
		} else {
			tip << T("Protect (ask first)");
		}
		SetToolTip(tip.String());
	}
}

void DeskbarView::Draw(BRect) {
	const BRect b = Bounds();
	if (fIcon) {
		DrawBitmap(fIcon, fIcon->Bounds(), b, B_FILTER_BITMAP_BILINEAR);
	}
	/* A dot in the corner says the state: green protecting, yellow
	 * recording only or paused, red off or not running; orange while a
	 * question waits. */
	rgb_color dot;
	if (fMode.Length() == 0 || fMode == "off" || fMode == "!") {
		dot = make_color(0xd0, 0x30, 0x30);
	} else if (fWaiting > 0) {
		dot = make_color(0xf0, 0x90, 0x10);
	} else if (fPaused || fMode == "log") {
		dot = make_color(0xe8, 0xc8, 0x20);
	} else {
		dot = make_color(0x30, 0xb0, 0x40);
	}
	const float r = floorf(b.Height() / 4);
	const BPoint c(b.right - r, b.bottom - r);
	SetHighColor(make_color(0, 0, 0, 160));
	FillEllipse(c, r + 1, r + 1);
	SetHighColor(dot);
	FillEllipse(c, r, r);
}

void DeskbarView::MouseDown(BPoint where) {
	BPopUpMenu *menu = new BPopUpMenu("WhiteGate", false, false);
	menu->SetFont(be_plain_font);
	BString open(T("WhiteGate"));
	open << "…";
	menu->AddItem(new BMenuItem(open.String(), new BMessage(MSG_OPEN)));
	if (fMode.Length() > 0 && fMode != "off" && fMode != "log") {
		menu->AddSeparatorItem();
		if (fPaused) {
			menu->AddItem(new BMenuItem(T("Protect again now"), new BMessage(MSG_RESUME)));
		} else {
			menu->AddItem(new BMenuItem(T("Pause for 15 minutes"), new BMessage(MSG_PAUSE)));
		}
	}
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(T("Quit WhiteGate…"), new BMessage(MSG_QUIT_ALL)));
	menu->SetTargetForItems(this);
	ConvertToScreen(&where);
	BRect area(where.x - 2, where.y - 2, where.x + 2, where.y + 2);
	menu->Go(where, true, true, area, true);
}

void DeskbarView::MessageReceived(BMessage *message) {
	switch (message->what) {
	case MSG_POLL:
		_Poll();
		break;
	case MSG_OPEN:
		be_roster->Launch(WG_APP_SIGNATURE);
		break;
	case MSG_PAUSE:
	case MSG_RESUME: {
		char *result = NULL;
		wg_call("Pause", message->what == MSG_PAUSE ? "[900]" : "[0]", &result, 2000000);
		free(result);
		_Poll();
		break;
	}
	case MSG_QUIT_ALL:
		BMessenger(WG_APP_SIGNATURE).SendMessage(MSG_QUIT_ALL);
		break;
	default:
		BView::MessageReceived(message);
	}
}

extern "C" _EXPORT BView *instantiate_deskbar_item(float maxWidth, float maxHeight) {
	return new DeskbarView(BRect(0, 0, maxHeight - 1, maxHeight - 1));
}

#ifndef WG_DESKBAR_ADDON
void InstallDeskbarItem() {
	BDeskbar deskbar;
	if (!deskbar.IsRunning() || deskbar.HasItem(WG_DESKBAR_NAME)) {
		return;
	}
	const float height = deskbar.MaxItemHeight();
	DeskbarView view(BRect(0, 0, height - 1, height - 1));
	deskbar.AddItem(&view);
}

void RemoveDeskbarItem() {
	BDeskbar().RemoveItem(WG_DESKBAR_NAME);
}
#endif
