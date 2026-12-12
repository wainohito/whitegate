#include "Widgets.h"
#include <File.h>
#include <IconUtils.h>
#include <Resources.h>
#include <image.h>
#include <map>
#include <string>
#include <string.h>

#include <Alert.h>
#include <Font.h>
#include <LayoutUtils.h>
#include <math.h>

#include <algorithm>

#include "Strings.h"

Paragraph::Paragraph(const char *name, const BString &text, bool bold)
		: BView(name, B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE | B_FRAME_EVENTS), fText(text) {
	SetFont(bold ? be_bold_font : be_plain_font);
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	SetHighUIColor(B_PANEL_TEXT_COLOR);
}

/* Lines for WIDTH, joined with \n into OUT if given. */
int32 Paragraph::_Lines(float width, BString *out) const {
	BFont font;
	GetFont(&font);
	int32 lines = 0;
	BString rest(fText);
	while (true) {
		const int32 newline = rest.FindFirst('\n');
		BString para;
		if (newline >= 0) {
			rest.CopyInto(para, 0, newline);
			rest.Remove(0, newline + 1);
		} else {
			para = rest;
		}
		/* Character by character (UTF-8), keeping where it could last
		 * break between words. */
		while (true) {
			const char *s = para.String();
			const int32 length = para.Length();
			int32 fit = 0, lastSpace = -1;
			while (fit < length) {
				int32 next = fit + 1;
				while (next < length && (s[next] & 0xc0) == 0x80) {
					next++;
				}
				if (font.StringWidth(s, next) > width && fit > 0) {
					break;
				}
				if (s[fit] == ' ') {
					lastSpace = fit;
				}
				fit = next;
			}
			int32 cut = fit, skip = 0;
			if (fit < length && lastSpace > 0 && (unsigned char)s[fit] < 0x80 && s[fit] != ' ') {
				cut = lastSpace;
				skip = 1;
			} else if (fit < length && s[fit] == ' ') {
				skip = 1;
			}
			BString line;
			para.CopyInto(line, 0, cut);
			if (out) {
				if (lines) {
					*out << "\n";
				}
				*out << line;
			}
			lines++;
			if (cut + skip >= length) {
				break;
			}
			para.Remove(0, cut + skip);
		}
		if (newline < 0) {
			break;
		}
	}
	return fText.IsEmpty() ? 0 : lines;
}

static float lineHeight(const BView *view) {
	font_height h;
	view->GetFontHeight(&h);
	return ceilf(h.ascent + h.descent + h.leading) + 1;
}

void Paragraph::GetHeightForWidth(float width, float *min, float *max, float *preferred) {
	const float h = _Lines(width, NULL) * lineHeight(this);
	if (min) *min = h;
	if (max) *max = h;
	if (preferred) *preferred = h;
}

BSize Paragraph::MinSize() {
	return BLayoutUtils::ComposeSize(ExplicitMinSize(), BSize(60, lineHeight(this)));
}

BSize Paragraph::MaxSize() {
	/* Never taller than its lines: extra room goes elsewhere. */
	const float width = Bounds().Width() > 10 ? Bounds().Width() : PreferredSize().width;
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(B_SIZE_UNLIMITED, _Lines(width, NULL) * lineHeight(this)));
}

BSize Paragraph::PreferredSize() {
	/* Wide enough for a line of about 70 letters, wrapped below that. */
	const float width = std::min(StringWidth(fText.String()) + 2, StringWidth("m") * 60);
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(),
		BSize(width, _Lines(width, NULL) * lineHeight(this)));
}

void Paragraph::SetText(const BString &text) {
	if (text != fText) {
		fText = text;
		InvalidateLayout();
		Invalidate();
	}
}

void Paragraph::FrameResized(float, float) {
	Invalidate();
}

void Paragraph::Draw(BRect) {
	BString wrapped;
	_Lines(Bounds().Width(), &wrapped);
	font_height h;
	GetFontHeight(&h);
	float y = ceilf(h.ascent);
	const float step = lineHeight(this);
	int32 from = 0;
	while (from <= wrapped.Length()) {
		int32 to = wrapped.FindFirst('\n', from);
		if (to < 0) {
			to = wrapped.Length();
		}
		DrawString(wrapped.String() + from, to - from, BPoint(0, y));
		y += step;
		from = to + 1;
	}
}

void SetParagraph(Paragraph *view, const BString &text) {
	view->SetText(text);
}

void SetVisible(BView *view, bool visible) {
	if (visible == view->IsHidden(view)) {
		if (visible) {
			view->Show();
		} else {
			view->Hide();
		}
	}
}

void Warn(const BString &text) {
	BAlert *a = new BAlert(T("WhiteGate"), text.String(), T("OK"), NULL, NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	a->SetFlags(a->Flags() | B_CLOSE_ON_ESCAPE);
	a->Go();
}

bool Confirm(const BString &text, const char *yes, bool warning) {
	BAlert *a = new BAlert(T("WhiteGate"), text.String(), T("Cancel"), yes, NULL,
		B_WIDTH_AS_USUAL, warning ? B_WARNING_ALERT : B_IDEA_ALERT);
	a->SetShortcut(0, B_ESCAPE);
	return a->Go() == 1;
}

IconView::IconView(BBitmap *bitmap, float size)
		: BView("icon", B_WILL_DRAW), fBitmap(bitmap) {
	SetExplicitSize(BSize(size - 1, size - 1));
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
}

void IconView::SetBitmap(BBitmap *bitmap) {
	fBitmap = bitmap;
	Invalidate();
}

void IconView::Draw(BRect) {
	if (fBitmap) {
		DrawBitmap(fBitmap, fBitmap->Bounds(), Bounds(), B_FILTER_BITMAP_BILINEAR);
	}
}

static BBitmap *systemIcon(const char *name, float size) {
	image_info info;
	int32 cookie = 0;
	bool found = false;
	while (get_next_image_info(B_CURRENT_TEAM, &cookie, &info) == B_OK) {
		if (strstr(info.name, "libbe.so")) {
			found = true;
			break;
		}
	}
	if (!found) {
		return NULL;
	}
	BFile file(info.name, B_READ_ONLY);
	BResources resources;
	if (resources.SetTo(&file) != B_OK) {
		return NULL;
	}
	size_t length = 0;
	const void *data = resources.LoadResource(B_VECTOR_ICON_TYPE, name, &length);
	BBitmap *b = new BBitmap(BRect(0, 0, size - 1, size - 1), B_RGBA32);
	if (!data || BIconUtils::GetVectorIcon((const uint8 *)data, length, b) != B_OK) {
		delete b;
		return NULL;
	}
	return b;
}

/* A green tick, drawn (the system has none). */
static BBitmap *tick(float size) {
	BBitmap *b = new BBitmap(BRect(0, 0, size - 1, size - 1), B_RGBA32, true);
	BView *v = new BView(b->Bounds(), "tick", B_FOLLOW_NONE, 0);
	b->AddChild(v);
	b->Lock();
	v->SetHighColor(make_color(0, 0, 0, 0));
	v->SetDrawingMode(B_OP_COPY);
	v->FillRect(v->Bounds());
	v->SetDrawingMode(B_OP_ALPHA);
	v->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	v->SetHighColor(make_color(46, 150, 66));
	v->SetPenSize(size / 6.5f);
	v->SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);
	const float k = size / 20;
	BPoint points[] = { BPoint(3.5f * k, 10.5f * k), BPoint(8 * k, 15.5f * k), BPoint(16.5f * k, 4 * k) };
	v->StrokePolygon(points, 3, false);
	v->Sync();
	b->Unlock();
	b->RemoveChild(v);
	delete v;
	return b;
}

BBitmap *StatusBitmap(const char *kind, float size) {
	static std::map<std::string, BBitmap *> made;
	const std::string key = std::string(kind) + "/" + std::to_string((int)size);
	auto it = made.find(key);
	if (it != made.end()) {
		return it->second;
	}
	BBitmap *b = strcmp(kind, "ok") == 0 ? tick(size) : systemIcon(kind, size);
	made[key] = b;
	return b;
}
