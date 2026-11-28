#include "mainwindow.h"

#include <QApplication>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyle>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

#include "aidialog.h"
#include "client.h"
#include "listenpage.h"
#include "logpage.h"
#include "nowpage.h"
#include "words.h"

MainWindow::MainWindow(Client *client) : m_client(client) {
	setWindowTitle(T("WhiteGate"));
	auto *central = new QWidget(this);
	auto *layout = new QVBoxLayout(central);

	/* What mode it is in, and what to do now: always in sight. */
	auto *banner = new QFrame(central);
	banner->setFrameShape(QFrame::StyledPanel);
	auto *bl = new QHBoxLayout(banner);
	auto *icon = new QLabel(banner);
	icon->setPixmap(style()->standardIcon(QStyle::SP_MessageBoxInformation).pixmap(32, 32));
	icon->setAlignment(Qt::AlignTop);
	bl->addWidget(icon);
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
	layout->addWidget(banner);

	m_stack = new QStackedWidget(central);
	m_tabs = new QTabWidget(m_stack);
	m_apps = new LogPage("app", m_tabs);
	m_system = new LogPage("system", m_tabs);
	m_now = new NowPage(m_tabs);
	m_listen = new ListenPage(m_tabs);
	m_tabs->addTab(m_apps, T("Apps"));
	m_tabs->addTab(m_system, T("System"));
	m_tabs->addTab(m_now, T("Now"));
	m_tabs->addTab(m_listen, T("Open to others"));
	auto ask = [this](const QJsonObject &r) {
		AiDialog d(r, this);
		d.exec();
	};
	m_apps->askAi = ask;
	m_system->askAi = ask;
	m_stack->addWidget(m_tabs);
	layout->addWidget(m_stack, 1);
	setCentralWidget(central);

	QMenu *file = menuBar()->addMenu(japanese() ? "ファイル" : "File");
	file->addAction(T("Refresh"), QKeySequence::Refresh, this, [this] { refresh(); });
	file->addAction(T("Clear the record…"), this, [this] { clearLog(); });
	file->addSeparator();
	file->addAction(japanese() ? "終了" : "Quit", QKeySequence::Quit, qApp, &QApplication::quit);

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
			m_listen->setListeners(m_client->listeners());
		}
	});
	resize(1080, 640);
	refresh();
}

void MainWindow::showTab(const QString &name) {
	if (name == "system") m_tabs->setCurrentWidget(m_system);
	else if (name == "now") m_tabs->setCurrentWidget(m_now);
	else if (name == "listen") m_tabs->setCurrentWidget(m_listen);
	else m_tabs->setCurrentWidget(m_apps);
}

void MainWindow::refresh() {
	const QJsonObject status = m_client->status();
	if (status.isEmpty()) {
		m_bannerTitle->setText(T("The WhiteGate service isn't running."));
		m_bannerText->setText(T("Start it with: sudo systemctl start whitegated"));
		return;
	}
	if (status.value("mode").toString() == "log") {
		m_bannerTitle->setText(T("Log mode: WhiteGate is only recording, not blocking anything."));
		m_bannerText->setText(T("Please use the computer as usual for a while: open the apps you use, browse the web, and check for software updates once. WhiteGate notes which app talks to where, so you can choose later what to allow."));
	}
	const QJsonArray log = m_client->log();
	m_apps->setRecords(log);
	m_system->setRecords(log);
	if (m_tabs->currentWidget() == m_listen) {
		m_listen->setListeners(m_client->listeners());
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
