#include "QuestionWindow.h"

#include <Application.h>
#include <Button.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MessageRunner.h>
#include <Deskbar.h>
#include <Screen.h>

#include <algorithm>
#include <math.h>
#include <StringView.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <string.h>
#include <sys/socket.h>

#include <algorithm>
#include <vector>

#include "Dialogs.h"
#include "Icons.h"
#include "Strings.h"
#include "WhiteGate.h"
#include "Widgets.h"

enum {
	MSG_ANSWER = 'qAns',
	MSG_TICK = 'qTik',
	MSG_SERVER_NAME = 'qNam',
	MSG_ASK_AI = 'qAi '
};

static BString title() {
	BString t(T("WhiteGate"));
	return t << " — " << T("Connection check");
}

/* "And 3 other places: a.com, b.net, c.org": the places the same program
 * tried while the question was shown, answered with it. */
static BString othersText(JsonObject *q) {
	JsonArray *others = Arr(q, "others");
	if (!Len(others)) {
		return BString();
	}
	std::vector<BString> names;
	for (guint i = 0; i < Len(others); i++) {
		JsonObject *o = At(others, i);
		const BString n = *Str(o, "site") ? BString(Str(o, "site")) : PeerName(o);
		bool seen = false;
		for (const BString &m : names) {
			seen = seen || m == n;
		}
		if (!seen) {
			names.push_back(n);
		}
	}
	const int64 more = Int(q, "more");
	BString shown;
	for (size_t i = 0; i < names.size() && i < 12; i++) {
		if (i) {
			shown << (Japanese() ? "、" : ", ");
		}
		shown << names[i];
	}
	if (names.size() > 12 || more > 0) {
		shown << " …";
	}
	BString total;
	total << (int64)(Len(others) + more);
	return Fmt(T("And %1 other places, answered together:"), total) << "\n" << shown;
}

struct Lookup {
	BMessenger to;
	BString ip;
};

/* The address' own name (it often says whose server it is). */
static int32 lookupName(void *data) {
	Lookup *l = (Lookup *)data;
	struct sockaddr_storage ss = {};
	socklen_t len = 0;
	struct sockaddr_in *v4 = (struct sockaddr_in *)&ss;
	struct sockaddr_in6 *v6 = (struct sockaddr_in6 *)&ss;
	if (inet_pton(AF_INET, l->ip.String(), &v4->sin_addr) == 1) {
		v4->sin_family = AF_INET;
		len = sizeof(*v4);
	} else if (inet_pton(AF_INET6, l->ip.String(), &v6->sin6_addr) == 1) {
		v6->sin6_family = AF_INET6;
		len = sizeof(*v6);
	}
	char host[1025] = "";
	if (len == 0 || getnameinfo((struct sockaddr *)&ss, len, host, sizeof(host), NULL, 0, NI_NAMEREQD) != 0
			|| l->ip == host) {
		host[0] = 0;
	}
	BMessage m(MSG_SERVER_NAME);
	m.AddString("name", host);
	l->to.SendMessage(&m);
	delete l;
	return 0;
}

static BMessage *answerMessage(bool allow, const char *remember) {
	BMessage *m = new BMessage(MSG_ANSWER);
	m->AddBool("allow", allow);
	m->AddString("remember", remember);
	return m;
}

QuestionWindow::QuestionWindow(const Json &question, int stacked)
		: BWindow(BRect(0, 0, 539, 199), title().String(), B_TITLED_WINDOW_LOOK,
			B_FLOATING_ALL_WINDOW_FEEL,
			B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS,
			B_ALL_WORKSPACES),
		fQuestion(question), fFinished(false), fServerName(NULL) {
	JsonObject *q = fQuestion.Object();
	fId = (uint32)Int(q, "id");
	const bool in = strcmp(Str(q, "dir"), "in") == 0;
	const char *host = Str(q, "host");
	const char *ip = Str(q, "ip");

	/* Who, and to where, in plain words; the numbers below. */
	BString head;
	if (in) {
		head << T("Someone outside wants to connect to") << "\n" << ProgramName(q);
	} else {
		head << ProgramName(q) << " " << T("wants to connect to") << "\n"
			<< (*host ? host : T("a place whose name isn't known"));
	}
	BGroupView *texts = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	texts->SetExplicitMinSize(BSize(440, B_SIZE_UNSET));
	texts->AddChild(new Paragraph("title", head, true));

	/* The facts, a name and its value a line: the names as wide as the
	 * widest of them, the values right after (as the Debian version's). */
	std::vector<std::pair<BStringView *, BStringView *>> lines;
	auto line = [&](const char *key, const BString &value) -> BStringView * {
		if (value.IsEmpty()) {
			return NULL;
		}
		BStringView *k = new BStringView(NULL, key);
		BStringView *v = new BStringView(NULL, value.String());
		lines.push_back({ k, v });
		return v;
	};
	BString place;
	place << (*host ? host : T("Name not known")) << " (" << PlaceOf(q) << ")";
	line(in ? T("From") : T("Place"), place);
	if (!*host) {
		fServerName = line(T("Server name"), T("Looking up…"));
	}
	BStringView *ipValue = line(T("IP address"), ip);
	if (ipValue) {
		lines.back().first->SetHighUIColor(B_PANEL_TEXT_COLOR, B_LIGHTEN_1_TINT);
		ipValue->SetHighUIColor(B_PANEL_TEXT_COLOR, B_LIGHTEN_1_TINT);
	}
	BString use = PortUse(Int(q, "port"), Str(q, "proto"));
	BString numbers;
	numbers.SetToFormat("%lld/%s", (long long)Int(q, "port"), Str(q, "proto"));
	line(T("For"), use.IsEmpty() ? numbers : use << " (" << numbers << ")");
	line(T("Path"), Str(q, "exe"));
	float names = 0;
	for (const auto &l : lines) {
		names = std::max(names, be_plain_font->StringWidth(l.first->Text()));
	}
	BGroupView *facts = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	for (const auto &l : lines) {
		l.first->SetExplicitSize(BSize(ceilf(names) + 4, B_SIZE_UNSET));
		l.second->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
		BGroupView *one = new BGroupView(B_HORIZONTAL, B_USE_DEFAULT_SPACING);
		one->AddChild(l.first);
		one->AddChild(l.second);
		facts->AddChild(one);
	}
	texts->AddChild(facts);

	if (!in) {
		const bool newPlace = strcmp(Str(q, "ask"), "host") == 0;
		BString why = newPlace ? T("This place is new for this app.") : T("This app has not been allowed yet.");
		/* A browser's answer is for the whole site. */
		if (newPlace && *Str(q, "site")) {
			why << "\n" << Fmt(T("The answer also applies to the rest of %1."), Str(q, "site"));
		}
		texts->AddChild(new Paragraph("why", why));
	}
	fOthers = new Paragraph("others", othersText(q));
	texts->AddChild(fOthers);
	SetVisible(fOthers, !fOthers->Text().IsEmpty());

	fLeft = (int32)Int(q, "seconds", 30);
	BString count;
	count << fLeft;
	fCount = new BStringView("count", Fmt(T("Refused automatically in %1 s."), count).String());

	BButton *refuse = new BButton(T("Refuse"), answerMessage(false, "once"));
	BButton *once = new BButton(T("Only this time"), answerMessage(true, "once"));
	BButton *hour = in ? new BButton(T("Only for an hour"), answerMessage(true, "hour")) : NULL;
	BButton *allow = new BButton(T("Allow"), answerMessage(true, "always"));
	BButton *ai = new BButton(T("What is this? Ask an AI…"), new BMessage(MSG_ASK_AI));
	BGroupLayout *buttons = BLayoutBuilder::Group<>(B_HORIZONTAL).Add(ai).AddGlue().Add(refuse).Add(once);
	if (hour) {
		buttons->AddView(hour);
	}
	buttons->AddView(allow);

	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_INSETS)
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
			.AddGroup(B_VERTICAL, 0)
				.Add(new IconView(ProgramIcon(q, B_LARGE_ICON), 32))
				.AddGlue()
			.End()
			.Add(texts)
		.End()
		.Add(fCount)
		.Add(buttons);
	/* Nothing is allowed by pressing Return without looking. */
	refuse->MakeDefault(true);

	if (fServerName) {
		Lookup *l = new Lookup{ BMessenger(this), ip };
		const thread_id t = spawn_thread(lookupName, "WhiteGate lookup", B_LOW_PRIORITY, l);
		if (t < 0 || resume_thread(t) != B_OK) {
			delete l;
			fServerName->SetText(T("None"));
		}
	}
	BMessage tick(MSG_TICK);
	fTick = new BMessageRunner(BMessenger(this), &tick, 1000000);

	ResizeTo(540, 100);
	_FitHeight();
	/* Top right, stacked, like other notices; beside the Deskbar when it
	 * is there, not over it. */
	const BRect screen = BScreen(this).Frame();
	float right = screen.right - 24;
	const BRect deskbar = BDeskbar().Frame();
	if (deskbar.IsValid() && deskbar.left > screen.Width() / 2 && deskbar.top < screen.top + 200)
		right = deskbar.left - 12;
	MoveTo(right - Bounds().Width(), screen.top + 40 + stacked * 36);
}

QuestionWindow::~QuestionWindow() {
	delete fTick;
	BMessage closed(MSG_QUESTION_CLOSED);
	closed.AddUInt32("id", fId);
	be_app->PostMessage(&closed);
}

/* False only when this program may not answer: the window stays. */
static bool send(uint32 id, JsonObject *q, bool allow, const char *remember) {
	/* An app allowed for good: only the local network, if that's where
	 * it was going. */
	const char *net = Bool(q, "lan") && strcmp(Str(q, "ask"), "app") == 0 ? "lan" : "internet";
	BString answer, args;
	answer.SetToFormat("{\"allow\":%s,\"remember\":\"%s\",\"net\":\"%s\"}", allow ? "true" : "false",
		remember, net);
	args << "[" << id << "," << Quote(answer.String()) << "]";
	const BString error = Change("Answer", args);
	if (error == T("Only WhiteGate's own programs can change WhiteGate.")) {
		Warn(error);
		return false;
	}
	/* Otherwise answered, or already answered elsewhere or expired. */
	return true;
}

void QuestionWindow::MessageReceived(BMessage *message) {
	switch (message->what) {
	case MSG_ANSWER:
		if (send(fId, fQuestion.Object(), message->GetBool("allow", false),
				message->GetString("remember", "once"))) {
			_Close();
		}
		break;
	case MSG_TICK: {
		if (--fLeft <= 0) {
			_Close(); /* whitegated refuses it itself */
			break;
		}
		BString count;
		count << fLeft;
		fCount->SetText(Fmt(T("Refused automatically in %1 s."), count).String());
		break;
	}
	case MSG_SERVER_NAME:
		if (fServerName) {
			const char *name = message->GetString("name", "");
			fServerName->SetText(*name ? name : T("None"));
		}
		break;
	case MSG_QUESTION_UPDATE: {
		/* The same question with more places. */
		Json q(message->GetString("json", NULL));
		if (q.Object()) {
			fQuestion = q;
			SetParagraph(fOthers, othersText(q.Object()));
			SetVisible(fOthers, !fOthers->Text().IsEmpty());
			_FitHeight();
		}
		break;
	}
	case MSG_QUESTION_DONE:
		_Close();
		break;
	case MSG_ASK_AI:
		/* A window of its own: the question may close (answered, or its
		 * time up) while the person is still reading it. */
	{
		/* Floating as the question does, below it: not hidden behind it. */
		AiWindow *ai = new AiWindow(fQuestion);
		ai->SetFeel(B_FLOATING_ALL_WINDOW_FEEL);
		const BRect screen = BScreen(this).Frame();
		float top = Frame().bottom + 30;
		if (top + ai->Frame().Height() > screen.bottom)
			top = screen.bottom - ai->Frame().Height() - 10;
		ai->MoveTo(std::max(screen.left + 10, Frame().right - ai->Frame().Width()), top);
		ai->Show();
	}
		break;
	default:
		BWindow::MessageReceived(message);
	}
}

/* As tall as its text at its width (it grows when places are added). */
void QuestionWindow::_FitHeight() {
	float width = std::max(Bounds().Width(), GetLayout()->MinSize().width);
	float min = 0, max = 0, preferred = 0;
	if (GetLayout()->HasHeightForWidth()) {
		GetLayout()->GetHeightForWidth(width, &min, &max, &preferred);
	} else {
		preferred = GetLayout()->PreferredSize().height;
	}
	ResizeTo(width, std::max(preferred, min));
}

void QuestionWindow::_Close() {
	fFinished = true;
	Quit();
}

/* Closed with the window's button: refused, this time. */
bool QuestionWindow::QuitRequested() {
	if (!fFinished && !gQuitting) {
		send(fId, fQuestion.Object(), false, "once");
	}
	fFinished = true;
	return true;
}
