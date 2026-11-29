#include "agent.h"

#include <QApplication>
#include <QDialog>
#include <QGridLayout>
#include <QHBoxLayout>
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

void Agent::ask(const QJsonObject &q) {
	const uint id = (uint)q.value("id").toInt();
	if (!id || m_open.contains(id)) {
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
		texts->addWidget(bold(QString("%1 %2\n%3").arg(programName(q), T("wants to connect to"), peer), d));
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
	line(in ? T("From") : T("Place"), QString("%1 (%2)").arg(in ? peer : q.value("ip").toString(),
		q.value("lan").toBool() ? T("Local network") : T("Internet")));
	line(T("For"), use.isEmpty() ? QString("%1/%2").arg(port).arg(q.value("proto").toString())
		: QString("%1 (%2/%3)").arg(use).arg(port).arg(q.value("proto").toString()));
	line(T("Path"), q.value("exe").toString());
	grid->setColumnStretch(1, 1);
	texts->addLayout(grid);
	if (!in) {
		auto *why = new QLabel(kind == "host" ? T("This place is new for this app.")
			: T("This app has not been allowed yet."), d);
		why->setWordWrap(true);
		texts->addWidget(why);
	}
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
	connect(ai, &QPushButton::clicked, d, [d, q] {
		AiDialog ad(q, d);
		ad.exec();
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
	d->resize(qMax(d->width(), 460), d->height());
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
