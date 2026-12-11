/* Windows opened from the pages: a place's details, asking an AI about
 * a connection, adding a filter list. */
#ifndef WG_DIALOGS_H
#define WG_DIALOGS_H

#include <Messenger.h>
#include <Window.h>

#include <vector>

#include "Json.h"

class BMenuField;
class BTextControl;
class BTextView;

/* One record: program, place, port, times; and the places reached at the
 * same time (a web page and what it loaded). */
class DetailWindow : public BWindow {
public:
	DetailWindow(const Json &record, const std::vector<Json> &together);
	void MessageReceived(BMessage *message) override;
private:
	Json fRecord;
};

/* The connection described for an AI, shown first (it is sent where the
 * person chooses), then opened in the browser. */
class AiWindow : public BWindow {
public:
	explicit AiWindow(const Json &record);
	void MessageReceived(BMessage *message) override;
	static BString Question(JsonObject *r);
private:
	BTextView *fText;
	BMenuField *fService;
};

/* A filter list's address and name; sent to TARGET as MSG_ADD_LIST
 * ("url", "name"). */
class AddListWindow : public BWindow {
public:
	AddListWindow(const BMessenger &target);
	void MessageReceived(BMessage *message) override;
private:
	BMessenger fTarget;
	BTextControl *fUrl;
	BTextControl *fName;
};

enum {
	MSG_ADD_LIST = 'aAdd'
};

#endif
