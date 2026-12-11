/* "Firefox wants to connect to www.example.com": one question from
 * whitegated, until it is answered or its time is up. */
#ifndef WG_QUESTION_WINDOW_H
#define WG_QUESTION_WINDOW_H

#include <Window.h>

#include "Json.h"

class BButton;
class BMessageRunner;
class BStringView;
class Paragraph;

class QuestionWindow : public BWindow {
public:
	/* STACKED: how many are open already (each one a little lower). */
	QuestionWindow(const Json &question, int stacked);
	~QuestionWindow() override;
	void MessageReceived(BMessage *message) override;
	bool QuitRequested() override;
private:
	void _Answer(bool allow, const char *remember);
	void _Close();
	void _FitHeight();
	Json fQuestion;
	uint32 fId;
	bool fFinished;
	int32 fLeft;
	BStringView *fCount;
	BStringView *fServerName;
	Paragraph *fOthers;
	BMessageRunner *fTick;
};

#endif
