#include "MainWindow.h"

#include <Application.h>
#include <Box.h>
#include <Button.h>
#include <LayoutBuilder.h>
#include <Menu.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <StringView.h>
#include <TabView.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "Names.h"
#include "Pages.h"
#include "Service.h"
#include "Strings.h"
#include "WhiteGate.h"
#include "Widgets.h"

enum {
	MSG_REFRESH = 'mRef',
	MSG_REFRESH_NOW = 'mNow',
	MSG_MODE = 'mMod',
	MSG_START = 'mSta',
	MSG_CLEAR = 'mClr',
	MSG_PAGE = 'mPag',
	MSG_HELP = 'mHlp',
	MSG_AUTOSTART = 'mAut'
};

/* Tells the window when another page is chosen. */
class Tabs : public BTabView {
public:
	Tabs() : BTabView("tabs", B_WIDTH_FROM_LABEL) {}
	void Select(int32 index) override {
		BTabView::Select(index);
		if (Window()) {
			Window()->PostMessage(MSG_PAGE);
		}
	}
};

static const char *const kModes[][2] = {
	{ "off", "Off" }, { "log", "Log only" }, { "normal", "Protect (ask first)" }, { "hard", "Strict" } };

MainWindow::MainWindow()
		: BWindow(BRect(60, 60, 939, 599), T("WhiteGate"), B_DOCUMENT_WINDOW,
			B_ASYNCHRONOUS_CONTROLS),
		fSettle(NULL), fNowTimer(NULL) {
	BMenuBar *bar = new BMenuBar("menu");
	BMenu *file = new BMenu(Japanese() ? "ファイル" : "File");
	file->AddItem(new BMenuItem(T("Refresh"), new BMessage(MSG_REFRESH), 'R'));
	file->AddItem(new BMenuItem(T("Clear the record…"), new BMessage(MSG_CLEAR)));
	file->AddSeparatorItem();
	fAutostart = new BMenuItem(T("Start with the computer"), new BMessage(MSG_AUTOSTART));
	fAutostart->SetMarked(Autostart());
	file->AddItem(fAutostart);
	file->AddSeparatorItem();
	/* Closing the window leaves the program, which asks (B_SINGLE_LAUNCH). */
	file->AddItem(new BMenuItem(T("Close"), new BMessage(B_QUIT_REQUESTED), 'W'));
	BMenuItem *quit = new BMenuItem(T("Quit WhiteGate…"), new BMessage(MSG_QUIT_ALL), 'Q');
	quit->SetTarget(be_app);
	file->AddItem(quit);
	bar->AddItem(file);
	BMenu *help = new BMenu(Japanese() ? "ヘルプ" : "Help");
	help->AddItem(new BMenuItem(Japanese() ? "WhiteGate のヘルプ" : "WhiteGate Help", new BMessage(MSG_HELP)));
	bar->AddItem(help);

	fBannerTitle = new Paragraph("title", "", true);
	fBannerText = new Paragraph("text", "");
	BPopUpMenu *modes = new BPopUpMenu("");
	modes->SetRadioMode(true);
	modes->SetLabelFromMarked(true);
	for (const auto &m : kModes) {
		BMessage *msg = new BMessage(MSG_MODE);
		msg->AddString("mode", m[0]);
		modes->AddItem(new BMenuItem(T(m[1]), msg));
	}
	fMode = new BMenuField("mode", T("Mode:"), modes);
	fStart = new BButton(T("Start protecting…"), new BMessage(MSG_START));
	/* As the Debian version's: a picture of the state, what it means, and
	 * the mode at the right (with the one step to take from log mode). */
	fIcon = new IconView(StatusBitmap("info", 20), 20);
	BBox *banner = new BBox("banner");
	BGroupView *inside = new BGroupView(B_HORIZONTAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(inside)
		.SetInsets(B_USE_SMALL_INSETS)
		.AddGroup(B_VERTICAL, 0, 0)
			.Add(fIcon)
			.AddGlue()
		.End()
		.AddGroup(B_VERTICAL, B_USE_HALF_ITEM_SPACING, 1)
			.Add(fBannerTitle)
			.Add(fBannerText)
			.AddGlue()
		.End()
		.AddGroup(B_VERTICAL, B_USE_SMALL_SPACING, 0)
			.Add(fMode)
			.Add(fStart)
			.AddGlue()
		.End();
	banner->AddChild(inside);
	banner->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	fTabs = new Tabs;
	fApps = new LogPage("app");
	fSystem = new LogPage("system");
	fNow = new NowPage;
	fListen = new ListenPage;
	fBlocked = new BlockedPage;
	fRules = new RulesPage;
	fAdblock = new AdblockPage;
	fTabs->AddTab(fApps);
	fTabs->AddTab(fSystem);
	fTabs->AddTab(fNow);
	fTabs->AddTab(fListen);
	fTabs->AddTab(fBlocked);
	fTabs->AddTab(fRules);
	fTabs->AddTab(fAdblock);
	fTabs->SetBorder(B_NO_BORDER);
	fStatus = new BStringView("status", "");

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(bar)
		.AddGroup(B_VERTICAL, B_USE_SMALL_SPACING)
			.SetInsets(B_USE_SMALL_INSETS)
			.Add(banner, 0)
			.Add(fTabs, 1)
			.Add(fStatus, 0)
		.End();
	SetSizeLimits(640, 4000, 420, 4000);
	SetNamesListener(BMessenger(this));
	_Refresh();
}

MainWindow::~MainWindow() {
	delete fSettle;
	delete fNowTimer;
}

void MainWindow::ShowPage(const char *page) {
	const char *const pages[] = { "apps", "system", "now", "listen", "blocked", "rules", "adblock" };
	for (int32 i = 0; i < 7; i++) {
		if (page && strcmp(page, pages[i]) == 0) {
			fTabs->Select(i);
		}
	}
}

void MainWindow::_Refresh() {
	Json status = Get("GetStatus");
	JsonObject *s = status.Object();
	if (!s) {
		fModeNow = "";
		SetParagraph(fBannerTitle, T("The WhiteGate service isn't running."));
		SetParagraph(fBannerText, T("It is started again in a moment. If it isn't, quit WhiteGate and open it again."));
		fIcon->SetBitmap(StatusBitmap("stop", 20));
		fMode->SetEnabled(false);
		return;
	}
	fMode->SetEnabled(true);
	fModeNow = Str(s, "mode");
	for (int32 i = 0; i < fMode->Menu()->CountItems(); i++) {
		BMenuItem *item = fMode->Menu()->ItemAt(i);
		if (fModeNow == item->Message()->GetString("mode", "")) {
			item->SetMarked(true);
		}
	}
	const bool log = fModeNow == "log";
	SetVisible(fStart, log);
	const int64 paused = Int(s, "paused_until");
	/* The kernel can't hold connections (no network/policy module, or
	 * another firewall decides): nothing is stopped, whatever the mode. */
	const BString policy = Str(s, "policy");
	if (fModeNow != "off" && !policy.IsEmpty() && policy != "ok") {
		SetVisible(fStart, false);
		fIcon->SetBitmap(StatusBitmap("warn", 20));
		SetParagraph(fBannerTitle, T("Not protecting: this system can't hold connections, so WhiteGate stops nothing."));
		SetParagraph(fBannerText, policy == "missing"
			? T("This RenkuOS lacks the network policy module (network/policy) WhiteGate needs. Update RenkuOS to a version that has it.")
			: policy == "busy" ? T("Another firewall is in charge of connections. Stop it to use WhiteGate.")
			: T("WhiteGate couldn't take charge of connections. Restart the computer."));
	} else if (fModeNow == "off") {
		fIcon->SetBitmap(StatusBitmap("stop", 20));
		SetParagraph(fBannerTitle, T("WhiteGate is off: nothing is checked or recorded."));
		SetParagraph(fBannerText, T("Choose a mode to turn it on again."));
	} else if (paused) {
		const time_t t = (time_t)paused;
		struct tm at;
		localtime_r(&t, &at);
		char hm[16];
		strftime(hm, sizeof(hm), "%H:%M", &at);
		fIcon->SetBitmap(StatusBitmap("warn", 20));
		SetParagraph(fBannerTitle, Fmt(T("Paused until %1: nothing is stopped meanwhile."), hm));
		SetParagraph(fBannerText, T("Protection starts again by itself (or: whitegatectl resume)."));
	} else if (log) {
		fIcon->SetBitmap(StatusBitmap("info", 20));
		SetParagraph(fBannerTitle, T("Log mode: recording only, nothing is blocked. Use the computer as usual for a while."));
		SetParagraph(fBannerText, T("Open the apps you use and check for software updates once. You can choose later what to allow."));
	} else if (fModeNow == "hard") {
		fIcon->SetBitmap(StatusBitmap("warn", 20));
		SetParagraph(fBannerTitle, T("Strict: only what is allowed can connect. Nothing is asked."));
		SetParagraph(fBannerText, T("Allow a new app here before using it."));
	} else {
		fIcon->SetBitmap(StatusBitmap("ok", 20));
		SetParagraph(fBannerTitle, T("Protecting: anything not allowed is asked about before it connects."));
		SetParagraph(fBannerText, T("Change what is allowed in Apps, System and Open to Others."));
	}
	const Json records = Get("GetLog");
	const Json rules = Get("GetRules");
	fApps->SetRecords(records, rules);
	fSystem->SetRecords(records, rules);
	fBlocked->SetRecords(records);
	fRules->SetRules(rules, records);
	fAdblock->SetState(Get("GetAdblock"), fModeNow.String());
	if (fTabs->Selection() == 3) {
		fListen->SetListeners(Get("GetListeners"), rules);
	}
	fStatus->SetText((BString(T("Recording since")) << ": " << When(Int(s, "since"))).String());
}

void MainWindow::_RefreshNow() {
	const Json now = Get("GetConnections");
	if (getenv("WG_DEBUG")) {
		fprintf(stderr, "now: %u connections\n", Len(now.Array()));
	}
	fNow->SetConnections(now);
}

/* "Now" is asked for while it is shown. */
void MainWindow::_PageChanged() {
	if (getenv("WG_DEBUG")) {
		fprintf(stderr, "page %d\n", (int)fTabs->Selection());
	}
	delete fNowTimer;
	fNowTimer = NULL;
	if (fTabs->Selection() == 2) {
		_RefreshNow();
		BMessage now(MSG_REFRESH_NOW);
		fNowTimer = new BMessageRunner(BMessenger(this), &now, 3000000);
	} else if (fTabs->Selection() == 3) {
		fListen->SetListeners(Get("GetListeners"), Get("GetRules"));
	}
}

void MainWindow::_ClearLog() {
	if (!Confirm(T("Clear everything WhiteGate has recorded so far?"), T("Clear"), true)) {
		return;
	}
	const BString error = Change("ClearLog", "[]");
	if (!error.IsEmpty()) {
		Warn(BString(T("The record couldn't be cleared:")) << "\n" << error);
	}
	_Refresh();
}

/* From log mode the rules are made from the record first; between the
 * protecting modes, or back to log mode, it just changes. */
void MainWindow::_ModeChosen(const char *mode) {
	const BString was = fModeNow;
	if (was == mode) {
		return;
	}
	BString error;
	if (strcmp(mode, "off") == 0) {
		BString ask(T("Turn WhiteGate off?"));
		ask << "\n\n" << T("Every program can then connect anywhere, and nothing is recorded.");
		if (Confirm(ask, T("Turn off"), true)) {
			error = Change("SetEnabled", "[false]");
		}
	} else if (was == "log") {
		_StartProtecting();
		return;
	} else {
		bool go = true;
		if (strcmp(mode, "log") == 0) {
			BString ask(T("Stop protecting and only record again?"));
			ask << "\n\n" << T("Nothing will be blocked until protection is started again.");
			go = Confirm(ask, T("Record only"));
		}
		if (go) {
			error = Change("SetMode", BString("[") << Quote(mode) << "]");
		}
	}
	if (!error.IsEmpty()) {
		Warn(BString(T("The setting couldn't be changed:")) << "\n" << error);
	}
	_Refresh();
}

void MainWindow::_StartProtecting() {
	BMenuItem *marked = fMode->Menu()->FindMarked();
	BString mode = marked ? marked->Message()->GetString("mode", "normal") : "normal";
	if (mode == "log" || mode == "off") {
		mode = "normal";
	}
	BString ask(T("Start protecting with what was recorded?"));
	ask << "\n\n" << T("The apps and system programs in the record are allowed as they were used. A new app that tries to connect is asked about first. Services others could reach stay as they were used; the rest ask first, and new ones are refused.");
	if (Confirm(ask, T("Start"))) {
		const BString error = Change("StartProtection", BString("[") << Quote(mode.String()) << "]");
		if (!error.IsEmpty()) {
			Warn(BString(T("The setting couldn't be changed:")) << "\n" << error);
		}
	}
	_Refresh();
}

void MainWindow::MessageReceived(BMessage *message) {
	switch (message->what) {
	case MSG_CHANGED:
		/* The record changes often while apps start: once a second at most. */
		if (!fSettle) {
			BMessage refresh(MSG_REFRESH);
			fSettle = new BMessageRunner(BMessenger(this), &refresh, 1000000, 1);
		}
		break;
	case MSG_REFRESH:
		delete fSettle;
		fSettle = NULL;
		_Refresh();
		break;
	case MSG_REFRESH_NOW:
		_RefreshNow();
		break;
	case MSG_PAGE:
		_PageChanged();
		break;
	case MSG_MODE:
		_ModeChosen(message->GetString("mode", ""));
		break;
	case MSG_START:
		_StartProtecting();
		break;
	case MSG_AUTOSTART:
		if (!SetAutostart(!Autostart())) {
			Warn(T("The setting couldn't be changed:"));
		}
		fAutostart->SetMarked(Autostart());
		break;
	case MSG_CLEAR:
		_ClearLog();
		break;
	case MSG_HELP: {
		/* The project's page explains it, as in the Debian version. */
		const char *url = Japanese() ? "https://github.com/wainohito/whitegate#renkuos"
			: "https://github.com/wainohito/whitegate/blob/main/README.en.md#renkuos";
		const char *args[] = { url, NULL };
		be_roster->Launch("application/x-vnd.Be.URL.https", 1, (char **)args);
		break;
	}
	case MSG_SHOW_MAIN:
		ShowPage(message->GetString("page", NULL));
		fAutostart->SetMarked(Autostart());
		if (IsHidden()) {
			Show();
		}
		Activate();
		_Refresh();
		break;
	default:
		BWindow::MessageReceived(message);
	}
}

/* Closing hides it: the program stays, to ask about connections. */
bool MainWindow::QuitRequested() {
	if (gQuitting) {
		return true;
	}
	if (!IsHidden()) {
		Hide();
	}
	delete fNowTimer;
	fNowTimer = NULL;
	return false;
}
