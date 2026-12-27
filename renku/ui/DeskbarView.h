/* WhiteGate in the Deskbar: its state at a glance, and a menu to open the
 * window, pause or quit. Runs inside the Deskbar, loaded from WhiteGate's
 * own program file; on 32-bit, where the Deskbar is a gcc 2 program, from
 * WhiteGate-Deskbar (../deskbar), so this file is compiled by gcc 2 too. */
#ifndef WG_DESKBAR_VIEW_H
#define WG_DESKBAR_VIEW_H

#include <String.h>
#include <View.h>

#if __GNUC__ < 3
#define override
#endif

class BBitmap;
class BMessageRunner;

#define WG_DESKBAR_NAME "WhiteGate"
#ifdef __i386__
#define WG_DESKBAR_SIGNATURE "application/x-vnd.WhiteGate-Deskbar"
#else
#define WG_DESKBAR_SIGNATURE "application/x-vnd.WhiteGate"
#endif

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

/* Puts WhiteGate's item in the Deskbar, if it isn't there yet. It is there
 * while WhiteGate runs: the Deskbar doesn't keep it. */
void InstallDeskbarItem();
void RemoveDeskbarItem();

#endif
