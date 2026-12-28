#include "mainwindow.h"

#include <QApplication>
#include <QComboBox>
#include <QDesktopServices>
#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QTabWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include "adblockpage.h"
#include "blockedpage.h"
#include "client.h"
#include "rulespage.h"
#include "listenpage.h"
#include "logpage.h"
#include "nowpage.h"
#include "words.h"

MainWindow::MainWindow(Client *client) : m_client(client) {
	setWindowTitle(T("WhiteGate"));
	auto *central = new QWidget(this);
	auto *layout = new QVBoxLayout(central);
	layout->setContentsMargins(8, 6, 8, 4);
	layout->setSpacing(6);

	/* What mode it is in, and what to do now: always in sight. */
	auto *banner = new QFrame(central);
	banner->setFrameShape(QFrame::StyledPanel);
	auto *bl = new QHBoxLayout(banner);
	bl->setContentsMargins(8, 4, 8, 4);
	m_icon = new QLabel(banner);
	m_icon->setPixmap(style()->standardIcon(QStyle::SP_MessageBoxInformation).pixmap(20, 20));
	m_icon->setAlignment(Qt::AlignTop);
	bl->addWidget(m_icon);
	auto *texts = new QVBoxLayout;
	m_bannerTitle = new QLabel(banner);
	QFont bold = m_bannerTitle->font();
	bold.setBold(true);
	m_bannerTitle->setFont(bold);
	m_bannerTitle->setWordWrap(true);
	m_bannerText = new QLabel(banner);
	m_bannerText->setWordWrap(true);
	texts->addWidget(m_bannerTitle);
	texts->addWidget(m_bannerText);
	bl->addLayout(texts, 1);
	/* The mode, and the one step to take from log mode. */
	auto *modes = new QVBoxLayout;
	auto *modeRow = new QHBoxLayout;
	modeRow->addWidget(new QLabel(T("Mode:"), banner));
	m_mode = new QComboBox(banner);
	m_mode->addItem(T("Off"), "off");
	m_mode->addItem(T("Log only"), "log");
	m_mode->addItem(T("From outside only"), "inbound");
	m_mode->addItem(T("Protect (ask first)"), "normal");
	m_mode->addItem(T("Strict"), "hard");
	modeRow->addWidget(m_mode);
	modes->addLayout(modeRow);
	m_start = new QPushButton(T("Start protecting…"), banner);
	m_start->setDefault(true);
	modes->addWidget(m_start);
	modes->addStretch();
	bl->addLayout(modes);
	layout->addWidget(banner);
	connect(m_mode, qOverload<int>(&QComboBox::activated), this, [this] { modeChosen(); });
	connect(m_start, &QPushButton::clicked, this, [this] { startProtecting(); });

	m_stack = new QStackedWidget(central);
	m_tabs = new QTabWidget(m_stack);
	m_apps = new LogPage("app", m_client, m_tabs);
	m_system = new LogPage("system", m_client, m_tabs);
	m_now = new NowPage(m_tabs);
	m_listen = new ListenPage(m_client, m_tabs);
	m_blocked = new BlockedPage(m_client, m_tabs);
	m_rules = new RulesPage(m_client, m_tabs);
	m_adblock = new AdblockPage(m_client, m_tabs);
	m_tabs->addTab(m_apps, T("Apps"));
	m_tabs->addTab(m_system, T("System"));
	m_tabs->addTab(m_now, T("Now"));
	m_tabs->addTab(m_listen, T("Open to others"));
	m_tabs->addTab(m_blocked, T("Blocked connections"));
	m_tabs->addTab(m_rules, T("Rules"));
	m_tabs->addTab(m_adblock, T("Ads and trackers"));
	m_stack->addWidget(m_tabs);
	layout->addWidget(m_stack, 1);
	setCentralWidget(central);

	QMenu *file = menuBar()->addMenu(japanese() ? "ファイル" : "File");
	file->addAction(T("Refresh"), QKeySequence::Refresh, this, [this] { refresh(); });
	file->addAction(T("Clear the record…"), this, [this] { clearLog(); });
	file->addSeparator();
	file->addAction(japanese() ? "終了" : "Quit", QKeySequence::Quit, qApp, &QApplication::quit);

	/* In ZacOS, its Help Center has a page on WhiteGate; elsewhere the
	 * project's page explains it. */
	QMenu *help = menuBar()->addMenu(japanese() ? "ヘルプ" : "Help");
	help->addAction(japanese() ? "WhiteGate のヘルプ" : "WhiteGate Help", QKeySequence::HelpContents, this, [] {
		if (!QStandardPaths::findExecutable("zacos9-help").isEmpty() &&
				QProcess::startDetached("zacos9-help", { "zacos9/security.html" })) {
			return;
		}
		QDesktopServices::openUrl(QUrl(japanese() ? "https://github.com/wainohito/whitegate#readme"
			: "https://github.com/wainohito/whitegate/blob/main/README.en.md"));
	});

	/* The log changes often while apps start: once a second at most. */
	m_settle = new QTimer(this);
	m_settle->setSingleShot(true);
	m_settle->setInterval(1000);
	connect(m_settle, &QTimer::timeout, this, [this] { refresh(); });
	connect(m_client, &Client::changed, m_settle, qOverload<>(&QTimer::start));
	/* "Now" is asked for while it is shown. */
	m_nowTimer = new QTimer(this);
	m_nowTimer->setInterval(3000);
	connect(m_nowTimer, &QTimer::timeout, this, [this] { refreshNow(); });
	connect(m_tabs, &QTabWidget::currentChanged, this, [this] {
		if (m_tabs->currentWidget() == m_now) {
			refreshNow();
			m_nowTimer->start();
		} else {
			m_nowTimer->stop();
		}
		if (m_tabs->currentWidget() == m_listen) {
			m_listen->setListeners(m_client->listeners(), m_client->rules());
		}
	});
	resize(880, 540);
	refresh();
}

void MainWindow::showTab(const QString &name) {
	if (name == "system") m_tabs->setCurrentWidget(m_system);
	else if (name == "now") m_tabs->setCurrentWidget(m_now);
	else if (name == "listen") m_tabs->setCurrentWidget(m_listen);
	else if (name == "blocked") m_tabs->setCurrentWidget(m_blocked);
	else if (name == "rules") m_tabs->setCurrentWidget(m_rules);
	else if (name == "adblock") m_tabs->setCurrentWidget(m_adblock);
	else m_tabs->setCurrentWidget(m_apps);
}

void MainWindow::refresh() {
	const QJsonObject status = m_client->status();
	if (status.isEmpty()) {
		m_bannerTitle->setText(T("The WhiteGate service isn't running."));
		m_bannerText->setText(T("Start it with: sudo systemctl start whitegated"));
		return;
	}
	const QString mode = status.value("mode").toString();
	m_mode->setCurrentIndex(qMax(0, m_mode->findData(mode)));
	m_start->setVisible(mode == "log" || mode == "inbound");
	const qint64 paused = (qint64)status.value("paused_until").toDouble();
	if (mode == "off") {
		m_icon->setPixmap(style()->standardIcon(QStyle::SP_MessageBoxCritical).pixmap(20, 20));
		m_bannerTitle->setText(T("WhiteGate is off: nothing is checked or recorded."));
		m_bannerText->setText(T("Choose a mode to turn it on again."));
	} else if (paused) {
		m_icon->setPixmap(style()->standardIcon(QStyle::SP_MessageBoxWarning).pixmap(20, 20));
		m_bannerTitle->setText(T("Paused until %1: nothing is stopped meanwhile.")
			.arg(QDateTime::fromSecsSinceEpoch(paused).toString("HH:mm")));
		m_bannerText->setText(T("Protection starts again by itself (or: sudo whitegatectl resume)."));
	} else if (mode == "log") {
		m_icon->setPixmap(style()->standardIcon(QStyle::SP_MessageBoxInformation).pixmap(20, 20));
		m_bannerTitle->setText(T("Log mode: recording only, nothing is blocked. Use the computer as usual for a while."));
		m_bannerText->setText(T("Open the apps you use and check for software updates once. You can choose later what to allow."));
	} else if (mode == "inbound") {
		m_icon->setPixmap(style()->standardIcon(QStyle::SP_DialogApplyButton).pixmap(20, 20));
		m_bannerTitle->setText(T("Connections from outside are stopped. What this computer sends is only recorded."));
		m_bannerText->setText(T("Choose in Open to Others what others may reach."));
	} else if (mode == "hard") {
		m_icon->setPixmap(style()->standardIcon(QStyle::SP_MessageBoxWarning).pixmap(20, 20));
		m_bannerTitle->setText(T("Strict: only what is allowed can connect. Nothing is asked."));
		m_bannerText->setText(T("Allow a new app here before using it."));
	} else {
		m_icon->setPixmap(style()->standardIcon(QStyle::SP_DialogApplyButton).pixmap(20, 20));
		m_bannerTitle->setText(T("Protecting: anything not allowed is asked about before it connects."));
		m_bannerText->setText(T("Change what is allowed in Apps, System and Open to Others."));
	}
	const QJsonArray log = m_client->log();
	const QJsonObject rules = m_client->rules();
	m_apps->setRecords(log, rules);
	m_system->setRecords(log, rules);
	m_blocked->setRecords(log);
	m_rules->setRules(rules, log);
	m_adblock->setState(m_client->adblock(), mode);
	if (m_tabs->currentWidget() == m_listen) {
		m_listen->setListeners(m_client->listeners(), m_client->rules());
	}
	statusBar()->showMessage(T("Recording since") + ": " + when((qint64)status.value("since").toDouble()));
}

void MainWindow::refreshNow() {
	m_now->setConnections(m_client->connections());
}

void MainWindow::clearLog() {
	QMessageBox ask(QMessageBox::Question, T("WhiteGate"), T("Clear everything WhiteGate has recorded so far?"),
		QMessageBox::NoButton, this);
	QPushButton *clear = ask.addButton(T("Clear"), QMessageBox::DestructiveRole);
	ask.addButton(T("Cancel"), QMessageBox::RejectRole);
	ask.exec();
	if (ask.clickedButton() != static_cast<QAbstractButton *>(clear)) {
		return;
	}
	const QString error = m_client->clearLog();
	if (!error.isEmpty()) {
		QMessageBox::warning(this, T("WhiteGate"), T("The record couldn't be cleared:") + "\n" + error);
	}
	refresh();
}

/* From log mode the rules are made from the record first; between the
 * protecting modes, or back to log mode, it just changes. */
void MainWindow::modeChosen() {
	const QString mode = m_mode->currentData().toString();
	const QString was = m_client->status().value("mode").toString();
	if (mode == was) {
		return;
	}
	if (mode == "off") {
		QMessageBox ask(QMessageBox::Warning, T("WhiteGate"), T("Turn WhiteGate off?"), QMessageBox::NoButton, this);
		ask.setInformativeText(T("Every program can then connect anywhere, and nothing is recorded."));
		QPushButton *yes = ask.addButton(T("Turn off"), QMessageBox::DestructiveRole);
		ask.addButton(T("Cancel"), QMessageBox::RejectRole);
		ask.exec();
		if (ask.clickedButton() == static_cast<QAbstractButton *>(yes)) {
			const QString error = m_client->setEnabled(false);
			if (!error.isEmpty()) {
				QMessageBox::warning(this, T("WhiteGate"), T("The setting couldn't be changed:") + "\n" + error);
			}
		}
		refresh();
		return;
	}
	if ((was == "log" || was == "inbound") && (mode == "normal" || mode == "hard")) {
		startProtecting();
		return;
	}
	if (mode == "log") {
		QMessageBox ask(QMessageBox::Question, T("WhiteGate"), T("Stop protecting and only record again?"),
			QMessageBox::NoButton, this);
		ask.setInformativeText(T("Nothing will be blocked until protection is started again."));
		QPushButton *yes = ask.addButton(T("Record only"), QMessageBox::AcceptRole);
		ask.addButton(T("Cancel"), QMessageBox::RejectRole);
		ask.exec();
		if (ask.clickedButton() != static_cast<QAbstractButton *>(yes)) {
			refresh();
			return;
		}
	}
	const QString error = m_client->setMode(mode);
	if (!error.isEmpty()) {
		QMessageBox::warning(this, T("WhiteGate"), T("The setting couldn't be changed:") + "\n" + error);
	}
	refresh();
}

void MainWindow::startProtecting() {
	QString mode = m_mode->currentData().toString();
	if (mode == "log" || mode == "inbound") {
		mode = "normal";
	}
	QMessageBox ask(QMessageBox::Question, T("WhiteGate"), T("Start protecting with what was recorded?"),
		QMessageBox::NoButton, this);
	ask.setInformativeText(T("The apps and system programs in the record are allowed as they were used. A new app that tries to connect is asked about first. Services others could reach stay as they were used; the rest ask first, and new ones are refused."));
	QPushButton *yes = ask.addButton(T("Start"), QMessageBox::AcceptRole);
	ask.addButton(T("Cancel"), QMessageBox::RejectRole);
	ask.exec();
	if (ask.clickedButton() == static_cast<QAbstractButton *>(yes)) {
		const QString error = m_client->startProtection(mode);
		if (!error.isEmpty()) {
			QMessageBox::warning(this, T("WhiteGate"), T("The setting couldn't be changed:") + "\n" + error);
		}
	}
	refresh();
}
