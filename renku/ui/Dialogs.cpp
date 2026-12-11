#include "Dialogs.h"

#include <Application.h>
#include <Button.h>
#include <Clipboard.h>
#include <GridView.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <ScrollView.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <string.h>
#include <sys/utsname.h>
#include <ctype.h>
#include <stdio.h>

#include "Strings.h"
#include "Widgets.h"

enum {
	MSG_ASK_AI = 'dAsk',
	MSG_OPEN_AI = 'dOpn',
	MSG_ADD = 'dAdd'
};

static BStringView *fact(const BString &text) {
	BStringView *v = new BStringView(NULL, text.String());
	v->SetExplicitAlignment(BAlignment(B_ALIGN_LEFT, B_ALIGN_MIDDLE));
	return v;
}

static BStringView *heading(const char *text) {
	BString t(text);
	t << (Japanese() ? "：" : ":");
	BStringView *v = new BStringView(NULL, t.String());
	v->SetAlignment(B_ALIGN_RIGHT);
	v->SetExplicitAlignment(BAlignment(B_ALIGN_RIGHT, B_ALIGN_TOP));
	return v;
}

/* ---- details ---- */

DetailWindow::DetailWindow(const Json &record, const std::vector<Json> &together)
		: BWindow(BRect(100, 100, 600, 400), PeerName(record.Object()).String(), B_TITLED_WINDOW,
			B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS | B_CLOSE_ON_ESCAPE),
		fRecord(record) {
	JsonObject *r = record.Object();
	BGridView *grid = new BGridView(B_USE_SMALL_SPACING, B_USE_SMALL_SPACING);
	BGridLayout *g = grid->GridLayout();
	int32 row = 0;
	auto line = [&](const char *key, const BString &value) {
		if (!value.IsEmpty()) {
			g->AddView(heading(key), 0, row);
			g->AddView(fact(value), 1, row++);
		}
	};
	line(T("Program"), ProgramName(r));
	line(T("Path"), Str(r, "exe"));
	line(T("Package"), Str(r, "package"));
	const bool in = strcmp(Str(r, "dir"), "in") == 0;
	line(T("Direction"), in ? T("From outside to this computer") : T("From this computer to outside"));
	line(T("Place"), *Str(r, "host") ? Str(r, "host") : T("(no name known)"));
	line(T("Address"), BString(Str(r, "ip")) << " (" << PlaceOf(r) << ")");
	BString port;
	port.SetToFormat("%lld/%s", (long long)Int(r, "port"), Str(r, "proto"));
	const BString use = PortUse(Int(r, "port"), Str(r, "proto"));
	if (!use.IsEmpty()) {
		port << "  " << use;
	}
	line(T("Port"), port);
	BString times;
	times << Int(r, "count") << (Japanese() ? "　　" : "    ") << T("First") << ": " << When(Int(r, "first"))
		<< (Japanese() ? "　　" : "    ") << T("Last") << ": " << When(Int(r, "last"));
	line(T("Times"), times);
	if (Int(r, "blocked")) {
		BString blocked;
		blocked << Int(r, "blocked") << (Japanese() ? "　　" : "    ") << T("Last") << ": "
			<< When(Int(r, "last_blocked"));
		line(T("Blocked"), blocked);
	}
	g->SetColumnWeight(1, 1);

	/* In a box of its own that scrolls: a web page can reach dozens. */
	std::vector<BString> names;
	const BString self = PeerName(r);
	for (const Json &o : together) {
		const BString n = PlaceName(o.Object());
		bool seen = n == self;
		for (const BString &m : names) {
			seen = seen || m == n;
		}
		if (!seen) {
			names.push_back(n);
		}
	}
	BView *list = NULL;
	if (!names.empty()) {
		BString all;
		for (const BString &n : names) {
			all << n << "\n";
		}
		BTextView *text = new BTextView("together");
		text->SetText(all.String());
		text->MakeEditable(false);
		BScrollView *scroll = new BScrollView("together", text, 0, false, true);
		scroll->SetExplicitMinSize(BSize(380, 110));
		BString label(T("At the same time"));
		label << (Japanese() ? "：" : ":") << "\n";
		label << Fmt(Japanese() ? "%1 か所" : "%1 places", BString() << (int32)names.size());
		Paragraph *l = new Paragraph("label", label);
		g->AddView(l, 0, row);
		g->AddView(scroll, 1, row++);
		list = scroll;
	}
	BButton *ask = new BButton(T("Ask an AI…"), new BMessage(MSG_ASK_AI));
	BButton *close = new BButton(T("Close"), new BMessage(B_QUIT_REQUESTED));
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_INSETS)
		.Add(grid)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(ask)
			.Add(close)
		.End();
	close->MakeDefault(true);
	(void)list;
	CenterOnScreen();
}

void DetailWindow::MessageReceived(BMessage *message) {
	if (message->what == MSG_ASK_AI) {
		(new AiWindow(fRecord))->Show();
		return;
	}
	BWindow::MessageReceived(message);
}

/* ---- ask an AI ---- */

/* The system the person sees. */
static BString osName() {
	struct utsname u;
	BString s("RenkuOS");
	if (uname(&u) == 0) {
		s << " (" << u.sysname << " " << u.release << ", " << u.version << ", " << u.machine << ")";
	}
	return s;
}

BString AiWindow::Question(JsonObject *r) {
	const bool asking = json_object_has_member(r, "ask");
	const bool in = strcmp(Str(r, "dir"), "in") == 0;
	const int64 port = Int(r, "port");
	const char *proto = Str(r, "proto");
	const BString use = PortUse(port, proto);
	BString l;
	if (Japanese()) {
		l << (asking ? "パソコンで次の通信を許可するか聞かれています。何のための通信か、許可してよいものか、初心者にも分かるように教えてください。"
			: "パソコンで次の通信が記録されました。何のための通信か、許可してよいものか、初心者にも分かるように教えてください。") << "\n\n";
		l << "■ プログラム：" << ProgramName(r) << "\n";
		if (*Str(r, "exe")) l << "  ・実行ファイル：" << Str(r, "exe") << "\n";
		if (*Str(r, "package")) l << "  ・パッケージ（HaikuPorts / RenkuOS）：" << Str(r, "package") << "\n";
		l << "  ・種類：" << (strcmp(Str(r, "kind"), "system") == 0 ? "OS（システム）のプログラム" : "ユーザーのアプリ") << "\n";
		l << "■ 向き：" << (in ? "外からこのコンピュータへ" : "このコンピュータから外へ") << "\n";
		l << "■ 相手：" << (*Str(r, "host") ? Str(r, "host") : "（ホスト名不明）") << "\n";
		l << "  ・IP アドレス：" << Str(r, "ip") << "（" << PlaceOf(r) << "）\n";
		l << "■ ポート：" << port << "/" << proto;
		if (!use.IsEmpty()) l << "（" << use << "）";
		l << "\n";
		if (asking) {
			l << "■ 状況：このプログラムがいま通信を始めようとしていて、許可するかどうか確認されています。\n";
		} else {
			l << "■ 回数：" << Int(r, "count") << " 回（最初：" << When(Int(r, "first")) << "、最後："
				<< When(Int(r, "last")) << "）\n";
		}
		l << "■ OS：" << osName();
	} else {
		l << (asking ? "My computer is asking whether to allow the connection below. Please explain, for a beginner, what it is for and whether it is safe to allow."
			: "My computer recorded the connection below. Please explain, for a beginner, what it is for and whether it is safe to allow.") << "\n\n";
		l << "- Program: " << ProgramName(r) << "\n";
		if (*Str(r, "exe")) l << "  - Executable: " << Str(r, "exe") << "\n";
		if (*Str(r, "package")) l << "  - Package (HaikuPorts / RenkuOS): " << Str(r, "package") << "\n";
		l << "  - Kind: " << (strcmp(Str(r, "kind"), "system") == 0 ? "a system program" : "an app the user runs") << "\n";
		l << "- Direction: " << (in ? "from outside to this computer" : "from this computer to outside") << "\n";
		l << "- Other end: " << (*Str(r, "host") ? Str(r, "host") : "(no host name)") << "\n";
		l << "  - IP address: " << Str(r, "ip") << " (" << PlaceOf(r) << ")\n";
		l << "- Port: " << port << "/" << proto;
		if (!use.IsEmpty()) l << " (" << use << ")";
		l << "\n";
		if (asking) {
			l << "- Situation: the program is trying to connect right now, and I am asked whether to allow it.\n";
		} else {
			l << "- Seen " << Int(r, "count") << " times (first: " << When(Int(r, "first")) << ", last: "
				<< When(Int(r, "last")) << ")\n";
		}
		l << "- OS: " << osName();
	}
	return l;
}

AiWindow::AiWindow(const Json &record)
		: BWindow(BRect(120, 120, 720, 520), T("Ask an AI"), B_TITLED_WINDOW,
			B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS | B_CLOSE_ON_ESCAPE) {
	fText = new BTextView("text");
	fText->SetWordWrap(true);
	fText->SetText(Question(record.Object()).String());
	BScrollView *scroll = new BScrollView("scroll", fText, 0, false, true);
	scroll->SetExplicitMinSize(BSize(520, 260));
	BPopUpMenu *menu = new BPopUpMenu("");
	const char *const services[][2] = {
		{ "ChatGPT", "https://chatgpt.com/?q=" },
		{ "Claude", "https://claude.ai/new?q=" },
		{ "Microsoft Copilot", "https://copilot.microsoft.com/?q=" },
		{ "Google Gemini", "https://gemini.google.com/app" } };
	for (const auto &s : services) {
		BMessage *m = new BMessage('serv');
		m->AddString("url", s[1]);
		menu->AddItem(new BMenuItem(s[0], m));
	}
	menu->ItemAt(0)->SetMarked(true);
	menu->SetLabelFromMarked(true);
	menu->SetRadioMode(true);
	fService = new BMenuField("service", T("Ask:"), menu);
	BButton *go = new BButton(T("Open in browser"), new BMessage(MSG_OPEN_AI));
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_INSETS)
		.Add(new Paragraph("warn", T("This text will be sent to the service you choose. Check that it contains nothing you want to keep private.")))
		.Add(scroll)
		.Add(fService)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(new BButton(T("Cancel"), new BMessage(B_QUIT_REQUESTED)))
			.Add(go)
		.End();
	go->MakeDefault(true);
	CenterOnScreen();
}

static BString percentEncode(const char *s) {
	BString out;
	for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
		if (isalnum(*p) || strchr("-_.~", *p)) {
			out << (char)*p;
		} else {
			char hex[4];
			snprintf(hex, sizeof(hex), "%%%02X", *p);
			out << hex;
		}
	}
	return out;
}

void AiWindow::MessageReceived(BMessage *message) {
	if (message->what != MSG_OPEN_AI) {
		BWindow::MessageReceived(message);
		return;
	}
	const char *text = fText->Text();
	/* Also on the clipboard: some services don't take it from the address. */
	if (be_clipboard->Lock()) {
		be_clipboard->Clear();
		be_clipboard->Data()->AddData("text/plain", B_MIME_TYPE, text, strlen(text));
		be_clipboard->Commit();
		be_clipboard->Unlock();
	}
	BMenuItem *item = fService->Menu()->FindMarked();
	BString url(item ? item->Message()->GetString("url", "") : "");
	if (url.EndsWith("?q=")) {
		url << percentEncode(text);
	}
	const char *argv[] = { url.String(), NULL };
	be_roster->Launch("application/x-vnd.Be.URL.https", 1, (char **)argv);
	Quit();
}

/* ---- add a filter list ---- */

AddListWindow::AddListWindow(const BMessenger &target)
		: BWindow(BRect(140, 140, 640, 300), T("Add a list…"), B_TITLED_WINDOW,
			B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS | B_CLOSE_ON_ESCAPE | B_NOT_ZOOMABLE),
		fTarget(target) {
	fUrl = new BTextControl(T("Address:"), "https://", NULL);
	fName = new BTextControl(T("Name:"), "", NULL);
	BButton *ok = new BButton(T("OK"), new BMessage(MSG_ADD));
	BGridView *form = new BGridView(B_USE_SMALL_SPACING, B_USE_SMALL_SPACING);
	BLayoutBuilder::Grid<>(form)
		.AddTextControl(fUrl, 0, 0)
		.AddTextControl(fName, 0, 1);
	fUrl->SetExplicitMinSize(BSize(380, B_SIZE_UNSET));
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_INSETS)
		.Add(new Paragraph("help", T("The web address of a filter list in AdGuard/uBlock form (||example.com^), hosts form, or one site per line.")))
		.Add(form)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(new BButton(T("Cancel"), new BMessage(B_QUIT_REQUESTED)))
			.Add(ok)
		.End();
	ok->MakeDefault(true);
	fUrl->MakeFocus(true);
	CenterOnScreen();
}

void AddListWindow::MessageReceived(BMessage *message) {
	if (message->what != MSG_ADD) {
		BWindow::MessageReceived(message);
		return;
	}
	BString url(fUrl->Text()), name(fName->Text());
	url.Trim();
	name.Trim();
	if (url.IsEmpty() || url == "https://") {
		return;
	}
	BMessage add(MSG_ADD_LIST);
	add.AddString("url", url);
	add.AddString("name", name);
	fTarget.SendMessage(&add);
	Quit();
}
