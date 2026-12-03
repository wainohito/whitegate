#include "nextspacestyle.h"

#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QStyleFactory>
#include <QStyleOption>
#include <QXmlStreamReader>
#include <algorithm>

namespace {

/* NEXTSPACE's greys (GNUstep's NeXT colours) */
const QColor FACE(0xAA, 0xAA, 0xAA);   /* windows, buttons */
const QColor DARK(0x55, 0x55, 0x55);   /* bezel shadows, scroll bar track */
const QColor LIGHT(Qt::white);
const QColor BLACK(Qt::black);
const QColor TAB_BACK(0x99, 0x99, 0x99); /* tabs behind the selected one */

constexpr int SCROLLER = 18;    /* scroll bar width, arrow buttons, knob minimum */
constexpr int INDICATOR = 15;   /* switch and radio button */

/* A NeXT bezel, 2 pixels: raised (buttons) or sunken (fields, lists). */
void bezel(QPainter *p, const QRect &r, bool raised, const QColor *fill = nullptr) {
	if (r.width() < 2 || r.height() < 2) {
		return;
	}
	p->save();
	p->setRenderHint(QPainter::Antialiasing, false);
	if (fill) {
		p->fillRect(r, *fill);
	}
	const int x0 = r.left(), y0 = r.top(), x1 = r.right(), y1 = r.bottom();
	auto line = [p](const QColor &c, int ax, int ay, int bx, int by) {
		p->setPen(c);
		p->drawLine(ax, ay, bx, by);
	};
	if (raised) {
		line(LIGHT, x0, y0, x1 - 1, y0);           /* top, left: white */
		line(LIGHT, x0, y0, x0, y1 - 1);
		line(BLACK, x0, y1, x1, y1);               /* bottom, right: black */
		line(BLACK, x1, y0, x1, y1);
		line(DARK, x0 + 1, y1 - 1, x1 - 1, y1 - 1); /* and dark grey inside */
		line(DARK, x1 - 1, y0 + 1, x1 - 1, y1 - 1);
	} else {
		line(DARK, x0, y0, x1, y0);                /* top, left: dark grey, black inside */
		line(DARK, x0, y0, x0, y1);
		line(BLACK, x0 + 1, y0 + 1, x1 - 1, y0 + 1);
		line(BLACK, x0 + 1, y0 + 1, x0 + 1, y1 - 1);
		line(LIGHT, x0 + 1, y1, x1, y1);           /* bottom, right: white */
		line(LIGHT, x1, y0 + 1, x1, y1);
	}
	p->restore();
}

/* A raised button face; pressed: white, the bezel turned in. */
void button(QPainter *p, const QRect &r, bool pressed) {
	if (pressed) {
		p->save();
		p->setRenderHint(QPainter::Antialiasing, false);
		p->fillRect(r, LIGHT);
		p->setPen(BLACK);
		p->drawLine(r.topLeft(), r.topRight());
		p->drawLine(r.topLeft(), r.bottomLeft());
		p->setPen(DARK);
		p->drawLine(r.left() + 1, r.top() + 1, r.right() - 1, r.top() + 1);
		p->drawLine(r.left() + 1, r.top() + 1, r.left() + 1, r.bottom() - 1);
		p->setPen(FACE);
		p->drawLine(r.bottomLeft(), r.bottomRight());
		p->drawLine(r.topRight(), r.bottomRight());
		p->restore();
	} else {
		bezel(p, r, true, &FACE);
	}
}

/* A black triangle pointing up, down, left or right, in r. */
void arrow(QPainter *p, const QRect &r, Qt::ArrowType dir, bool enabled) {
	const QPointF c = QRectF(r).center();
	const qreal a = std::min(r.width(), r.height()) * 0.24;
	QPolygonF t;
	switch (dir) {
	case Qt::UpArrow: t << QPointF(c.x(), c.y() - a) << QPointF(c.x() + a, c.y() + a * 0.7)
		<< QPointF(c.x() - a, c.y() + a * 0.7); break;
	case Qt::DownArrow: t << QPointF(c.x(), c.y() + a) << QPointF(c.x() + a, c.y() - a * 0.7)
		<< QPointF(c.x() - a, c.y() - a * 0.7); break;
	case Qt::LeftArrow: t << QPointF(c.x() - a, c.y()) << QPointF(c.x() + a * 0.7, c.y() - a)
		<< QPointF(c.x() + a * 0.7, c.y() + a); break;
	default: t << QPointF(c.x() + a, c.y()) << QPointF(c.x() - a * 0.7, c.y() - a)
		<< QPointF(c.x() - a * 0.7, c.y() + a); break;
	}
	p->save();
	p->setRenderHint(QPainter::Antialiasing, true);
	p->setPen(Qt::NoPen);
	if (!enabled) {
		p->setBrush(LIGHT);
		p->drawPolygon(t.translated(1, 1));
	}
	p->setBrush(enabled ? BLACK : DARK);
	p->drawPolygon(t);
	p->restore();
}

/* The return key glyph of the default button (NeXT's ⏎) */
void returnGlyph(QPainter *p, const QRect &r, bool enabled) {
	const int x = r.left(), y = r.center().y();
	auto draw = [&](const QColor &c, int dx, int dy) {
		p->setPen(QPen(c, 1));
		p->drawLine(x + 2 + dx, y + dy, x + 10 + dx, y + dy);       /* the stroke */
		p->drawLine(x + 10 + dx, y + dy, x + 10 + dx, y - 5 + dy);  /* up */
		p->drawLine(x + 2 + dx, y + dy, x + 5 + dx, y - 3 + dy);    /* the head */
		p->drawLine(x + 2 + dx, y + dy, x + 5 + dx, y + 3 + dy);
	};
	p->save();
	p->setRenderHint(QPainter::Antialiasing, false);
	draw(LIGHT, 1, 1);
	draw(enabled ? BLACK : DARK, 0, 0);
	p->restore();
}
constexpr int RETURN_GLYPH = 16;

bool isDefault(const QStyleOption *o) {
	const auto *b = qstyleoption_cast<const QStyleOptionButton *>(o);
	return b && (b->features & QStyleOptionButton::DefaultButton);
}

/* Preferences > Font: NSFont and NSFontSize of NSGlobalDomain */
QFont nextspaceFont(QFont font) {
	QFile f(QDir::homePath() + "/Library/Preferences/NSGlobalDomain.plist");
	QString name, size;
	if (f.open(QIODevice::ReadOnly)) {
		QXmlStreamReader x(&f);
		QString key;
		while (!x.atEnd()) {
			if (x.readNext() != QXmlStreamReader::StartElement) {
				continue;
			}
			if (x.name() == QLatin1String("key")) {
				key = x.readElementText();
			} else if (!key.isEmpty()) {
				const QString v = x.readElementText();
				if (key == "NSFont") name = v;
				else if (key == "NSFontSize") size = v;
				key.clear();
			}
		}
	}
	if (!name.isEmpty()) {
		/* a PostScript name (NotoSansCJKjp-Regular): fontconfig knows its family */
		QProcess fc;
		fc.start("fc-match", { "-f", "%{family[0]}", ":postscriptname=" + name });
		if (fc.waitForFinished(2000) && fc.exitCode() == 0) {
			const QString family = QString::fromUtf8(fc.readAllStandardOutput()).trimmed();
			if (!family.isEmpty()) {
				font.setFamily(family);
			}
		}
	}
	const int px = size.toInt();
	font.setPixelSize(px >= 8 && px <= 32 ? px : 12);
	return font;
}

} // namespace

NextSpaceStyle::NextSpaceStyle() : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion"))) {
}

void NextSpaceStyle::polish(QApplication *app) {
	QProxyStyle::polish(app);
	QApplication::setFont(nextspaceFont(QApplication::font()));
}

void NextSpaceStyle::polish(QPalette &p) {
	QProxyStyle::polish(p);
	for (QPalette::ColorGroup g : { QPalette::Active, QPalette::Inactive, QPalette::Disabled }) {
		p.setColor(g, QPalette::Window, FACE);
		p.setColor(g, QPalette::Button, FACE);
		p.setColor(g, QPalette::Base, g == QPalette::Disabled ? FACE : LIGHT);
		p.setColor(g, QPalette::AlternateBase, QColor(0xEE, 0xEE, 0xEE));
		p.setColor(g, QPalette::WindowText, g == QPalette::Disabled ? DARK : BLACK);
		p.setColor(g, QPalette::ButtonText, g == QPalette::Disabled ? DARK : BLACK);
		p.setColor(g, QPalette::Text, g == QPalette::Disabled ? DARK : BLACK);
		p.setColor(g, QPalette::PlaceholderText, DARK);
		/* selections in white lists and fields: light grey, black text */
		p.setColor(g, QPalette::Highlight, FACE);
		p.setColor(g, QPalette::HighlightedText, BLACK);
		p.setColor(g, QPalette::Light, LIGHT);
		p.setColor(g, QPalette::Midlight, QColor(0xC3, 0xC3, 0xC3));
		p.setColor(g, QPalette::Mid, QColor(0x88, 0x88, 0x88));
		p.setColor(g, QPalette::Dark, DARK);
		p.setColor(g, QPalette::Shadow, BLACK);
		p.setColor(g, QPalette::ToolTipBase, QColor(0xFF, 0xFF, 0xE0));
		p.setColor(g, QPalette::ToolTipText, BLACK);
	}
}

void NextSpaceStyle::polish(QWidget *widget) {
	QProxyStyle::polish(widget);
	/* menus are grey: their selected item is white (a NEXTSPACE menu's) */
	if (qobject_cast<QMenu *>(widget)) {
		QPalette p = widget->palette();
		p.setColor(QPalette::Highlight, LIGHT);
		p.setColor(QPalette::HighlightedText, BLACK);
		widget->setPalette(p);
	}
}

int NextSpaceStyle::pixelMetric(PixelMetric metric, const QStyleOption *option,
		const QWidget *widget) const {
	switch (metric) {
	case PM_ScrollBarExtent:
	case PM_ScrollBarSliderMin:
		return SCROLLER;
	case PM_IndicatorWidth:
	case PM_IndicatorHeight:
	case PM_ExclusiveIndicatorWidth:
	case PM_ExclusiveIndicatorHeight:
		return INDICATOR;
	case PM_DefaultFrameWidth:
		return 2;
	case PM_ButtonShiftHorizontal:
	case PM_ButtonShiftVertical:
		return 0;
	default:
		return QProxyStyle::pixelMetric(metric, option, widget);
	}
}

int NextSpaceStyle::styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget,
		QStyleHintReturn *returnData) const {
	switch (hint) {
	case SH_DialogButtonLayout:
		return QDialogButtonBox::MacLayout;  /* the default button at the right */
	case SH_ScrollBar_Transient:
		return 0;
	case SH_ScrollBar_ContextMenu:
		return 0;
	default:
		return QProxyStyle::styleHint(hint, option, widget, returnData);
	}
}

QSize NextSpaceStyle::sizeFromContents(ContentsType type, const QStyleOption *option,
		const QSize &size, const QWidget *widget) const {
	QSize s = QProxyStyle::sizeFromContents(type, option, size, widget);
	if (type == CT_PushButton) {
		if (isDefault(option)) {
			s.rwidth() += RETURN_GLYPH;
		}
		s.setHeight(std::max(s.height(), 24));
	}
	return s;
}

void NextSpaceStyle::drawPrimitive(PrimitiveElement element, const QStyleOption *option,
		QPainter *painter, const QWidget *widget) const {
	const QRect r = option->rect;
	const bool enabled = option->state & State_Enabled;
	const bool down = option->state & (State_Sunken | State_On);
	switch (element) {
	case PE_PanelButtonCommand:
	case PE_PanelButtonBevel:
	case PE_PanelButtonTool:
		if (element == PE_PanelButtonTool && !(option->state & (State_Raised | State_Sunken | State_On))) {
			return;  /* a flat tool button */
		}
		button(painter, r, down);
		return;
	case PE_FrameDefaultButton:
	case PE_FrameFocusRect:
		return;  /* NEXTSPACE shows the default button with ⏎, no focus rings */
	case PE_PanelLineEdit: {
		const auto *f = qstyleoption_cast<const QStyleOptionFrame *>(option);
		painter->fillRect(f && f->lineWidth > 0 ? r.adjusted(2, 2, -2, -2) : r,
			option->palette.color(QPalette::Base));
		if (f && f->lineWidth > 0) {
			bezel(painter, r, false);
		}
		return;
	}
	case PE_FrameLineEdit:
		bezel(painter, r, false);
		return;
	case PE_Frame: {
		/* scroll areas, lists, sunken or raised panels */
		const auto *f = qstyleoption_cast<const QStyleOptionFrame *>(option);
		if (f && f->lineWidth <= 0) {
			return;
		}
		bezel(painter, r, option->state & State_Raised);
		return;
	}
	case PE_FrameTabWidget:
		bezel(painter, r, true);
		return;
	case PE_FrameGroupBox: {
		painter->save();
		painter->setPen(DARK);
		painter->drawRect(r.adjusted(0, 0, -2, -2));
		painter->setPen(LIGHT);
		painter->drawRect(r.adjusted(1, 1, -1, -1));
		painter->restore();
		return;
	}
	case PE_FrameMenu:
		bezel(painter, r, true);
		return;
	case PE_PanelMenu:
		painter->fillRect(r, FACE);
		return;
	case PE_PanelTipLabel:
		painter->save();
		painter->fillRect(r, option->palette.color(QPalette::ToolTipBase));
		painter->setPen(BLACK);
		painter->drawRect(r.adjusted(0, 0, -1, -1));
		painter->restore();
		return;
	case PE_IndicatorCheckBox: {
		/* a NeXT switch: a small raised button, a check when on */
		QRect b(r.topLeft(), QSize(INDICATOR, INDICATOR));
		b.moveCenter(r.center());
		const bool pressed = option->state & State_Sunken;
		button(painter, b, pressed);
		painter->save();
		painter->setRenderHint(QPainter::Antialiasing, true);
		painter->setPen(QPen(enabled ? BLACK : DARK, 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
		if (option->state & State_NoChange) {
			painter->drawLine(b.left() + 4, b.center().y(), b.right() - 4, b.center().y());
		} else if (option->state & State_On) {
			QPolygonF check;
			check << QPointF(b.left() + 3.5, b.top() + 7.5) << QPointF(b.left() + 6.5, b.top() + 10.5)
				<< QPointF(b.right() - 2.5, b.top() + 3.5);
			painter->drawPolyline(check);
		}
		painter->restore();
		return;
	}
	case PE_IndicatorRadioButton: {
		/* a sunken circle; on: a white dot in it */
		QRectF c(0, 0, INDICATOR - 1, INDICATOR - 1);
		c.moveCenter(QRectF(r).center());
		painter->save();
		painter->setRenderHint(QPainter::Antialiasing, true);
		painter->setPen(Qt::NoPen);
		painter->setBrush(option->state & State_Sunken ? LIGHT : FACE);
		painter->drawEllipse(c);
		painter->setBrush(Qt::NoBrush);
		painter->setPen(QPen(DARK, 1.5));
		painter->drawArc(c.adjusted(0.75, 0.75, -0.75, -0.75), 45 * 16, 180 * 16);
		painter->setPen(QPen(LIGHT, 1.5));
		painter->drawArc(c.adjusted(0.75, 0.75, -0.75, -0.75), 225 * 16, 180 * 16);
		painter->setPen(QPen(BLACK, 1));
		painter->drawArc(c.adjusted(2, 2, -2, -2), 45 * 16, 180 * 16);
		if (option->state & State_On) {
			const QRectF dot = c.adjusted(3.5, 3.5, -3.5, -3.5);
			painter->setPen(Qt::NoPen);
			painter->setBrush(enabled ? LIGHT : QColor(0xC3, 0xC3, 0xC3));
			painter->drawEllipse(dot);
			painter->setPen(QPen(DARK, 1));
			painter->setBrush(Qt::NoBrush);
			painter->drawArc(dot, 225 * 16, 180 * 16);
		}
		painter->restore();
		return;
	}
	default:
		break;
	}
	QProxyStyle::drawPrimitive(element, option, painter, widget);
}

void NextSpaceStyle::drawControl(ControlElement element, const QStyleOption *option,
		QPainter *painter, const QWidget *widget) const {
	const QRect r = option->rect;
	switch (element) {
	case CE_PushButtonBevel:
		drawPrimitive(PE_PanelButtonCommand, option, painter, widget);
		return;
	case CE_PushButtonLabel:
		if (isDefault(option)) {
			const bool enabled = option->state & State_Enabled;
			QStyleOptionButton b = *qstyleoption_cast<const QStyleOptionButton *>(option);
			b.rect = r.adjusted(0, 0, -RETURN_GLYPH, 0);
			QProxyStyle::drawControl(element, &b, painter, widget);
			returnGlyph(painter, QRect(r.right() - RETURN_GLYPH - 2, r.top(), RETURN_GLYPH, r.height()),
				enabled);
			return;
		}
		break;
	case CE_HeaderSection:
		/* list column titles: raised grey */
		button(painter, r, option->state & State_Sunken);
		return;
	case CE_TabBarTabShape: {
		const auto *tab = qstyleoption_cast<const QStyleOptionTab *>(option);
		if (!tab || (tab->shape != QTabBar::RoundedNorth && tab->shape != QTabBar::TriangularNorth)) {
			break;
		}
		const bool selected = option->state & State_Selected;
		/* the selected tab is part of the page; the others a little lower, darker */
		QRect t = selected ? r.adjusted(0, 0, 0, 1) : r.adjusted(0, 3, 0, 0);
		painter->save();
		painter->setRenderHint(QPainter::Antialiasing, false);
		painter->fillRect(t.adjusted(1, 1, -1, 0), selected ? FACE : TAB_BACK);
		painter->setPen(LIGHT);
		painter->drawLine(t.left(), t.bottom(), t.left(), t.top() + 2);
		painter->drawLine(t.left(), t.top() + 2, t.left() + 2, t.top());
		painter->drawLine(t.left() + 2, t.top(), t.right() - 2, t.top());
		painter->setPen(BLACK);
		painter->drawLine(t.right() - 1, t.top() + 1, t.right(), t.top() + 2);
		painter->drawLine(t.right(), t.top() + 2, t.right(), t.bottom());
		painter->setPen(DARK);
		painter->drawLine(t.right() - 1, t.top() + 2, t.right() - 1, t.bottom());
		if (!selected) {
			painter->setPen(LIGHT);
			painter->drawLine(r.left(), r.bottom(), r.right(), r.bottom());
		}
		painter->restore();
		return;
	}
	default:
		break;
	}
	QProxyStyle::drawControl(element, option, painter, widget);
}

/* NeXT scroll bars: the track, then both arrows together at the end
 * (below for a vertical bar, at the right for a horizontal one). */
QRect NextSpaceStyle::subControlRect(ComplexControl control, const QStyleOptionComplex *option,
		SubControl sub, const QWidget *widget) const {
	const auto *sb = control == CC_ScrollBar ? qstyleoption_cast<const QStyleOptionSlider *>(option)
		: nullptr;
	if (!sb) {
		return QProxyStyle::subControlRect(control, option, sub, widget);
	}
	const bool vertical = sb->orientation == Qt::Vertical;
	const QRect r = sb->rect;
	const int length = vertical ? r.height() : r.width();
	const int across = vertical ? r.width() : r.height();
	const int arrows = std::min(2 * across, length);
	const int track = std::max(0, length - arrows);
	auto along = [&](int a0, int len) {
		return vertical ? QRect(r.x(), r.y() + a0, r.width(), len)
			: QRect(r.x() + a0, r.y(), len, r.height());
	};
	const int range = sb->maximum - sb->minimum;
	int knob = 0, knob0 = 0;
	if (range > 0 && track >= SCROLLER) {
		knob = std::clamp(int(qint64(track) * sb->pageStep / (range + sb->pageStep)), SCROLLER, track);
		knob0 = QStyle::sliderPositionFromValue(sb->minimum, sb->maximum, sb->sliderPosition,
			track - knob, sb->upsideDown);
	}
	switch (sub) {
	case SC_ScrollBarSubLine:
		return along(track, arrows / 2);
	case SC_ScrollBarAddLine:
		return along(track + arrows / 2, arrows - arrows / 2);
	case SC_ScrollBarGroove:
		return along(0, track);
	case SC_ScrollBarSlider:
		return knob ? along(knob0, knob) : QRect();
	case SC_ScrollBarSubPage:
		return knob ? along(0, knob0) : QRect();
	case SC_ScrollBarAddPage:
		return knob ? along(knob0 + knob, track - knob0 - knob) : QRect();
	default:
		return QRect();
	}
}

void NextSpaceStyle::drawComplexControl(ComplexControl control, const QStyleOptionComplex *option,
		QPainter *painter, const QWidget *widget) const {
	const bool enabled = option->state & State_Enabled;
	if (control == CC_ScrollBar) {
		const auto *sb = qstyleoption_cast<const QStyleOptionSlider *>(option);
		if (!sb) {
			return;
		}
		const bool vertical = sb->orientation == Qt::Vertical;
		const bool active = enabled && sb->maximum > sb->minimum;
		const QRect track = subControlRect(control, option, SC_ScrollBarGroove, widget);
		/* the track: dark grey (no knob: as the face, nothing to scroll) */
		painter->fillRect(track, active ? DARK : FACE);
		if (!active) {
			bezel(painter, track, false);
		}
		const QRect knob = subControlRect(control, option, SC_ScrollBarSlider, widget);
		if (active && knob.isValid()) {
			bezel(painter, knob.adjusted(1, 1, -1, -1), true, &FACE);
			/* the dimple in the middle */
			QRect d(0, 0, 6, 6);
			d.moveCenter(knob.center());
			painter->save();
			painter->setRenderHint(QPainter::Antialiasing, true);
			painter->setBrush(Qt::NoBrush);
			painter->setPen(QPen(DARK, 1.2));
			painter->drawArc(QRectF(d), 45 * 16, 180 * 16);
			painter->setPen(QPen(LIGHT, 1.2));
			painter->drawArc(QRectF(d), 225 * 16, 180 * 16);
			painter->restore();
		}
		const SubControls pressed = (sb->state & State_Sunken) ? sb->activeSubControls : SubControls(SC_None);
		const QRect sub = subControlRect(control, option, SC_ScrollBarSubLine, widget);
		const QRect add = subControlRect(control, option, SC_ScrollBarAddLine, widget);
		painter->fillRect(sub.united(add), BLACK);
		button(painter, sub.adjusted(1, 1, -1, -1), bool(pressed & SC_ScrollBarSubLine));
		button(painter, add.adjusted(1, 1, -1, -1), bool(pressed & SC_ScrollBarAddLine));
		arrow(painter, sub, vertical ? Qt::UpArrow : Qt::LeftArrow, active);
		arrow(painter, add, vertical ? Qt::DownArrow : Qt::RightArrow, active);
		return;
	}
	if (control == CC_ComboBox) {
		const auto *cb = qstyleoption_cast<const QStyleOptionComboBox *>(option);
		if (cb && !cb->editable) {
			/* a NeXT pop-up button: a button with a small raised bar at the right */
			button(painter, cb->rect, cb->state & State_On);
			QRect bar(0, 0, 10, 7);
			bar.moveCenter(QPoint(cb->rect.right() - 11, cb->rect.center().y()));
			bezel(painter, bar, true, &FACE);
			return;
		}
	}
	QProxyStyle::drawComplexControl(control, option, painter, widget);
}

QStyle *NextSpaceStylePlugin::create(const QString &key) {
	return key.compare(QLatin1String("nextspace"), Qt::CaseInsensitive) == 0 ? new NextSpaceStyle : nullptr;
}
