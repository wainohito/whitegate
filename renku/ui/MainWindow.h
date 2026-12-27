/* WhiteGate's window: the mode, and what programs did and may do. */
#ifndef WG_MAIN_WINDOW_H
#define WG_MAIN_WINDOW_H

#include <String.h>
#include <Window.h>

class BButton;
class BMenuField;
class BMenuItem;
class BMessageRunner;
class BStringView;
class BTabView;
class IconView;
class Paragraph;
class AdblockPage;
class BlockedPage;
class ListenPage;
class RulesPage;
class LogPage;
class NowPage;

class MainWindow : public BWindow {
public:
	MainWindow();
	~MainWindow() override;
	/* PAGE: apps, system, now, listen, blocked, rules or adblock. */
	void ShowPage(const char *page);
	void MessageReceived(BMessage *message) override;
	bool QuitRequested() override;
private:
	void _Refresh();
	void _RefreshNow();
	void _PageChanged();
	void _ModeChosen(const char *mode);
	void _StartProtecting();
	void _ClearLog();
	IconView *fIcon;
	Paragraph *fBannerTitle;
	Paragraph *fBannerText;
	BMenuField *fMode;
	BMenuItem *fAutostart;
	BButton *fStart;
	BTabView *fTabs;
	LogPage *fApps;
	LogPage *fSystem;
	NowPage *fNow;
	ListenPage *fListen;
	BlockedPage *fBlocked;
	RulesPage *fRules;
	AdblockPage *fAdblock;
	BStringView *fStatus;
	BMessageRunner *fSettle;
	BMessageRunner *fNowTimer;
	BString fModeNow;
};

#endif
