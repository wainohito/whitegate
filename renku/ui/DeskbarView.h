/* WhiteGate in the Deskbar: its state at a glance, and a menu to open the
 * window or pause. Runs inside the Deskbar (loaded from WhiteGate's own
 * program file). */
#ifndef WG_DESKBAR_VIEW_H
#define WG_DESKBAR_VIEW_H

#include <String.h>
#include <View.h>

class BBitmap;
class BMessageRunner;

#define WG_DESKBAR_NAME "WhiteGate"

class DeskbarView : public BView {
public:
	explicit DeskbarView(BRect frame);
	explicit DeskbarView(BMessage *archive);
	~DeskbarView() override;
	static BArchivable *Instantiate(BMessage *archive);
	status_t Archive(BMessage *archive, bool deep = true) const override;
	void AttachedToWindow() override;
	void DetachedFromWindow() override;
	void Draw(BRect update) override;
	void MouseDown(BPoint where) override;
	void MessageReceived(BMessage *message) override;
private:
	void _Init();
	void _Poll();
	BBitmap *fIcon;
	BMessageRunner *fPoll;
	BString fMode;	/* "" when whitegated isn't running */
	bool fPaused;
	int32 fWaiting;	/* questions not answered yet */
};

/* Puts WhiteGate's item in the Deskbar, if it isn't there yet. */
void InstallDeskbarItem();

#endif
