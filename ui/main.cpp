#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include "client.h"
#include "mainwindow.h"
#include "words.h"

int main(int argc, char **argv) {
	QApplication app(argc, argv);
	QApplication::setApplicationName("WhiteGate");
	QApplication::setApplicationVersion(WG_VERSION);
	QGuiApplication::setDesktopFileName("whitegate");
	QCommandLineParser parser;
	parser.addHelpOption();
	parser.addVersionOption();
	QCommandLineOption tab("show", "Open on a page: apps, system, now or listen.", "page", "apps");
	parser.addOption(tab);
	QCommandLineOption first("first-run", "At login: open once, the first time, to explain log mode.");
	parser.addOption(first);
	parser.process(app);
	if (parser.isSet(first)) {
		/* Shown at the first login after WhiteGate is installed, once per
		 * person: it says what log mode is and what to do. */
		const QString mark = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/introduced";
		if (QFile::exists(mark)) {
			return 0;
		}
		QDir().mkpath(QFileInfo(mark).path());
		QFile f(mark);
		f.open(QIODevice::WriteOnly);
	}
	Client client;
	MainWindow w(&client);
	w.showTab(parser.value(tab));
	w.show();
	return app.exec();
}
