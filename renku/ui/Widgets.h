/* Small pieces the windows share. */
#ifndef WG_WIDGETS_H
#define WG_WIDGETS_H

#include <Bitmap.h>
#include <String.h>
#include <View.h>

/* Text that wraps to the width it is given (Japanese anywhere, English
 * between words), as tall as its lines. */
class Paragraph : public BView {
public:
	Paragraph(const char *name, const BString &text, bool bold = false);
	void SetText(const BString &text);
	const BString &Text() const { return fText; }
	bool HasHeightForWidth() override { return true; }
	void GetHeightForWidth(float width, float *min, float *max, float *preferred) override;
	BSize MinSize() override;
	BSize PreferredSize() override;
	BSize MaxSize() override;
	void Draw(BRect update) override;
	void FrameResized(float width, float height) override;
private:
	int32 _Lines(float width, BString *out) const;
	BString fText;
};
void SetParagraph(Paragraph *view, const BString &text);
/* Shows or hides VIEW (by its own state: a page not on screen counts
 * as hidden otherwise). */
void SetVisible(BView *view, bool visible);
/* A message with an OK button. */
void Warn(const BString &text);
/* TEXT, with YES and Cancel: true if YES was chosen. */
bool Confirm(const BString &text, const char *yes, bool warning = false);

/* A fixed-size picture. */
class IconView : public BView {
public:
	IconView(BBitmap *bitmap, float size);
	void SetBitmap(BBitmap *bitmap);
	void Draw(BRect update) override;
private:
	BBitmap *fBitmap;
};

/* The picture at the start of the window's banner, as the Debian version's:
 * KIND "ok" (a green tick), "info", "warn" or "stop" (the system's own, as
 * in its alerts). Kept: don't delete it. */
BBitmap *StatusBitmap(const char *kind, float size);

#endif
