#include "Pages.h"

#include <Button.h>
#include <CheckBox.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <ControlLook.h>
#include <Messenger.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <RadioButton.h>
#include <SplitView.h>
#include <StringView.h>
#include <TabView.h>
#include <Window.h>
#include <strings.h>
#include <string.h>

#include <algorithm>
#include <initializer_list>
#include <map>
#include <string>

#include "Dialogs.h"
#include "Icons.h"
#include "Strings.h"
#include "Widgets.h"

enum {
	MSG_PROGRAM = 'pPrg',
	MSG_NET = 'pNet',
	MSG_ASK_EACH = 'pAsk',
	MSG_GROUPING = 'pGrp',
	MSG_LISTENER = 'pLsn',
	MSG_ACCEPT = 'pAcc',
	MSG_ACCEPT_MENU = 'pAcM',
	MSG_DETAILS = 'pDet',
	MSG_PLACE = 'pPlc'
};

/* Places first reached within this many seconds of the one before belong
 * to the same moment: a page and the images, fonts and ads it loads. */
static const int64 TOGETHER_SECS = 3;

/* A row that remembers what it stands for. */
class KeyRow : public BRow {
public:
	explicit KeyRow(const BString &key, float height = 20) : BRow(height), fKey(key) {}
	const BString &Key() const { return fKey; }
	int32 index = -1;
	int32 group = -1;
	bool network = false;
private:
	BString fKey;
};

static BColumnListView *makeList(const char *name) {
	BColumnListView *l = new BColumnListView(name, B_NAVIGABLE, B_FANCY_BORDER, true);
	l->SetSortingEnabled(false);
	l->SetSelectionMode(B_SINGLE_SELECTION_LIST);
	return l;
}

/* A row with every field there, empty (a field can't be set past the
 * last one there); ICON: the first is a picture. */
template <class R>
static R *blank(R *row, int32 fields, bool icon) {
	for (int32 i = 0; i < fields; i++) {
		if (i == 0 && icon) {
			row->SetField(new BBitmapField(NULL), 0);
		} else {
			row->SetField(new BStringField(""), i);
		}
	}
	return row;
}

static void text(BRow *row, int32 field, const BString &s) {
	row->SetField(new BStringField(s.String()), field);
}

static BMenuField *choices(const char *name, const char *label, uint32 what,
		const std::vector<std::pair<const char *, const char *>> &items) {
	BPopUpMenu *menu = new BPopUpMenu("");
	menu->SetRadioMode(true);
	menu->SetLabelFromMarked(true);
	for (const auto &i : items) {
		BMessage *m = new BMessage(what);
		m->AddString("value", i.first);
		menu->AddItem(new BMenuItem(i.second, m));
	}
	return new BMenuField(name, label, menu);
}

static void choose(BMenuField *field, const char *value) {
	BMenu *menu = field->Menu();
	for (int32 i = 0; i < menu->CountItems(); i++) {
		BMenuItem *item = menu->ItemAt(i);
		if (strcmp(item->Message()->GetString("value", ""), value) == 0) {
			item->SetMarked(true);
			return;
		}
	}
}

static const char *chosen(BMenuField *field) {
	BMenuItem *item = field->Menu()->FindMarked();
	return item ? item->Message()->GetString("value", "") : "";
}

static void changed(const BString &error) {
	if (!error.IsEmpty()) {
		Warn(BString(T("The setting couldn't be changed:")) << "\n" << error);
	}
}

/* What a program may do, in a word for the list. */
static BString ruleWord(JsonObject *rules, const char *app, const char *package) {
	JsonObject *rule = RuleFor(rules, "apps", app, package);
	if (!rule) {
		return *app == '(' ? "" : T("Not set");
	}
	const char *net = Str(rule, "net");
	return strcmp(net, "none") == 0 ? T("No network") : strcmp(net, "lan") == 0 ? T("LAN only") : T("Internet");
}

/* ---- Apps, System ---- */

LogPage::LogPage(const char *kind)
		: BGroupView(strcmp(kind, "app") == 0 ? T("Apps") : T("System"), B_VERTICAL, B_USE_SMALL_SPACING),
		fKind(kind) {
	fEmpty = new BStringView("empty", T("No records yet. Use the computer for a while and they appear here."));
	fPrograms = makeList("programs");
	fPrograms->AddColumn(new BBitmapColumn("", 22, 22, 22, B_ALIGN_CENTER), 0);
	/* As the Debian version's: the three columns fit the list's width. */
	fPrograms->AddColumn(new BStringColumn(fKind == "app" ? T("App") : T("Program"), 110, 60, 600,
		B_TRUNCATE_END), 1);
	fPrograms->AddColumn(new BStringColumn(T("Allowed"), 68, 40, 200, B_TRUNCATE_END), 2);
	fPrograms->AddColumn(new BStringColumn(T("Talked to"), 40, 30, 120, B_TRUNCATE_END,
		B_ALIGN_RIGHT), 3);
	fPrograms->SetSelectionMessage(new BMessage(MSG_PROGRAM));

	fAbout = new Paragraph("about", T("Choose an app on the left to see where it talked to."));
	fNet = choices("net", T("May talk to:"), MSG_NET, {
		{ "internet", T("The Internet and the local network") },
		{ "lan", T("The local network only") },
		{ "none", T("Nothing (blocked)") },
		{ "", T("Not set yet (asks first)") } });
	fAskEach = new BCheckBox(T("Ask before each new place"), new BMessage(MSG_ASK_EACH));
	fRuleRow = new BGroupView(B_HORIZONTAL);
	BLayoutBuilder::Group<>(fRuleRow).Add(fNet).Add(fAskEach).AddGlue();

	fPlaces = makeList("places");
	const char *heads[] = { T("Place"), T("Where"), T("For"), T("Direction"), T("Times"), T("Last") };
	const float widths[] = { 160, 96, 136, 50, 60, 100 };
	for (int c = 0; c < 6; c++) {
		fPlaces->AddColumn(new BStringColumn(heads[c], widths[c], 30, 800, B_TRUNCATE_END,
			c == 4 ? B_ALIGN_RIGHT : B_ALIGN_LEFT), c);
	}

	fPrograms->SetExplicitMinSize(BSize(270, B_SIZE_UNSET));
	fPlaces->SetInvocationMessage(new BMessage(MSG_DETAILS));
	fPlaces->SetSelectionMessage(new BMessage(MSG_PLACE));
	fDetails = new BButton(T("Details…"), new BMessage(MSG_DETAILS));
	fDetails->SetEnabled(false);
	BStringView *hint = new BStringView(NULL, T("Double-click a place for its details."));
	BFont small(be_plain_font);
	small.SetSize(small.Size() * 0.9);
	hint->SetFont(&small);
	BSplitView *split = new BSplitView(B_HORIZONTAL);
	BLayoutBuilder::Split<>(split)
		.Add(fPrograms, 2)
		.AddGroup(B_VERTICAL, B_USE_SMALL_SPACING, 5)
			.Add(fAbout)
			.Add(fRuleRow)
			.Add(fPlaces)
			.AddGroup(B_HORIZONTAL)
				.Add(hint)
				.AddGlue()
				.Add(fDetails)
			.End()
		.End();
	BLayoutBuilder::Group<>(this)
		.SetInsets(B_USE_SMALL_INSETS)
		.Add(fEmpty)
		.Add(split);
}

void LogPage::AttachedToWindow() {
	BGroupView::AttachedToWindow();
	fPrograms->SetTarget(this);
	fPlaces->SetTarget(this);
	fDetails->SetTarget(this);
	fNet->Menu()->SetTargetForItems(this);
	fAskEach->SetTarget(this);
}

static bool belongs(JsonObject *r, const BString &kind) {
	const char *k = Str(r, "kind");
	if (kind == "app") {
		return strcmp(k, "app") == 0 || strcmp(k, "unknown") == 0;
	}
	return strcmp(k, "system") == 0 || strcmp(k, "none") == 0;
}

void LogPage::SetRecords(const Json &log, const Json &rules) {
	fLog = log;
	fRules = rules;
	fRecords.clear();
	JsonArray *all = log.Array();
	for (guint i = 0; i < Len(all); i++) {
		if (JsonObject *r = At(all, i); r && belongs(r, fKind)) {
			fRecords.push_back(r);
		}
	}
	struct Program {
		JsonObject *first = NULL;
		int places = 0;
		int64 last = 0;
	};
	std::map<std::string, Program> programs;
	for (JsonObject *r : fRecords) {
		Program &p = programs[Str(r, "app")];
		if (!p.first) {
			p.first = r;
		}
		p.places++;
		p.last = std::max(p.last, Int(r, "last"));
	}
	std::vector<std::pair<std::string, Program>> sorted(programs.begin(), programs.end());
	std::sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) {
		return a.second.last > b.second.last;
	});
	const BString keep = fApp;
	fPrograms->Clear();
	KeyRow *select = NULL;
	for (const auto &p : sorted) {
		KeyRow *row = blank(new KeyRow(p.first.c_str()), 4, true);
		JsonObject *r = p.second.first;
		row->SetField(new BBitmapField(ProgramIcon(r, B_MINI_ICON)), 0);
		text(row, 1, ProgramName(r));
		text(row, 2, ruleWord(rules.Object(), Str(r, "app"), Str(r, "package")));
		BString n;
		n << p.second.places;
		text(row, 3, n);
		fPrograms->AddRow(row);
		if (keep == p.first.c_str()) {
			select = row;
		}
	}
	SetVisible(fEmpty, sorted.empty());
	if (!select && fPrograms->CountRows() > 0) {
		select = (KeyRow *)fPrograms->RowAt(0);
	}
	if (select) {
		fPrograms->AddToSelection(select);
		fPrograms->ScrollTo(select);
	}
	_ShowProgram();
}

static void fillPlace(BRow *row, JsonObject *r) {
	text(row, 0, PlaceName(r));
	text(row, 1, PlaceOf(r));
	text(row, 2, UseOf(r));
	text(row, 3, strcmp(Str(r, "dir"), "in") == 0 ? T("In") : T("Out"));
	const int64 blocked = Int(r, "blocked"), count = Int(r, "count");
	/* Refused ones say so: "Blocked 3". */
	BString times;
	if (blocked && count) {
		times << count << " / " << T("Blocked") << " " << blocked;
	} else if (blocked) {
		times << T("Blocked") << " " << blocked;
	} else {
		times << count;
	}
	text(row, 4, times);
	text(row, 5, When(std::max(Int(r, "last"), Int(r, "last_blocked"))));
}

void LogPage::_ShowProgram() {
	fPlaces->Clear();
	fRows.clear();
	fGroups.clear();
	fDetails->SetEnabled(false);
	KeyRow *current = (KeyRow *)fPrograms->CurrentSelection();
	if (!current) {
		fApp = "";
		SetParagraph(fAbout, T("Choose an app on the left to see where it talked to."));
		SetVisible(fRuleRow, false);
		return;
	}
	fApp = current->Key();
	std::vector<JsonObject *> &rows = fRows;
	rows.clear();
	for (JsonObject *r : fRecords) {
		if (fApp == Str(r, "app")) {
			rows.push_back(r);
		}
	}
	/* In the order first reached, so each moment's places stay together. */
	std::stable_sort(rows.begin(), rows.end(), [](JsonObject *a, JsonObject *b) {
		return Int(a, "first") < Int(b, "first");
	});
	if (!rows.empty()) {
		JsonObject *r = rows.front();
		BString about = ProgramName(r);
		if (*Str(r, "exe")) {
			about << "\n" << Str(r, "exe");
		}
		if (*Str(r, "package")) {
			about << "   (" << T("Package") << ": " << Str(r, "package") << ")";
		}
		SetParagraph(fAbout, about);
	}
	_ShowRule();
	/* Moments: a place, and the ones first reached a few seconds after. */
	std::vector<std::vector<size_t>> &groups = fGroups;
	int64 start = -1000000;
	for (size_t i = 0; i < rows.size(); i++) {
		const int64 t = Int(rows[i], "first");
		if (groups.empty() || t - start > TOGETHER_SECS || strcmp(Str(rows[i], "dir"), "in") == 0) {
			groups.push_back({ i });
		} else {
			groups.back().push_back(i);
		}
		start = t; /* a page that keeps loading stays one moment */
	}
	/* Newest moment first; a moment of several places is a row of its own
	 * ("07:39:12  www.example.com and 24 more"), its places under it. */
	for (size_t g = groups.size(); g-- > 0;) {
		const std::vector<size_t> &group = groups[g];
		KeyRow *parent = NULL;
		if (group.size() > 1) {
			JsonObject *first = rows[group.front()];
			parent = blank(new KeyRow(""), 6, false);
			const time_t t = (time_t)Int(first, "first");
			struct tm at;
			localtime_r(&t, &at);
			char hms[16];
			strftime(hms, sizeof(hms), "%H:%M:%S", &at);
			BString more, title;
			more << (int32)(group.size() - 1);
			title << hms << "  " << PlaceName(first) << " "
				<< Fmt(Japanese() ? "ほか %1 か所" : "and %1 more", more);
			text(parent, 0, title);
			text(parent, 2, UseOf(first));
			text(parent, 5, When(Int(first, "first")));
			fPlaces->AddRow(parent);
		}
		for (size_t k : group) {
			KeyRow *row = blank(new KeyRow(""), 6, false);
			row->index = (int32)k;
			row->group = (int32)g;
			fillPlace(row, rows[k]);
			fPlaces->AddRow(row, parent);
		}
	}
}

/* A record of its own, for a window with its own thread. */
static Json copyOf(JsonObject *o) {
	JsonNode *n = json_node_init_object(json_node_alloc(), o);
	const Json copy(ToString(n).String());
	json_node_unref(n);
	return copy;
}

void LogPage::_ShowDetails() {
	KeyRow *row = (KeyRow *)fPlaces->CurrentSelection();
	if (!row || row->index < 0 || row->index >= (int32)fRows.size()) {
		return; /* a moment: the list opens and closes it itself */
	}
	std::vector<Json> together;
	if (row->group >= 0 && row->group < (int32)fGroups.size()) {
		for (size_t k : fGroups[row->group]) {
			together.push_back(copyOf(fRows[k]));
		}
	}
	(new DetailWindow(copyOf(fRows[row->index]), together))->Show();
}

void LogPage::_ShowRule() {
	/* Stand-ins (name lookups, closed ports) have no rule of their own. */
	SetVisible(fRuleRow, !fApp.StartsWith("("));
	const char *package = "";
	for (JsonObject *r : fRecords) {
		if (fApp == Str(r, "app")) {
			package = Str(r, "package");
			break;
		}
	}
	JsonObject *rule = RuleFor(fRules.Object(), "apps", fApp.String(), package);
	const char *net = rule ? (*Str(rule, "net") ? Str(rule, "net") : "internet") : "";
	choose(fNet, net);
	fAskEach->SetValue(Bool(rule, "ask") ? B_CONTROL_ON : B_CONTROL_OFF);
	fAskEach->SetEnabled(strcmp(net, "internet") == 0);
}

void LogPage::_RuleChosen() {
	const char *net = chosen(fNet);
	BString args;
	if (!*net) {
		args << "[" << Quote(fApp.String()) << "]";
		changed(Change("ForgetRule", args));
	} else {
		BString rule;
		rule.SetToFormat("{\"net\":\"%s\",\"ask\":%s}", net,
			strcmp(net, "internet") == 0 && fAskEach->Value() == B_CONTROL_ON ? "true" : "false");
		args << "[" << Quote(fApp.String()) << "," << Quote(rule.String()) << "]";
		changed(Change("SetAppRule", args));
	}
	fAskEach->SetEnabled(strcmp(net, "internet") == 0);
}

void LogPage::MessageReceived(BMessage *message) {
	switch (message->what) {
	case MSG_PROGRAM:
		if (KeyRow *row = (KeyRow *)fPrograms->CurrentSelection(); !row || row->Key() != fApp) {
			_ShowProgram();
		}
		break;
	case MSG_NET:
	case MSG_ASK_EACH:
		_RuleChosen();
		break;
	case MSG_PLACE: {
		KeyRow *row = (KeyRow *)fPlaces->CurrentSelection();
		fDetails->SetEnabled(row && row->index >= 0);
		break;
	}
	case MSG_DETAILS:
		_ShowDetails();
		break;
	default:
		BGroupView::MessageReceived(message);
	}
}

/* ---- Now ---- */

NowPage::NowPage() : BGroupView(T("Now"), B_VERTICAL, B_USE_SMALL_SPACING) {
	fByApp = new BRadioButton(T("By app"), new BMessage(MSG_GROUPING));
	fByPlace = new BRadioButton(T("By place"), new BMessage(MSG_GROUPING));
	fByApp->SetValue(B_CONTROL_ON);
	fList = makeList("now");
	fList->AddColumn(new BBitmapColumn("", 22, 22, 22, B_ALIGN_CENTER), 0);
	fList->AddColumn(new BStringColumn(T("App"), 300, 60, 800, B_TRUNCATE_END), 1);
	fList->AddColumn(new BStringColumn(T("Where"), 150, 40, 400, B_TRUNCATE_END), 2);
	fList->AddColumn(new BStringColumn(T("For"), 180, 40, 400, B_TRUNCATE_END), 3);
	BLayoutBuilder::Group<>(this)
		.SetInsets(B_USE_SMALL_INSETS)
		.AddGroup(B_HORIZONTAL)
			.Add(new BStringView(NULL, T("Connections open right now.")))
			.AddGlue()
			.Add(fByApp)
			.Add(fByPlace)
		.End()
		.Add(fList);
}

void NowPage::AttachedToWindow() {
	BGroupView::AttachedToWindow();
	fByApp->SetTarget(this);
	fByPlace->SetTarget(this);
}

void NowPage::SetConnections(const Json &all) {
	fAll = all;
	_Fill();
}

void NowPage::_Fill() {
	const bool byApp = fByApp->Value() == B_CONTROL_ON;
	/* Kept closed what the person closed. */
	std::map<std::string, bool> closed;
	for (int32 i = 0; i < fList->CountRows(); i++) {
		KeyRow *g = (KeyRow *)fList->RowAt(i);
		closed[g->Key().String()] = !g->IsExpanded();
	}
	fList->Clear();
	((BTitledColumn *)fList->ColumnAt(1))->SetTitle(byApp ? T("App") : T("Place"));
	/* The headings are a view of their own. */
	for (int32 i = 0; i < fList->CountChildren(); i++) {
		fList->ChildAt(i)->Invalidate();
	}
	std::map<std::string, KeyRow *> groups;
	std::map<std::string, int> counts;
	JsonArray *a = fAll.Array();
	std::vector<JsonObject *> items;
	for (guint i = 0; i < Len(a); i++) {
		if (JsonObject *c = At(a, i)) {
			items.push_back(c);
		}
	}
	std::stable_sort(items.begin(), items.end(), [byApp](JsonObject *x, JsonObject *y) {
		const BString a = byApp ? ProgramName(x) : PeerName(x);
		const BString b = byApp ? ProgramName(y) : PeerName(y);
		return a.ICompare(b) < 0;
	});
	for (JsonObject *c : items) {
		const BString key = byApp ? BString(Str(c, "app")) : PeerName(c);
		KeyRow *g = groups[key.String()];
		if (!g) {
			g = blank(new KeyRow(key), 4, true);
			if (byApp) {
				g->SetField(new BBitmapField(ProgramIcon(c, B_MINI_ICON)), 0);
				text(g, 1, ProgramName(c));
			} else {
				text(g, 1, PlaceName(c));
				text(g, 2, PlaceOf(c));
			}
			fList->AddRow(g);
			groups[key.String()] = g;
		}
		counts[key.String()]++;
		BRow *row = blank(new BRow(20), 4, true);
		if (byApp) {
			text(row, 1, PlaceName(c));
			text(row, 2, PlaceOf(c));
		} else {
			row->SetField(new BBitmapField(ProgramIcon(c, B_MINI_ICON)), 0);
			text(row, 1, ProgramName(c));
		}
		/* A connection from outside is for the service it reached (22:
		 * remote login), not the other end's passing port number. */
		const bool known = !PortUse(Int(c, "port"), Str(c, "proto")).IsEmpty();
		text(row, 3, !known && !PortUse(Int(c, "lport"), Str(c, "proto")).IsEmpty()
			? UseOf(c, "lport") : UseOf(c));
		fList->AddRow(row, g);
	}
	for (const auto &g : groups) {
		BString n;
		n << counts[g.first];
		text(g.second, 3, n);
		const auto was = closed.find(g.first);
		fList->ExpandOrCollapse(g.second, was == closed.end() || !was->second);
	}
}

void NowPage::MessageReceived(BMessage *message) {
	if (message->what == MSG_GROUPING) {
		_Fill();
		return;
	}
	BGroupView::MessageReceived(message);
}

/* ---- Open to others ---- */

class ListenRow : public KeyRow {
public:
	using KeyRow::KeyRow;
	BString accept;
};

/* Text in bold where it matters (a service others can reach), as the
 * Debian version shows it. */
class BoldField : public BStringField {
public:
	BoldField(const char *s, bool bold) : BStringField(s), fBold(bold) {}
	bool Bold() const { return fBold; }
private:
	bool fBold;
};

class BoldColumn : public BStringColumn {
public:
	using BStringColumn::BStringColumn;
	void DrawField(BField *field, BRect rect, BView *parent) override {
		BoldField *b = dynamic_cast<BoldField *>(field);
		if (!b || !b->Bold()) {
			BStringColumn::DrawField(field, rect, parent);
			return;
		}
		BFont was;
		parent->GetFont(&was);
		BFont bold(was);
		bold.SetFace(B_BOLD_FACE);
		parent->SetFont(&bold);
		BStringColumn::DrawField(field, rect, parent);
		parent->SetFont(&was);
	}
};

/* A choice in the row itself, drawn as a pop-up menu (the Debian version
 * puts a combo box there): a click opens its menu. */
class ChoiceColumn : public BStringColumn {
public:
	ChoiceColumn(const char *title, float width, BHandler *target)
			: BStringColumn(title, width, 60, 600, B_TRUNCATE_END), fTarget(target) {
		SetWantsEvents(true);
	}
	void DrawField(BField *field, BRect rect, BView *parent) override {
		BStringField *f = (BStringField *)field;
		if (!*f->String()) {
			return;
		}
		BRect box = rect.InsetByCopy(2, 1);
		const rgb_color base = ui_color(B_PANEL_BACKGROUND_COLOR);
		be_control_look->DrawMenuFieldBackground(parent, box, box, base, true);
		parent->SetHighColor(ui_color(B_MENU_ITEM_TEXT_COLOR));
		parent->SetLowColor(base);
		BString shown(f->String());
		parent->TruncateString(&shown, B_TRUNCATE_END, box.Width() - 6);
		font_height fh;
		parent->GetFontHeight(&fh);
		const float y = box.top + (box.Height() + fh.ascent - fh.descent) / 2;
		parent->DrawString(shown.String(), BPoint(box.left + 4, y));
	}
	void MouseDown(BColumnListView *parent, BRow *row, BField *field, BRect fieldRect,
			BPoint point, uint32 buttons) override {
		if (!field || !*((BStringField *)field)->String()) {
			return;
		}
		BMessage m(MSG_ACCEPT_MENU);
		m.AddString("key", ((KeyRow *)row)->Key());
		BPoint where;
		uint32 b;
		parent->GetMouse(&where, &b, false);
		parent->ConvertToScreen(&where);
		m.AddPoint("where", where);
		BMessenger(fTarget).SendMessage(&m);
	}
private:
	BHandler *fTarget;
};

ListenPage::ListenPage() : BGroupView(T("Open to others"), B_VERTICAL, B_USE_SMALL_SPACING) {
	fList = makeList("listen");
	/* The Debian version's columns and widths; whom it accepts is chosen
	 * in the row. */
	fList->AddColumn(new BBitmapColumn("", 22, 22, 22, B_ALIGN_CENTER), 0);
	fList->AddColumn(new BStringColumn(T("Service"), 200, 40, 600, B_TRUNCATE_END), 1);
	fList->AddColumn(new BoldColumn(T("Who can reach it now"), 190, 40, 600, B_TRUNCATE_END), 2);
	fList->AddColumn(new ChoiceColumn(T("Accept"), 170, this), 3);
	fList->AddColumn(new BStringColumn(T("For"), 150, 40, 600, B_TRUNCATE_END), 4);
	fList->AddColumn(new BStringColumn(T("Port"), 110, 40, 600, B_TRUNCATE_END), 5);
	BLayoutBuilder::Group<>(this)
		.SetInsets(B_USE_SMALL_INSETS)
		.Add(new Paragraph("about", T("Services that wait for connections. Those open to the network can be reached by other computers.")))
		.Add(fList);
}

void ListenPage::AttachedToWindow() {
	BGroupView::AttachedToWindow();
	fList->SetTarget(this);
}

static const char *acceptWord(const BString &accept) {
	return accept == "any" ? T("Anyone") : accept == "lan" ? T("The local network only")
		: accept == "ask" ? T("Ask each time") : T("No one");
}

void ListenPage::SetListeners(const Json &all, const Json &rules) {
	KeyRow *was = (KeyRow *)fList->CurrentSelection();
	const BString keep = was ? was->Key() : BString();
	fList->Clear();
	const bool protecting = strcmp(Str(rules.Object(), "mode"), "log") != 0;
	/* One row per service: its ports together, IPv4 and IPv6 as one;
	 * reachable from the network if any of its ports is. */
	struct Row {
		JsonObject *first = NULL;
		bool network = false;
		std::vector<std::pair<int64, BString>> ports;
		BString use;
	};
	std::map<std::string, Row> rows;
	JsonArray *a = all.Array();
	for (guint i = 0; i < Len(a); i++) {
		JsonObject *l = At(a, i);
		if (!l) {
			continue;
		}
		Row &r = rows[Str(l, "app")];
		if (!r.first) {
			r.first = l;
		}
		r.network = r.network || strcmp(Str(l, "reach"), "network") == 0;
		BString port;
		port.SetToFormat("%lld/%s", (long long)Int(l, "lport"), Str(l, "proto"));
		bool seen = false;
		for (const auto &p : r.ports) {
			seen = seen || p.second == port;
		}
		if (!seen) {
			r.ports.push_back({ Int(l, "lport"), port });
		}
		if (r.use.IsEmpty()) {
			r.use = PortUse(Int(l, "lport"), Str(l, "proto"));
		}
	}
	std::vector<Row> sorted;
	for (auto &r : rows) {
		sorted.push_back(r.second);
	}
	std::sort(sorted.begin(), sorted.end(), [](const Row &a, const Row &b) {
		return a.network != b.network ? a.network : ProgramName(a.first).ICompare(ProgramName(b.first)) < 0;
	});
	ListenRow *select = NULL;
	for (Row &r : sorted) {
		JsonObject *l = r.first;
		ListenRow *row = blank(new ListenRow(Str(l, "app"), 24), 6, true);
		row->network = r.network;
		row->SetField(new BBitmapField(ProgramIcon(l, B_MINI_ICON)), 0);
		text(row, 1, ProgramName(l));
		row->SetField(new BoldField(r.network ? T("Other computers on the network") : T("Only this computer"),
			r.network), 2);
		/* Whom it accepts: from the rules; a service with none yet is
		 * refused once protection is on (it started after). */
		if (r.network) {
			JsonObject *rule = RuleFor(rules.Object(), "services", Str(l, "app"), Str(l, "package"));
			row->accept = rule && *Str(rule, "accept") ? Str(rule, "accept") : (protecting ? "none" : "any");
			text(row, 3, acceptWord(row->accept));
		}
		text(row, 4, r.use);
		std::sort(r.ports.begin(), r.ports.end());
		BString shown;
		for (size_t i = 0; i < r.ports.size() && i < 2; i++) {
			shown << (i ? ", " : "") << r.ports[i].second;
		}
		if (r.ports.size() > 2) {
			BString more;
			more << (int32)(r.ports.size() - 2);
			shown << Fmt(Japanese() ? " ほか %1 個" : " and %1 more", more);
		}
		text(row, 5, shown);
		fList->AddRow(row);
		if (row->Key() == keep) {
			select = row;
		}
	}
	if (select) {
		fList->AddToSelection(select);
	}
}

ListenRow *ListenPage::_Row(const char *key) {
	for (int32 i = 0; i < fList->CountRows(); i++) {
		ListenRow *row = (ListenRow *)fList->RowAt(i);
		if (row->Key() == key) {
			return row;
		}
	}
	return NULL;
}

void ListenPage::MessageReceived(BMessage *message) {
	switch (message->what) {
	case MSG_ACCEPT_MENU: {
		const char *key = message->GetString("key", "");
		ListenRow *row = _Row(key);
		if (!row || !row->network) {
			break;
		}
		fList->DeselectAll();
		fList->AddToSelection(row);
		BPopUpMenu *menu = new BPopUpMenu("accept", false, false);
		const char *values[][2] = { { "any", T("Anyone") }, { "lan", T("The local network only") },
			{ "ask", T("Ask each time") }, { "none", T("No one") } };
		for (const auto &v : values) {
			BMessage *m = new BMessage(MSG_ACCEPT);
			m->AddString("key", key);
			m->AddString("value", v[0]);
			BMenuItem *item = new BMenuItem(v[1], m);
			item->SetMarked(row->accept == v[0]);
			menu->AddItem(item);
		}
		menu->SetTargetForItems(this);
		menu->Go(message->GetPoint("where", BPoint()), true, true, true);
		break;
	}
	case MSG_ACCEPT: {
		const char *key = message->GetString("key", "");
		const char *value = message->GetString("value", "");
		BString args;
		args << "[" << Quote(key) << "," << Quote(value) << "]";
		const BString error = Change("SetServiceRule", args);
		changed(error);
		ListenRow *row = _Row(key);
		if (error.IsEmpty() && row) {
			row->accept = value;
			text(row, 3, acceptWord(row->accept));
			fList->UpdateRow(row);
		}
		break;
	}
	default:
		BGroupView::MessageReceived(message);
	}
}

/* ---- Blocked connections ---- */

enum {
	MSG_BLOCKED = 'bSel',
	MSG_ALLOW = 'bAlw',
	MSG_RULE = 'rSel',
	MSG_REMOVE_RULE = 'rRem',
	MSG_AD_ON = 'aOn ',
	MSG_AD_LIST = 'aLst',
	MSG_AD_USE = 'aUse',
	MSG_AD_REMOVE = 'aRem',
	MSG_AD_ADD = 'aAdL',
	MSG_AD_UPDATE = 'aUpd',
	MSG_AD_SITE = 'aSit',
	MSG_AD_LET = 'aLet',
	MSG_AD_RESET = 'aRst'
};

BlockedPage::BlockedPage() : BGroupView(T("Blocked connections"), B_VERTICAL, B_USE_SMALL_SPACING) {
	fList = makeList("blocked");
	fList->AddColumn(new BBitmapColumn("", 22, 22, 22, B_ALIGN_CENTER), 0);
	const char *heads[] = { T("Program"), T("Place"), T("Where"), T("Direction"), T("Blocked"), T("Last") };
	const float widths[] = { 180, 260, 120, 50, 70, 100 };
	for (int c = 0; c < 6; c++) {
		fList->AddColumn(new BStringColumn(heads[c], widths[c], 30, 800, B_TRUNCATE_END,
			c == 4 ? B_ALIGN_RIGHT : B_ALIGN_LEFT), c + 1);
	}
	fList->SetSelectionMessage(new BMessage(MSG_BLOCKED));
	fList->SetInvocationMessage(new BMessage(MSG_ALLOW));
	/* Said when an unknown program's connection is chosen: it can't be
	 * allowed (that would let every unseen program through). */
	fNote = new Paragraph("note", T("The program had already given up this connection when WhiteGate looked, so it can't be told which program it was. If an app doesn't work, try again: WhiteGate then asks about it by name."));
	fAllow = new BButton(T("Allow…"), new BMessage(MSG_ALLOW));
	fAllow->SetEnabled(false);
	BLayoutBuilder::Group<>(this)
		.SetInsets(B_USE_SMALL_INSETS)
		.Add(new Paragraph("about", T("Connections WhiteGate refused. Allow one if it should work.")))
		.Add(fList)
		.AddGroup(B_HORIZONTAL)
			.Add(fNote, 1)
			.AddGlue(0)
			.Add(fAllow)
		.End();
	SetVisible(fNote, false);
}

void BlockedPage::AttachedToWindow() {
	BGroupView::AttachedToWindow();
	fList->SetTarget(this);
	fAllow->SetTarget(this);
}

void BlockedPage::SetRecords(const Json &log) {
	fLog = log;
	fRows.clear();
	JsonArray *all = log.Array();
	for (guint i = 0; i < Len(all); i++) {
		JsonObject *r = At(all, i);
		if (r && Int(r, "blocked") > 0) {
			fRows.push_back(r);
		}
	}
	std::stable_sort(fRows.begin(), fRows.end(), [](JsonObject *a, JsonObject *b) {
		return Int(a, "last_blocked") > Int(b, "last_blocked");
	});
	fList->Clear();
	for (size_t i = 0; i < fRows.size(); i++) {
		JsonObject *r = fRows[i];
		KeyRow *row = blank(new KeyRow(Str(r, "app")), 7, true);
		row->index = (int32)i;
		row->SetField(new BBitmapField(ProgramIcon(r, B_MINI_ICON)), 0);
		text(row, 1, ProgramName(r));
		text(row, 2, PlaceName(r));
		text(row, 3, PlaceOf(r));
		text(row, 4, strcmp(Str(r, "dir"), "in") == 0 ? T("In") : T("Out"));
		BString n;
		n << Int(r, "blocked");
		text(row, 5, n);
		text(row, 6, When(Int(r, "last_blocked")));
		fList->AddRow(row);
	}
	fAllow->SetEnabled(false);
	SetVisible(fNote, false);
}

/* Allowing a refused connection: its program on the Internet (or the
 * local network, if that is where it went), or its service from the
 * network it came from. */
void BlockedPage::_Allow() {
	KeyRow *row = (KeyRow *)fList->CurrentSelection();
	if (!row || row->index < 0 || row->index >= (int32)fRows.size()) {
		return;
	}
	JsonObject *r = fRows[row->index];
	if (strcmp(Str(r, "app"), "(unknown)") == 0) {
		return;
	}
	const bool in = strcmp(Str(r, "dir"), "in") == 0;
	const bool lan = Bool(r, "lan");
	BString ask(T("Allow it?"));
	ask << "\n\n" << ProgramName(r) << (in ? " ← " : " → ") << PlaceName(r) << "\n"
		<< (in ? T(lan ? "Accepted from the local network" : "Accepted from anyone")
			: T(lan ? "LAN only" : "Internet and LAN"));
	if (!Confirm(ask, T("Allow"))) {
		return;
	}
	BString args;
	args << "[" << Quote(Str(r, "app")) << ",";
	if (in) {
		args << Quote(lan ? "lan" : "any") << "]";
		changed(Change("SetServiceRule", args));
	} else {
		args << Quote(lan ? "{\"net\":\"lan\",\"ask\":false}" : "{\"net\":\"internet\",\"ask\":false}") << "]";
		changed(Change("SetAppRule", args));
	}
}

void BlockedPage::MessageReceived(BMessage *message) {
	switch (message->what) {
	case MSG_BLOCKED: {
		KeyRow *row = (KeyRow *)fList->CurrentSelection();
		const bool unknown = row && row->Key() == "(unknown)";
		fAllow->SetEnabled(row && !unknown);
		SetVisible(fNote, unknown);
		break;
	}
	case MSG_ALLOW:
		_Allow();
		break;
	default:
		BGroupView::MessageReceived(message);
	}
}

/* ---- Rules ---- */

class RuleRow : public KeyRow {
public:
	using KeyRow::KeyRow;
	BString kind;	/* "app", "host" or "service"; "" for a heading */
	BString host;
};

RulesPage::RulesPage() : BGroupView(T("Rules"), B_VERTICAL, B_USE_SMALL_SPACING) {
	fList = makeList("rules");
	/* Wide enough for the icon after the indent of a group's lines. */
	fList->AddColumn(new BBitmapColumn("", 46, 46, 46, B_ALIGN_RIGHT), 0);
	fList->AddColumn(new BStringColumn(T("Rules"), 600, 100, 2000, B_TRUNCATE_END), 1);
	fList->SetSelectionMessage(new BMessage(MSG_RULE));
	fRemove = new BButton(T("Remove"), new BMessage(MSG_REMOVE_RULE));
	fRemove->SetEnabled(false);
	BLayoutBuilder::Group<>(this)
		.SetInsets(B_USE_SMALL_INSETS)
		.Add(new Paragraph("about", T("What is allowed and what is refused. Remove a line to decide again.")))
		.Add(fList)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fRemove)
		.End();
}

void RulesPage::AttachedToWindow() {
	BGroupView::AttachedToWindow();
	fList->SetTarget(this);
	fRemove->SetTarget(this);
}

void RulesPage::SetRules(const Json &rules, const Json &log) {
	/* Names and icons for the programs, from what was seen. */
	std::map<std::string, JsonObject *> seen;
	JsonArray *all = log.Array();
	for (guint i = 0; i < Len(all); i++) {
		JsonObject *r = At(all, i);
		if (r && !seen.count(Str(r, "app"))) {
			seen[Str(r, "app")] = r;
		}
	}
	std::vector<JsonObject *> made;	/* stand-ins for programs not seen */
	auto named = [&](const char *app) -> JsonObject * {
		const auto it = seen.find(app);
		if (it != seen.end()) {
			return it->second;
		}
		/* A rule for a package: a program of it that was seen. */
		if (strncmp(app, "package:", 8) == 0) {
			for (guint i = 0; i < Len(all); i++) {
				JsonObject *r = At(all, i);
				if (r && strcmp(Str(r, "package"), app + 8) == 0) {
					return r;
				}
			}
		}
		JsonObject *o = json_object_new();
		json_object_set_string_member(o, "app", app);
		json_object_set_string_member(o, "icon", app);
		const char *slash = strrchr(app, '/');
		BString name(slash ? slash + 1 : app);
		if (strncmp(app, "package:", 8) == 0) {
			name = Fmt(Japanese() ? "%1（パッケージ）" : "%1 (package)", app + 8);
		}
		json_object_set_string_member(o, "name", name.String());
		made.push_back(o);
		return o;
	};
	const char *const order[] = { "Internet and LAN", "LAN only", "Refused (no network)",
		"Places allowed", "Places refused", "Accepted from anyone",
		"Accepted from the local network", "Asked each time", "Accepted from no one" };
	std::map<std::string, std::vector<RuleRow *>> groups;
	auto add = [&](const char *title, RuleRow *row) { groups[title].push_back(row); };
	JsonObject *apps = Obj(rules.Object(), "apps");
	GList *keys = apps ? json_object_get_members(apps) : NULL;
	for (GList *k = keys; k; k = k->next) {
		const char *app = (const char *)k->data;
		JsonObject *rule = Obj(apps, app);
		const char *net = *Str(rule, "net") ? Str(rule, "net") : "internet";
		JsonObject *who = named(app);
		RuleRow *row = blank(new RuleRow(app), 2, true);
		row->kind = "app";
		row->SetField(new BBitmapField(ProgramIcon(who, B_MINI_ICON)), 0);
		text(row, 1, ProgramName(who));
		add(strcmp(net, "none") == 0 ? "Refused (no network)" : strcmp(net, "lan") == 0 ? "LAN only"
			: "Internet and LAN", row);
		JsonObject *hosts = Obj(rule, "hosts");
		GList *hk = hosts ? json_object_get_members(hosts) : NULL;
		for (GList *h = hk; h; h = h->next) {
			const char *place = (const char *)h->data;
			RuleRow *hr = blank(new RuleRow(app), 2, true);
			hr->kind = "host";
			hr->host = place;
			hr->SetField(new BBitmapField(ProgramIcon(who, B_MINI_ICON)), 0);
			text(hr, 1, BString() << ProgramName(who) << " → " << place);
			add(strcmp(Str(hosts, place), "allow") == 0 ? "Places allowed" : "Places refused", hr);
		}
		g_list_free(hk);
	}
	g_list_free(keys);
	JsonObject *services = Obj(rules.Object(), "services");
	keys = services ? json_object_get_members(services) : NULL;
	for (GList *k = keys; k; k = k->next) {
		const char *app = (const char *)k->data;
		const char *accept = *Str(Obj(services, app), "accept") ? Str(Obj(services, app), "accept") : "none";
		JsonObject *who = named(app);
		RuleRow *row = blank(new RuleRow(app), 2, true);
		row->kind = "service";
		row->SetField(new BBitmapField(ProgramIcon(who, B_MINI_ICON)), 0);
		text(row, 1, ProgramName(who));
		add(strcmp(accept, "any") == 0 ? "Accepted from anyone" : strcmp(accept, "lan") == 0
			? "Accepted from the local network" : strcmp(accept, "ask") == 0 ? "Asked each time"
			: "Accepted from no one", row);
	}
	g_list_free(keys);
	fList->Clear();
	fRemove->SetEnabled(false);
	for (const char *title : order) {
		auto &rows = groups[title];
		if (rows.empty()) {
			continue;
		}
		RuleRow *g = blank(new RuleRow(""), 2, true);
		BString t(T(title));
		t << " (" << (int32)rows.size() << ")";
		text(g, 1, t);
		fList->AddRow(g);
		std::sort(rows.begin(), rows.end(), [](RuleRow *a, RuleRow *b) {
			return strcasecmp(((BStringField *)a->GetField(1))->String(),
				((BStringField *)b->GetField(1))->String()) < 0;
		});
		for (RuleRow *r : rows) {
			fList->AddRow(r, g);
		}
		fList->ExpandOrCollapse(g, true);
	}
	for (JsonObject *o : made) {
		json_object_unref(o);
	}
}

void RulesPage::MessageReceived(BMessage *message) {
	switch (message->what) {
	case MSG_RULE: {
		RuleRow *row = (RuleRow *)fList->CurrentSelection();
		fRemove->SetEnabled(row && !row->kind.IsEmpty());
		break;
	}
	case MSG_REMOVE_RULE: {
		RuleRow *row = (RuleRow *)fList->CurrentSelection();
		if (!row || row->kind.IsEmpty()) {
			break;
		}
		BString args;
		if (row->kind == "host") {
			args << "[" << Quote(row->Key().String()) << "," << Quote(row->host.String()) << ",\"\"]";
			changed(Change("SetHostRule", args));
		} else {
			args << "[" << Quote(row->Key().String()) << "]";
			changed(Change("ForgetRule", args));
		}
		break;
	}
	default:
		BGroupView::MessageReceived(message);
	}
}

/* ---- Ads and trackers ---- */

class ListRow : public KeyRow {
public:
	using KeyRow::KeyRow;
	bool custom = false;
	bool enabled = false;
};

class SiteRow : public KeyRow {
public:
	using KeyRow::KeyRow;
	bool let = false;
	int64 count = 0;
};

/* What each offered list is, in a line. */
static const char *aboutList(const BString &id) {
	if (id == "adguard-dns") return T("Ads and trackers. Made for blocking by name; few mistakes. Recommended.");
	if (id == "hagezi-pro") return T("Ads, trackers and scams. Larger; may sometimes block a site you need.");
	if (id == "adguard-ja") return T("Japanese ad servers (few: most of this list hides parts of pages).");
	if (id == "peter-lowe") return T("Ads and trackers. Small and long-standing.");
	if (id == "stevenblack") return T("Ads and malware sites. Large.");
	return T("Added by you.");
}

/* 12345 as "12,345". */
static BString number(int64 n) {
	BString digits;
	digits << n;
	BString out;
	const int32 len = digits.Length();
	for (int32 i = 0; i < len; i++) {
		out << digits[i];
		if ((len - i - 1) % 3 == 0 && i < len - 1 && digits[i] != '-') {
			out << ",";
		}
	}
	return out;
}

AdblockPage::AdblockPage() : BGroupView(T("Ads and trackers"), B_VERTICAL, B_USE_SMALL_SPACING) {
	fOn = new BCheckBox(T("Block connections to ad and tracker sites"), new BMessage(MSG_AD_ON));
	fOn->SetFont(be_bold_font);
	fNote = new Paragraph("note", "");
	fNote->SetHighColor(make_color(0xa0, 0x50, 0x00));
	fSummary = new BStringView("summary", "");
	fSummary->SetFont(be_bold_font);

	fLists = makeList("lists");
	const char *lheads[] = { T("Use"), T("List"), T("Contents"), T("Sites"), T("Updated"), T("Blocked") };
	const float lwidths[] = { 40, 190, 330, 70, 100, 70 };
	for (int c = 0; c < 6; c++) {
		fLists->AddColumn(new BStringColumn(lheads[c], lwidths[c], 30, 1000, B_TRUNCATE_END,
			c == 3 || c == 5 ? B_ALIGN_RIGHT : c == 0 ? B_ALIGN_CENTER : B_ALIGN_LEFT), c);
	}
	fLists->SetSelectionMessage(new BMessage(MSG_AD_LIST));
	fLists->SetInvocationMessage(new BMessage(MSG_AD_USE));
	fUse = new BButton(T("Use this list"), new BMessage(MSG_AD_USE));
	fRemove = new BButton(T("Remove"), new BMessage(MSG_AD_REMOVE));
	fUpdate = new BButton(T("Update now"), new BMessage(MSG_AD_UPDATE));
	BButton *add = new BButton(T("Add a list…"), new BMessage(MSG_AD_ADD));
	BGroupView *listBox = new BGroupView(T("Filter lists"), B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(listBox)
		.SetInsets(B_USE_SMALL_INSETS)
		.Add(fLists)
		.AddGroup(B_HORIZONTAL)
			.Add(fUse)
			.Add(add)
			.Add(fRemove)
			.AddGlue()
			.Add(fUpdate)
		.End();

	fSites = makeList("sites");
	const char *sheads[] = { T("Site"), T("Times"), T("Last"), T("Apps") };
	const float swidths[] = { 280, 70, 110, 300 };
	for (int c = 0; c < 4; c++) {
		fSites->AddColumn(new BStringColumn(sheads[c], swidths[c], 30, 1000, B_TRUNCATE_END,
			c == 1 ? B_ALIGN_RIGHT : B_ALIGN_LEFT), c);
	}
	fSites->SetSelectionMessage(new BMessage(MSG_AD_SITE));
	fLet = new BButton(T("Don't block this site"), new BMessage(MSG_AD_LET));
	BButton *reset = new BButton(T("Reset the numbers"), new BMessage(MSG_AD_RESET));
	BGroupView *siteBox = new BGroupView(T("Sites blocked"), B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(siteBox)
		.SetInsets(B_USE_SMALL_INSETS)
		.Add(fSites)
		.AddGroup(B_HORIZONTAL)
			.Add(reset)
			.AddGlue()
			.Add(fLet)
		.End();

	/* The lists and what they blocked, one at a time: the window stays small. */
	fTabs = new BTabView("adtabs", B_WIDTH_FROM_LABEL);
	fTabs->AddTab(listBox);
	fTabs->AddTab(siteBox);
	fTabs->SetBorder(B_NO_BORDER);
	BLayoutBuilder::Group<>(this)
		.SetInsets(B_USE_SMALL_INSETS)
		.Add(fOn)
		.Add(new Paragraph("intro", T("Uses public filter lists. Sites on the chosen lists are refused without asking, from every app. Pages load faster and fewer questions are asked; once in a while a page may not work, then let that site through in Sites blocked.")))
		.Add(fNote)
		.Add(fSummary)
		.Add(fTabs);
}

void AdblockPage::AttachedToWindow() {
	BGroupView::AttachedToWindow();
	for (BInvoker *i : std::initializer_list<BInvoker *>{ fOn, fUse, fRemove, fUpdate, fLet, fLists, fSites }) {
		i->SetTarget(this);
	}
	/* Buttons inside the inner tabs: found by their message. */
	std::vector<BView *> views;
	for (int32 t = 0; t < fTabs->CountTabs(); t++) {
		views.push_back(fTabs->TabAt(t)->View());
	}
	while (!views.empty()) {
		BView *v = views.back();
		views.pop_back();
		if (BButton *b = dynamic_cast<BButton *>(v)) {
			b->SetTarget(this);
		}
		for (int32 c = 0; c < v->CountChildren(); c++) {
			views.push_back(v->ChildAt(c));
		}
	}
}

void AdblockPage::_Change(const BString &json) {
	changed(Change("SetAdblock", BString("[") << Quote(json.String()) << "]"));
	SetState(Get("GetAdblock"), fMode.String());
}

void AdblockPage::SetState(const Json &state, const char *mode) {
	fState = state;
	fMode = mode;
	JsonObject *s = state.Object();
	const bool on = Bool(s, "enabled");
	const bool updating = Bool(s, "updating");
	fOn->SetValue(on ? B_CONTROL_ON : B_CONTROL_OFF);
	fUpdate->SetEnabled(on && !updating);
	fUpdate->SetLabel(updating ? T("Updating…") : T("Update now"));
	fNote->SetText(on && strcmp(mode, "log") == 0 ? T("Nothing is blocked in log mode: it starts when protection starts.") : "");
	SetVisible(fNote, !fNote->Text().IsEmpty());
	JsonObject *sites = Obj(s, "sites");
	BString summary = Fmt(T("Blocked so far: %1 times, %2 sites"), number(Int(s, "total")),
		number(sites ? json_object_get_size(sites) : 0));
	fSummary->SetText(summary.String());

	ListRow *was = (ListRow *)fLists->CurrentSelection();
	const BString current = was ? was->Key() : BString();
	fLists->Clear();
	JsonArray *lists = Arr(s, "lists");
	ListRow *select = NULL;
	for (guint i = 0; i < Len(lists); i++) {
		JsonObject *l = At(lists, i);
		const BString id = Str(l, "id");
		ListRow *row = blank(new ListRow(id), 6, false);
		row->custom = Bool(l, "custom");
		row->enabled = Bool(l, "enabled");
		text(row, 0, row->enabled ? "✓" : "");
		text(row, 1, row->custom ? Str(l, "name") : T(Str(l, "name")));
		const char *error = Str(l, "error");
		text(row, 2, *error ? BString(T("Couldn't fetch:")) << " " << error : BString(aboutList(id)));
		const int64 domains = Int(l, "domains");
		text(row, 3, domains ? number(domains) : BString("—"));
		text(row, 4, Int(l, "updated") > 0 ? When(Int(l, "updated"))
			: BString(row->enabled && on ? T("Not yet") : "—"));
		text(row, 5, number(Int(l, "blocked")));
		fLists->AddRow(row);
		if (id == current) {
			select = row;
		}
	}
	if (select) {
		fLists->AddToSelection(select);
	}
	ListRow *chosen = (ListRow *)fLists->CurrentSelection();
	fUse->SetEnabled(chosen != NULL && on);
	fUse->SetLabel(chosen && chosen->enabled ? T("Don't use this list") : T("Use this list"));
	fRemove->SetEnabled(chosen && chosen->custom);

	/* Sites by times blocked; the ones let through, marked. */
	std::vector<std::string> allowed;
	JsonArray *allow = Arr(s, "allow");
	for (guint i = 0; i < Len(allow); i++) {
		allowed.push_back(json_array_get_string_element(allow, i));
	}
	SiteRow *wasSite = (SiteRow *)fSites->CurrentSelection();
	const BString site = wasSite ? wasSite->Key() : BString();
	fSites->Clear();
	std::vector<SiteRow *> rows;
	GList *keys = sites ? json_object_get_members(sites) : NULL;
	for (GList *k = keys; k; k = k->next) {
		const char *name = (const char *)k->data;
		JsonObject *o = Obj(sites, name);
		SiteRow *row = blank(new SiteRow(name), 4, false);
		row->count = Int(o, "count");
		row->let = std::find(allowed.begin(), allowed.end(), name) != allowed.end();
		text(row, 0, name);
		text(row, 1, number(row->count));
		text(row, 2, When(Int(o, "last")));
		BString apps;
		JsonArray *a = Arr(o, "apps");
		for (guint i = 0; i < Len(a); i++) {
			const char *app = json_array_get_string_element(a, i);
			apps << (i ? ", " : "") << (strcmp(app, "(unknown)") == 0 ? T("Unknown program") : app);
		}
		text(row, 3, row->let ? BString(T("Not blocked (you let it through)")) : apps);
		rows.push_back(row);
	}
	g_list_free(keys);
	std::sort(rows.begin(), rows.end(), [](SiteRow *a, SiteRow *b) { return a->count > b->count; });
	SiteRow *selectSite = NULL;
	for (SiteRow *r : rows) {
		fSites->AddRow(r);
		if (r->Key() == site) {
			selectSite = r;
		}
	}
	if (selectSite) {
		fSites->AddToSelection(selectSite);
	}
	SiteRow *chosenSite = (SiteRow *)fSites->CurrentSelection();
	fLet->SetEnabled(chosenSite != NULL);
	fLet->SetLabel(chosenSite && chosenSite->let ? T("Block it again") : T("Don't block this site"));
}

void AdblockPage::MessageReceived(BMessage *message) {
	switch (message->what) {
	case MSG_AD_ON:
		_Change(fOn->Value() == B_CONTROL_ON ? "{\"enabled\":true}" : "{\"enabled\":false}");
		break;
	case MSG_AD_LIST: {
		ListRow *row = (ListRow *)fLists->CurrentSelection();
		fUse->SetEnabled(row != NULL && fOn->Value() == B_CONTROL_ON);
		fUse->SetLabel(row && row->enabled ? T("Don't use this list") : T("Use this list"));
		fRemove->SetEnabled(row && row->custom);
		break;
	}
	case MSG_AD_USE: {
		ListRow *row = (ListRow *)fLists->CurrentSelection();
		if (row && fOn->Value() == B_CONTROL_ON) {
			_Change(BString("{\"list\":") << Quote(row->Key().String()) << ",\"enabled\":"
				<< (row->enabled ? "false" : "true") << "}");
		}
		break;
	}
	case MSG_AD_REMOVE: {
		ListRow *row = (ListRow *)fLists->CurrentSelection();
		if (row && row->custom) {
			_Change(BString("{\"remove\":") << Quote(row->Key().String()) << "}");
		}
		break;
	}
	case MSG_AD_ADD:
		(new AddListWindow(BMessenger(this)))->Show();
		break;
	case MSG_ADD_LIST: {
		BString c("{\"add\":");
		c << Quote(message->GetString("url", ""));
		const char *name = message->GetString("name", "");
		if (*name) {
			c << ",\"name\":" << Quote(name);
		}
		_Change(c << "}");
		break;
	}
	case MSG_AD_UPDATE:
		changed(Change("UpdateAdblock", "[]"));
		SetState(Get("GetAdblock"), fMode.String());
		break;
	case MSG_AD_SITE: {
		SiteRow *row = (SiteRow *)fSites->CurrentSelection();
		fLet->SetEnabled(row != NULL);
		fLet->SetLabel(row && row->let ? T("Block it again") : T("Don't block this site"));
		break;
	}
	case MSG_AD_LET: {
		SiteRow *row = (SiteRow *)fSites->CurrentSelection();
		if (row) {
			_Change(BString("{\"") << (row->let ? "unallow" : "allow") << "\":" << Quote(row->Key().String()) << "}");
		}
		break;
	}
	case MSG_AD_RESET:
		if (Confirm(T("Reset the numbers of blocked sites?"), T("Reset"), true)) {
			_Change("{\"reset\":true}");
		}
		break;
	default:
		BGroupView::MessageReceived(message);
	}
}
