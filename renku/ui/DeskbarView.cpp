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

#include "Json.h"
#include "../common/wgclient.h"
#include "Strings.h"
#include "WhiteGate.h"

enum {
	MSG_POLL = 'dPol',
	MSG_OPEN = 'dOpn',
	MSG_PAUSE = 'dPau',
	MSG_RESUME = 'dRes'
};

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
		status = archive->AddString("add_on", WG_APP_SIGNATURE);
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
		Json s(result);
		mode = Str(s.Object(), "mode");
		paused = Int(s.Object(), "paused_until") > 0;
		/* Nothing can be stopped (see MainWindow): shown as a mode of its own. */
		const char *policy = Str(s.Object(), "policy");
		if (mode != "off" && *policy && strcmp(policy, "ok") != 0) {
			mode = "!";
		}
	}
	free(result);
	result = NULL;
	if (!mode.IsEmpty() && wg_call("GetPending", NULL, &result, 500000) == WG_OK) {
		Json p(result);
		waiting = (int32)Len(p.Array());
	}
	free(result);
	if (mode != fMode || paused != fPaused || waiting != fWaiting) {
		fMode = mode;
		fPaused = paused;
		fWaiting = waiting;
		Invalidate();
		BString tip(T("WhiteGate"));
		tip << ": ";
		if (fMode.IsEmpty()) {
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
	if (fMode.IsEmpty() || fMode == "off" || fMode == "!") {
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
	if (!fMode.IsEmpty() && fMode != "off" && fMode != "log") {
		menu->AddSeparatorItem();
		if (fPaused) {
			menu->AddItem(new BMenuItem(T("Protect again now"), new BMessage(MSG_RESUME)));
		} else {
			menu->AddItem(new BMenuItem(T("Pause for 15 minutes"), new BMessage(MSG_PAUSE)));
		}
	}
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
		Change("Pause", "[900]");
		_Poll();
		break;
	case MSG_RESUME:
		Change("Pause", "[0]");
		_Poll();
		break;
	default:
		BView::MessageReceived(message);
	}
}

extern "C" _EXPORT BView *instantiate_deskbar_item(float maxWidth, float maxHeight) {
	return new DeskbarView(BRect(0, 0, maxHeight - 1, maxHeight - 1));
}

void InstallDeskbarItem() {
	BDeskbar deskbar;
	if (deskbar.HasItem(WG_DESKBAR_NAME)) {
		return;
	}
	app_info info;
	if (be_app->GetAppInfo(&info) == B_OK) {
		deskbar.AddItem(&info.ref);
	}
}
