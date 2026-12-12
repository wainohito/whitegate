/* The main window's pages. */
#ifndef WG_PAGES_H
#define WG_PAGES_H

#include <GroupView.h>
#include <String.h>

#include <vector>

#include "Json.h"

class BButton;
class BCheckBox;
class BTabView;
class BColumnListView;
class BMenuField;
class BRadioButton;
class BStringView;
class Paragraph;

/* What the apps (or the system's programs) talked to: programs on the
 * left; on the right, the places the chosen one talked to, those reached
 * within a few seconds of each other (a web page and what it loaded)
 * under one row. */
class LogPage : public BGroupView {
public:
	/* KIND: "app" or "system". */
	explicit LogPage(const char *kind);
	void SetRecords(const Json &log, const Json &rules);
	void AttachedToWindow() override;
	void MessageReceived(BMessage *message) override;
private:
	void _ShowProgram();
	void _ShowRule();
	void _RuleChosen();
	void _ShowDetails();
	BString fKind;
	Json fLog, fRules;
	std::vector<JsonObject *> fRecords;
	BString fApp;
	BStringView *fEmpty;
	BColumnListView *fPrograms;
	BColumnListView *fPlaces;
	Paragraph *fAbout;
	BGroupView *fRuleRow;
	BMenuField *fNet;
	BCheckBox *fAskEach;
	BButton *fDetails;
	std::vector<JsonObject *> fRows;		/* the chosen program's places */
	std::vector<std::vector<size_t>> fGroups;	/* those reached together */
};

/* The connections open right now, by app or by place. */
class NowPage : public BGroupView {
public:
	NowPage();
	void SetConnections(const Json &all);
	void AttachedToWindow() override;
	void MessageReceived(BMessage *message) override;
private:
	void _Fill();
	Json fAll;
	BRadioButton *fByApp;
	BRadioButton *fByPlace;
	BColumnListView *fList;
};

/* Services waiting for connections, and whom each accepts. */
class ListenRow;

class ListenPage : public BGroupView {
public:
	ListenPage();
	void SetListeners(const Json &all, const Json &rules);
	void AttachedToWindow() override;
	void MessageReceived(BMessage *message) override;
private:
	ListenRow *_Row(const char *key);
	BColumnListView *fList;
};

/* Connections WhiteGate refused; one can be allowed from here. */
class BlockedPage : public BGroupView {
public:
	BlockedPage();
	void SetRecords(const Json &log);
	void AttachedToWindow() override;
	void MessageReceived(BMessage *message) override;
private:
	void _Allow();
	Json fLog;
	std::vector<JsonObject *> fRows;
	BColumnListView *fList;
	Paragraph *fNote;
	BButton *fAllow;
};

/* What is allowed and what is refused; a line removed is decided again. */
class RulesPage : public BGroupView {
public:
	RulesPage();
	void SetRules(const Json &rules, const Json &log);
	void AttachedToWindow() override;
	void MessageReceived(BMessage *message) override;
private:
	BColumnListView *fList;
	BButton *fRemove;
};

/* Blocking ad and tracker sites by public filter lists. */
class AdblockPage : public BGroupView {
public:
	AdblockPage();
	void SetState(const Json &state, const char *mode);
	void AttachedToWindow() override;
	void MessageReceived(BMessage *message) override;
private:
	void _Change(const BString &json);
	Json fState;
	BCheckBox *fOn;
	Paragraph *fNote;
	BStringView *fSummary;
	BTabView *fTabs;
	BColumnListView *fLists;
	BButton *fUse;
	BButton *fRemove;
	BButton *fUpdate;
	BColumnListView *fSites;
	BButton *fLet;
	BString fMode;
};

#endif
