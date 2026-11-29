#include "agent.h"

#include <QApplication>
#include <QDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHostInfo>
#include <QPointer>
#include <QJsonArray>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <memory>

#include "aidialog.h"
#include "client.h"
#include "words.h"

Agent::Agent(Client *client) : m_client(client) {
	connect(client, &Client::asked, this, [this](const QJsonObject &q) { ask(q); });
	connect(client, &Client::askDone, this, [this](uint id) { done(id); });
	/* While this runs, whitegated knows someone at this desktop can be
	 * asked; told again whenever whitegated starts. */
	client->registerAgent();
	connect(client, &Client::serviceStarted, this, [this] {
		m_client->registerAgent();
		for (const auto &v : m_client->pending()) {
			ask(v.toObject());
		}
	});
	/* Questions asked before this session's agent started. */
	for (const auto &v : client->pending()) {
		ask(v.toObject());
	}
}

void Agent::done(uint id) {
	if (QDialog *d = m_open.take(id)) {
		d->close();
		d->deleteLater();
	}
}

static QLabel *bold(const QString &text, QWidget *parent) {
	auto *l = new QLabel(text, parent);
	QFont f = l->font();
	f.setBold(true);
	l->setFont(f);
	l->setWordWrap(true);
	return l;
}

/* "And 3 other places: a.com, b.net, c.org": the places the same program
 * tried while the question was shown, answered with it. */
static QString othersText(const QJsonObject &q) {
	const QJsonArray others = q.value("others").toArray();
	if (others.isEmpty()) {
		return QString();
	}
	QStringList names;
	for (const auto &v : others) {
		const QJsonObject o = v.toObject();
		const QString n = o.value("site").toString().isEmpty()
			? (o.value("host").toString().isEmpty() ? o.value("ip").toString() : o.value("host").toString())
			: o.value("site").toString();
		if (!names.contains(n)) {
			names << n;
		}
	}
	const int total = others.size() + q.value("more").toInt();
	QString shown = names.mid(0, 12).join(japanese() ? "、" : ", ");
	if (names.size() > 12 || q.value("more").toInt() > 0) {
		shown += " …";
	}
	return T("And %1 other places, answered together:").arg(total) + "\n" + shown;
}

void Agent::ask(const QJsonObject &q) {
	const uint id = (uint)q.value("id").toInt();
	if (!id) {
		return;
	}
	if (QDialog *open = m_open.value(id)) {
		/* The same question with more places. */
		if (auto *others = open->findChild<QLabel *>("others")) {
			others->setText(othersText(q));
			others->setVisible(!others->text().isEmpty());
			open->adjustSize();
		}
		return;
	}
	const bool in = q.value("dir").toString() == "in";
	const QString kind = q.value("ask").toString();
	auto *d = new QDialog;
	d->setWindowTitle(T("WhiteGate") + " — " + T("Connection check"));
	d->setWindowFlag(Qt::WindowStaysOnTopHint);
	d->setAttribute(Qt::WA_DeleteOnClose, false);
	auto *layout = new QVBoxLayout(d);
	auto *top = new QHBoxLayout;
	auto *icon = new QLabel(d);
	icon->setPixmap(programIcon(q).pixmap(32, 32).isNull()
		? d->style()->standardIcon(QStyle::SP_MessageBoxQuestion).pixmap(32, 32)
		: programIcon(q).pixmap(32, 32));
	icon->setAlignment(Qt::AlignTop);
	top->addWidget(icon);
	auto *texts = new QVBoxLayout;
	/* Who, and to where, in plain words; the numbers below, smaller. */
	const QString peer = peerName(q);
	if (in) {
		texts->addWidget(bold(T("Someone outside wants to connect to") + "\n" + programName(q), d));
	} else {
		texts->addWidget(bold(QString("%1 %2\n%3").arg(programName(q), T("wants to connect to"),
			q.value("host").toString().isEmpty() ? T("a place whose name isn't known") : q.value("host").toString()), d));
	}
	auto *grid = new QGridLayout;
	int row = 0;
	auto line = [&](const QString &k, const QString &v) {
		if (v.isEmpty()) {
			return;
		}
		grid->addWidget(new QLabel(k, d), row, 0, Qt::AlignTop);
		auto *val = new QLabel(v, d);
		val->setTextInteractionFlags(Qt::TextSelectableByMouse);
		val->setWordWrap(true);
		grid->addWidget(val, row++, 1);
	};
	const int port = q.value("port").toInt();
	const QString use = portUse(port, q.value("proto").toString());
	/* The place by its name (www.example.com); the number only beside it. */
	const QString ip = q.value("ip").toString();
	const QString host = q.value("host").toString();
	line(in ? T("From") : T("Place"), QString("%1 (%2)").arg(host.isEmpty() ? T("Name not known") : host,
		q.value("lan").toBool() ? T("Local network") : T("Internet")));
	QLabel *nameLabel = nullptr;
	if (host.isEmpty()) {
		/* No name from DNS: ask for the address' own name (it often says
		 * whose server it is). */
		grid->addWidget(new QLabel(T("Server name"), d), row, 0);
		nameLabel = new QLabel(T("Looking up…"), d);
		nameLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
		grid->addWidget(nameLabel, row++, 1);
		QPointer<QLabel> guard(nameLabel);
		QHostInfo::lookupHost(ip, d, [guard, ip](const QHostInfo &info) {
			if (guard) {
				const QString n = info.hostName();
				guard->setText(n.isEmpty() || n == ip ? T("None") : n);
			}
		});
	}
	auto *ipLabel = new QLabel(T("IP address"), d);
	auto *ipValue = new QLabel(ip, d);
	ipValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
	QPalette grey = ipValue->palette();
	grey.setColor(QPalette::WindowText, grey.color(QPalette::Disabled, QPalette::WindowText));
	ipLabel->setPalette(grey);
	ipValue->setPalette(grey);
	grid->addWidget(ipLabel, row, 0);
	grid->addWidget(ipValue, row++, 1);
	line(T("For"), use.isEmpty() ? QString("%1/%2").arg(port).arg(q.value("proto").toString())
		: QString("%1 (%2/%3)").arg(use).arg(port).arg(q.value("proto").toString()));
	line(T("Path"), q.value("exe").toString());
	grid->setColumnStretch(1, 1);
	texts->addLayout(grid);
	if (!in) {
		QString why = kind == "host" ? T("This place is new for this app.") : T("This app has not been allowed yet.");
		/* A browser's answer is for the whole site. */
		const QString site = q.value("site").toString();
		if (kind == "host" && !site.isEmpty()) {
			why += "\n" + T("The answer also applies to the rest of %1.").arg(site);
		}
		auto *whyLabel = new QLabel(why, d);
		whyLabel->setWordWrap(true);
		texts->addWidget(whyLabel);
	}
	auto *others = new QLabel(othersText(q), d);
	others->setObjectName("others");
	others->setWordWrap(true);
	others->setTextInteractionFlags(Qt::TextSelectableByMouse);
	others->setVisible(!others->text().isEmpty());
	texts->addWidget(others);
	top->addLayout(texts, 1);
	layout->addLayout(top);
	const int seconds = q.value("seconds").toInt(30);
	auto *count = new QLabel(T("Refused automatically in %1 s.").arg(seconds), d);
	layout->addWidget(count);

	auto *buttons = new QHBoxLayout;
	auto *ai = new QPushButton(T("What is this? Ask an AI…"), d);
	buttons->addWidget(ai);
	buttons->addStretch();
	auto *refuse = new QPushButton(T("Refuse"), d);
	auto *once = new QPushButton(T("Only this time"), d);
	QPushButton *hour = in ? new QPushButton(T("Only for an hour"), d) : nullptr;
	auto *allow = new QPushButton(T("Allow"), d);
	buttons->addWidget(refuse);
	buttons->addWidget(once);
	if (hour) {
		buttons->addWidget(hour);
	}
	buttons->addWidget(allow);
	layout->addLayout(buttons);
	/* Nothing is allowed by pressing Return without looking. */
	refuse->setDefault(true);
	refuse->setFocus();

	auto answer = [this, id, d, q](bool yes, const QString &remember) {
		QJsonObject a{ { "allow", yes }, { "remember", remember } };
		/* An app allowed for good: only the local network, if that's
		 * where it was going. */
		a.insert("net", q.value("lan").toBool() && q.value("ask").toString() == "app" ? "lan" : "internet");
		const QString error = m_client->answer(id, a);
		if (!error.isEmpty() && error.contains("administrator")) {
			QMessageBox::warning(d, T("WhiteGate"), T("Only an administrator can answer."));
			return;
		}
		done(id);
	};
	connect(refuse, &QPushButton::clicked, d, [answer] { answer(false, "once"); });
	connect(once, &QPushButton::clicked, d, [answer] { answer(true, "once"); });
	if (hour) {
		connect(hour, &QPushButton::clicked, d, [answer] { answer(true, "hour"); });
	}
	connect(allow, &QPushButton::clicked, d, [answer] { answer(true, "always"); });
	/* A window of its own: the question may close (answered, or its time
	 * up) while the person is still reading this. */
	connect(ai, &QPushButton::clicked, d, [q] {
		auto *ad = new AiDialog(q);
		ad->setAttribute(Qt::WA_DeleteOnClose);
		ad->show();
		ad->raise();
		ad->activateWindow();
	});
	/* Closed with the window's button: refused, this time. */
	connect(d, &QDialog::rejected, d, [answer, this, id] {
		if (m_open.contains(id)) {
			answer(false, "once");
		}
	});
	auto *timer = new QTimer(d);
	auto left = std::make_shared<int>(seconds);
	connect(timer, &QTimer::timeout, d, [this, id, count, left] {
		if (--*left <= 0) {
			done(id); /* whitegated refuses it itself */
			return;
		}
		count->setText(T("Refused automatically in %1 s.").arg(*left));
	});
	timer->start(1000);
	m_open.insert(id, d);
	d->adjustSize();
	d->resize(qMax(d->width(), 540), d->height());
	/* Top right, stacked, like other notices. */
	if (QScreen *s = QGuiApplication::primaryScreen()) {
		const QRect g = s->availableGeometry();
		const int n = m_open.size() - 1;
		d->move(g.right() - d->width() - 24, g.top() + 40 + n * 36);
	}
	d->show();
	d->raise();
	d->activateWindow();
}
