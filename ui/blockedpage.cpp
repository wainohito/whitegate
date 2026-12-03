#include "blockedpage.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "client.h"
#include "words.h"

BlockedPage::BlockedPage(Client *client, QWidget *parent) : QWidget(parent), m_client(client) {
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(6, 6, 6, 6);
	auto *about = new QLabel(T("Connections WhiteGate refused. Allow one if it should work."), this);
	about->setWordWrap(true);
	layout->addWidget(about);
	m_tree = new QTreeWidget(this);
	m_tree->setHeaderLabels({ T("Program"), T("Place"), T("Where"), T("Direction"), T("Blocked"), T("Last") });
	m_tree->setRootIsDecorated(false);
	m_tree->setUniformRowHeights(true);
	m_tree->setIconSize(QSize(16, 16));
	m_tree->header()->setSectionResizeMode(QHeaderView::Interactive);
	const QList<int> widths = { 200, 220, 100, 50, 60 };
	for (int c = 0; c < widths.size(); c++) {
		m_tree->setColumnWidth(c, widths[c]);
	}
	fitHeadings(m_tree);
	layout->addWidget(m_tree, 1);
	auto *row = new QHBoxLayout;
	/* Said when an unknown program's connection is chosen: it can't be
	 * allowed (that would let every unseen program through). */
	m_note = new QLabel(T("The program had already given up this connection when WhiteGate looked, so it can't be told which program it was. If an app doesn't work, try again: WhiteGate then asks about it by name."), this);
	m_note->setWordWrap(true);
	m_note->hide();
	row->addWidget(m_note, 1);
	row->addStretch();
	m_allow = new QPushButton(T("Allow…"), this);
	m_allow->setEnabled(false);
	row->addWidget(m_allow, 0, Qt::AlignTop);
	layout->addLayout(row);
	connect(m_tree, &QTreeWidget::itemSelectionChanged, this, [this] {
		QTreeWidgetItem *item = m_tree->currentItem();
		const bool unknown = item &&
			m_rows.value(item->data(0, Qt::UserRole).toInt()).value("app").toString() == "(unknown)";
		m_allow->setEnabled(item && !unknown);
		m_note->setVisible(unknown);
	});
	connect(m_allow, &QPushButton::clicked, this, [this] { allowChosen(); });
	connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this] { allowChosen(); });
}

void BlockedPage::setRecords(const QJsonArray &all) {
	m_rows.clear();
	for (const auto &v : all) {
		if (v.toObject().value("blocked").toDouble() > 0) {
			m_rows << v.toObject();
		}
	}
	std::sort(m_rows.begin(), m_rows.end(), [](const QJsonObject &a, const QJsonObject &b) {
		return a.value("last_blocked").toDouble() > b.value("last_blocked").toDouble();
	});
	m_tree->clear();
	for (int i = 0; i < m_rows.size(); i++) {
		const QJsonObject &r = m_rows[i];
		auto *item = new QTreeWidgetItem(m_tree);
		item->setText(0, programName(r));
		item->setIcon(0, programIcon(r));
		item->setText(1, peerName(r));
		item->setToolTip(1, QString("%1  %2/%3").arg(r.value("ip").toString())
			.arg(r.value("port").toInt()).arg(r.value("proto").toString()));
		item->setText(2, placeOf(r));
		item->setText(3, r.value("dir").toString() == "in" ? T("In") : T("Out"));
		item->setText(4, QString::number((qint64)r.value("blocked").toDouble()));
		item->setTextAlignment(4, Qt::AlignRight | Qt::AlignVCenter);
		item->setText(5, when((qint64)r.value("last_blocked").toDouble()));
		item->setData(0, Qt::UserRole, i);
	}
	m_allow->setEnabled(false);
}

/* Allowing a refused connection: its program on the Internet (or the
 * local network, if that is where it went), or its service from the
 * network it came from. */
void BlockedPage::allowChosen() {
	QTreeWidgetItem *item = m_tree->currentItem();
	if (!item) {
		return;
	}
	const QJsonObject r = m_rows.value(item->data(0, Qt::UserRole).toInt());
	if (r.value("app").toString() == "(unknown)") {
		return;
	}
	const bool in = r.value("dir").toString() == "in";
	const bool lan = r.value("lan").toBool();
	const QString what = in ? QString("%1 ← %2").arg(programName(r), peerName(r))
		: QString("%1 → %2").arg(programName(r), peerName(r));
	QMessageBox ask(QMessageBox::Question, T("WhiteGate"), T("Allow it?") + "\n\n" + what,
		QMessageBox::NoButton, this);
	QPushButton *yes = ask.addButton(T("Allow"), QMessageBox::AcceptRole);
	ask.addButton(T("Cancel"), QMessageBox::RejectRole);
	ask.exec();
	if (ask.clickedButton() != static_cast<QAbstractButton *>(yes)) {
		return;
	}
	const QString app = r.value("app").toString();
	const QString error = in ? m_client->setServiceRule(app, lan ? "lan" : "any")
		: m_client->setAppRule(app, lan ? "lan" : "internet", false);
	if (!error.isEmpty()) {
		QMessageBox::warning(this, T("WhiteGate"), T("The setting couldn't be changed:") + "\n" + error);
	}
}
