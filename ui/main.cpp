#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QStandardPaths>
#include <unistd.h>

#include "agent.h"
#include "client.h"
#include "combokeys.h"
#include "mainwindow.h"
#include "words.h"

int main(int argc, char **argv) {
	QApplication app(argc, argv);
	/* A little smaller than other programs' text: lists of many places
	 * fit without making the window large. */
	QFont font = QApplication::font();
	if (font.pointSizeF() > 0) {
		font.setPointSizeF(font.pointSizeF() * 0.88);
		QApplication::setFont(font);
	}
	QApplication::setApplicationName("WhiteGate");
	QApplication::setOrganizationName("WhiteGate");
	QApplication::setApplicationVersion(WG_VERSION);
	QGuiApplication::setDesktopFileName("whitegate");
	/* Its own shield; the theme's while it isn't installed. */
	QApplication::setWindowIcon(QIcon::fromTheme("whitegate", QIcon::fromTheme("security-high")));
	ComboKeys comboKeys;
	app.installEventFilter(&comboKeys);
	QCommandLineParser parser;
	parser.addHelpOption();
	parser.addVersionOption();
	QCommandLineOption tab("show", "Open on a page: apps, system, now, listen, blocked, rules or adblock.", "page", "apps");
	parser.addOption(tab);
	QCommandLineOption first("first-run", "At login: open once, the first time, to explain log mode.");
	parser.addOption(first);
	QCommandLineOption agent("agent", "At login: ask about connections WhiteGate doesn't know yet.");
	parser.addOption(agent);
	parser.process(app);
	if (parser.isSet(agent)) {
		/* One per person; it has no window of its own. */
		QLocalSocket other;
		other.connectToServer(QString("whitegate-agent-%1").arg(getuid()));
		if (other.waitForConnected(300)) {
			return 0;
		}
		QLocalServer::removeServer(QString("whitegate-agent-%1").arg(getuid()));
		QLocalServer server;
		server.listen(QString("whitegate-agent-%1").arg(getuid()));
		app.setQuitOnLastWindowClosed(false);
		Client client;
		Agent a(&client);
		return app.exec();
	}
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
	/* One window per person: opened again (from the menu bar, say), it
	 * brings the open one forward on the page asked for. */
	const QString key = QString("whitegate-%1").arg(getuid());
	{
		QLocalSocket other;
		other.connectToServer(key);
		if (other.waitForConnected(300)) {
			other.write(parser.value(tab).toUtf8());
			other.waitForBytesWritten(300);
			return 0;
		}
	}
	QLocalServer::removeServer(key);
	QLocalServer server;
	server.listen(key);
	/* The questions come through the agent: if it isn't running (not
	 * started at login yet, or it stopped), start it. */
	{
		QLocalSocket agentSock;
		agentSock.connectToServer(QString("whitegate-agent-%1").arg(getuid()));
		if (!agentSock.waitForConnected(300)) {
			QProcess::startDetached(QCoreApplication::applicationFilePath(), { "--agent" });
		}
	}
	Client client;
	MainWindow w(&client);
	QObject::connect(&server, &QLocalServer::newConnection, &w, [&] {
		QLocalSocket *c = server.nextPendingConnection();
		QObject::connect(c, &QLocalSocket::readyRead, &w, [c, &w] {
			w.showTab(QString::fromUtf8(c->readAll()).trimmed());
			w.showNormal();
			w.raise();
			w.activateWindow();
			c->deleteLater();
		});
	});
	w.showTab(parser.value(tab));
	w.show();
	return app.exec();
}
