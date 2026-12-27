/* WhiteGate on RenkuOS: one program for the window and the questions.
 * Opened from the Deskbar or Tracker, it starts whitegated if need be
 * (Service.h) and shows its window; started at login with --agent (only if
 * the person chose so), it only asks. Quit from its menu, both end. */
#include <Application.h>
#include <MessageRunner.h>
#include <Roster.h>
#include <stdlib.h>
#include <string.h>

#include <map>

#include "DeskbarView.h"
#include "Json.h"
#include "MainWindow.h"
#include "QuestionWindow.h"
#include "Service.h"
#include "Strings.h"
#include "WhiteGate.h"
#include "Widgets.h"
#include "../common/wgclient.h"
#include "../common/wgipc.h"

bool gQuitting = false;

/* whitegated's events, handed to the application's thread. */
static int32 readEvents(void *data) {
	const port_id port = (port_id)(addr_t)data;
	for (;;) {
		const ssize_t size = port_buffer_size(port);
		if (size < 0) {
			return 0; /* the port is gone: the program ends */
		}
		char *buffer = (char *)malloc(size + 1);
		int32 code;
		const ssize_t n = read_port(port, &code, buffer, size);
		if (n >= 0 && code == WG_MSG_EVENT) {
			buffer[n] = 0;
			BMessage m(MSG_EVENT);
			m.AddString("json", buffer);
			be_app->PostMessage(&m);
		}
		free(buffer);
	}
}

class App : public BApplication {
public:
	App() : BApplication(WG_APP_SIGNATURE), fAgentOnly(false), fDaemon(-1), fMain(NULL), fCheck(NULL) {
		T("WhiteGate"); /* the language's table, before any window's thread */
		fEvents = create_port(256, "WhiteGate agent");
		const thread_id t = spawn_thread(readEvents, "WhiteGate events", B_NORMAL_PRIORITY,
			(void *)(addr_t)fEvents);
		resume_thread(t);
	}

	~App() override {
		delete fCheck;
		delete_port(fEvents);
	}

	void ArgvReceived(int32 argc, char **argv) override {
		bool agent = false;
		const char *page = "apps";
		for (int32 i = 1; i < argc; i++) {
			if (strcmp(argv[i], "--agent") == 0) {
				agent = true;
			} else if (strcmp(argv[i], "--show") == 0 && i + 1 < argc) {
				page = argv[++i];
			}
		}
		if (IsLaunching()) {
			fAgentOnly = agent;
			fPage = page;
		} else if (!agent) {
			_ShowMain(page);
		}
	}

	void ReadyToRun() override {
		_CheckDaemon();
		InstallDeskbarItem();
		BMessage check(MSG_CHECK_DAEMON);
		fCheck = new BMessageRunner(be_app_messenger, &check, 2000000);
		if (!fAgentOnly) {
			_ShowMain(fPage.String());
		}
	}

	void MessageReceived(BMessage *message) override {
		switch (message->what) {
		case MSG_EVENT:
			_Event(message->GetString("json", ""));
			break;
		case MSG_CHECK_DAEMON:
			_CheckDaemon();
			InstallDeskbarItem(); /* the Deskbar may have started again */
			break;
		case MSG_QUIT_ALL:
			_QuitAll();
			break;
		case MSG_QUESTION_CLOSED:
			fQuestions.erase(message->GetUInt32("id", 0));
			break;
		case B_SILENT_RELAUNCH:
			_ShowMain("");
			break;
		default:
			BApplication::MessageReceived(message);
		}
	}

	bool QuitRequested() override {
		gQuitting = true;
		return BApplication::QuitRequested();
	}

private:
	void _ShowMain(const char *page) {
		if (!fMain) {
			fMain = new MainWindow;
			fMain->ShowPage(page);
			fMain->Show();
			return;
		}
		BMessage show(MSG_SHOW_MAIN);
		show.AddString("page", page);
		BMessenger(fMain).SendMessage(&show);
	}

	/* whitegated started (again): it knows no one, so say again that
	 * someone here can be asked, and ask what it is waiting on. */
	void _CheckDaemon() {
		EnsureDaemon();
		const port_id daemon = find_port(WG_DAEMON_PORT_NAME);
		if (daemon == fDaemon) {
			return;
		}
		fDaemon = daemon;
		if (daemon >= 0 && wg_register(fEvents, 1) == WG_OK) {
			Json pending = Get("GetPending");
			JsonArray *a = pending.Array();
			for (guint i = 0; i < Len(a); i++) {
				_Ask(ToString(json_array_get_element(a, i)));
			}
		}
		_Changed("service");
	}

	void _QuitAll() {
		if (!Confirm(BString(T("Quit WhiteGate?")) << "\n\n"
				<< T("Until it is opened again, every program can connect anywhere, and nothing is recorded."),
				T("Quit"), true)) {
			return;
		}
		delete fCheck;
		fCheck = NULL;
		StopService();
		RemoveDeskbarItem();
		PostMessage(B_QUIT_REQUESTED);
	}

	void _Changed(const char *what) {
		if (fMain) {
			BMessage m(MSG_CHANGED);
			m.AddString("what", what);
			BMessenger(fMain).SendMessage(&m);
		}
	}

	void _Ask(const BString &json) {
		Json q(json.String());
		const uint32 id = (uint32)Int(q.Object(), "id");
		if (!id) {
			return;
		}
		const auto open = fQuestions.find(id);
		if (open != fQuestions.end()) {
			BMessage update(MSG_QUESTION_UPDATE);
			update.AddString("json", json);
			open->second.SendMessage(&update);
			return;
		}
		QuestionWindow *w = new QuestionWindow(q, (int)fQuestions.size());
		fQuestions[id] = BMessenger(w);
		w->Show();
	}

	void _Event(const char *json) {
		Json e(json);
		JsonObject *o = e.Object();
		const char *signal = Str(o, "signal");
		JsonNode *arg = o ? json_object_get_member(o, "arg") : NULL;
		if (!arg) {
			return;
		}
		if (strcmp(signal, "Ask") == 0 && JSON_NODE_HOLDS_OBJECT(arg)) {
			_Ask(ToString(arg));
		} else if (strcmp(signal, "AskDone") == 0 && JSON_NODE_HOLDS_VALUE(arg)) {
			const auto open = fQuestions.find((uint32)json_node_get_int(arg));
			if (open != fQuestions.end()) {
				open->second.SendMessage(MSG_QUESTION_DONE);
			}
		} else if (strcmp(signal, "Changed") == 0 && JSON_NODE_HOLDS_VALUE(arg)) {
			_Changed(json_node_get_string(arg));
		}
	}

	bool fAgentOnly;
	BString fPage;
	port_id fEvents;
	port_id fDaemon;
	MainWindow *fMain;
	BMessageRunner *fCheck;
	std::map<uint32, BMessenger> fQuestions;
};

int main() {
	App app;
	app.Run();
	return 0;
}
