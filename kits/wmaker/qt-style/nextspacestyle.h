#pragma once
/*
 * NEXTSPACE-J's Qt style: Qt applications (WhiteGate's windows, for one)
 * drawn like NEXTSPACE's own: the light grey faces, raised and sunken
 * bezels in white, dark grey and black, NeXT scroll bars (both arrows at
 * the end), switches, radio buttons, pop-up buttons, and the font of
 * Preferences > Font (NSGlobalDomain NSFont, NSFontSize).  What it doesn't
 * draw is Qt's Fusion style in those colours.
 * Selected with QT_STYLE_OVERRIDE=nextspace (nextspace-j-ja; in
 * whitegate-wmaker, for WhiteGate's windows only).
 */
#include <QProxyStyle>
#include <QStylePlugin>

class NextSpaceStyle : public QProxyStyle {
public:
	NextSpaceStyle();

	void polish(QApplication *app) override;
	void polish(QPalette &palette) override;
	void polish(QWidget *widget) override;
	void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter,
		const QWidget *widget) const override;
	void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter,
		const QWidget *widget) const override;
	void drawComplexControl(ComplexControl control, const QStyleOptionComplex *option,
		QPainter *painter, const QWidget *widget) const override;
	QRect subControlRect(ComplexControl control, const QStyleOptionComplex *option,
		SubControl subControl, const QWidget *widget) const override;
	int pixelMetric(PixelMetric metric, const QStyleOption *option,
		const QWidget *widget) const override;
	int styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget,
		QStyleHintReturn *returnData) const override;
	QSize sizeFromContents(ContentsType type, const QStyleOption *option, const QSize &size,
		const QWidget *widget) const override;
};

class NextSpaceStylePlugin : public QStylePlugin {
	Q_OBJECT
	Q_PLUGIN_METADATA(IID QStyleFactoryInterface_iid FILE "nextspacestyle.json")
public:
	QStyle *create(const QString &key) override;
};
