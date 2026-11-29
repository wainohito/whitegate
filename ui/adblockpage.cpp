#include "adblockpage.h"

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "client.h"
#include "words.h"

/* What each offered list is, in a line. */
static QString about(const QString &id) {
	if (id == "adguard-dns") return T("Ads and trackers. Made for blocking by name; few mistakes. Recommended.");
	if (id == "hagezi-pro") return T("Ads, trackers and scams. Larger; may sometimes block a site you need.");
	if (id == "adguard-ja") return T("Japanese ad servers (few: most of this list hides parts of pages).");
	if (id == "peter-lowe") return T("Ads and trackers. Small and long-standing.");
	if (id == "stevenblack") return T("Ads and malware sites. Large.");
	return T("Added by you.");
}

static QString number(qint64 n) {
	return QLocale().toString(n);
}

AdblockPage::AdblockPage(Client *client, QWidget *parent) : QWidget(parent), m_client(client) {
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(6, 6, 6, 6);
	m_on = new QCheckBox(T("Block connections to ad and tracker sites"), this);
	QFont bold = m_on->font();
	bold.setBold(true);
	m_on->setFont(bold);
	layout->addWidget(m_on);
	auto *intro = new QLabel(T("Uses public filter lists. Sites on the chosen lists are refused without asking, from every app. Pages load faster and fewer questions are asked; once in a while a page may not work, then let that site through below."), this);
	intro->setWordWrap(true);
	layout->addWidget(intro);
	m_note = new QLabel(this);
	m_note->setWordWrap(true);
	m_note->setStyleSheet("color: #a05000;");
	layout->addWidget(m_note);
	m_summary = new QLabel(this);
	m_summary->setFont(bold);
	layout->addWidget(m_summary);

	auto *split = new QSplitter(Qt::Vertical, this);
	auto *listBox = new QGroupBox(T("Filter lists"), split);
	auto *ll = new QVBoxLayout(listBox);
	ll->setSpacing(8);
	m_lists = new QTreeWidget(listBox);
	m_lists->setHeaderLabels({ T("List"), T("Contents"), T("Sites"), T("Updated"), T("Blocked") });
	m_lists->setRootIsDecorated(false);
	m_lists->header()->setSectionResizeMode(QHeaderView::Interactive);
	m_lists->header()->setSectionResizeMode(1, QHeaderView::Stretch);
	m_lists->header()->setStretchLastSection(false);
	m_lists->setColumnWidth(0, 200);
	m_lists->setColumnWidth(2, 70);
	m_lists->setColumnWidth(3, 110);
	m_lists->setColumnWidth(4, 60);
	/* Every offered list in sight without scrolling. */
	m_lists->setMinimumHeight(m_lists->fontMetrics().height() * 8);
	ll->addWidget(m_lists);
	auto *lrow = new QHBoxLayout;
	auto *add = new QPushButton(T("Add a list…"), listBox);
	m_remove = new QPushButton(T("Remove"), listBox);
	m_remove->setEnabled(false);
	m_update = new QPushButton(T("Update now"), listBox);
	lrow->addWidget(add);
	lrow->addWidget(m_remove);
	lrow->addStretch();
	lrow->addWidget(m_update);
	ll->addLayout(lrow);

	auto *siteBox = new QGroupBox(T("Sites blocked"), split);
	auto *sl = new QVBoxLayout(siteBox);
	sl->setSpacing(8);
	m_sites = new QTreeWidget(siteBox);
	m_sites->setHeaderLabels({ T("Site"), T("Times"), T("Last"), T("Apps") });
	m_sites->setRootIsDecorated(false);
	m_sites->setSortingEnabled(true);
	m_sites->header()->setSectionResizeMode(QHeaderView::Interactive);
	m_sites->setColumnWidth(0, 260);
	m_sites->setColumnWidth(1, 60);
	m_sites->setColumnWidth(2, 110);
	m_sites->setMinimumHeight(m_sites->fontMetrics().height() * 8);
	sl->addWidget(m_sites);
	auto *srow = new QHBoxLayout;
	auto *reset = new QPushButton(T("Reset the numbers"), siteBox);
	m_allow = new QPushButton(T("Don't block this site"), siteBox);
	m_allow->setEnabled(false);
	srow->addWidget(reset);
	srow->addStretch();
	srow->addWidget(m_allow);
	sl->addLayout(srow);
	split->setStretchFactor(0, 2);
	split->setStretchFactor(1, 3);
	layout->addWidget(split, 1);

	connect(m_on, &QCheckBox::clicked, this, [this](bool on) { change({ { "enabled", on } }); });
	connect(m_lists, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *i, int col) {
		if (!m_filling && col == 0) {
			change({ { "list", i->data(0, Qt::UserRole).toString() }, { "enabled", i->checkState(0) == Qt::Checked } });
		}
	});
	connect(m_lists, &QTreeWidget::itemSelectionChanged, this, [this] {
		QTreeWidgetItem *i = m_lists->currentItem();
		m_remove->setEnabled(i && i->data(0, Qt::UserRole + 1).toBool());
	});
	connect(m_remove, &QPushButton::clicked, this, [this] {
		if (QTreeWidgetItem *i = m_lists->currentItem()) {
			change({ { "remove", i->data(0, Qt::UserRole).toString() } });
		}
	});
	connect(add, &QPushButton::clicked, this, [this] { addList(); });
	connect(m_update, &QPushButton::clicked, this, [this] {
		const QString error = m_client->updateAdblock();
		if (!error.isEmpty()) {
			QMessageBox::warning(this, T("WhiteGate"), T("The setting couldn't be changed:") + "\n" + error);
		}
	});
	connect(m_sites, &QTreeWidget::itemSelectionChanged, this, [this] {
		QTreeWidgetItem *i = m_sites->currentItem();
		m_allow->setEnabled(i != nullptr);
		m_allow->setText(i && i->data(0, Qt::UserRole).toBool() ? T("Block it again") : T("Don't block this site"));
	});
	connect(m_allow, &QPushButton::clicked, this, [this] {
		QTreeWidgetItem *i = m_sites->currentItem();
		if (i) {
			change({ { i->data(0, Qt::UserRole).toBool() ? "unallow" : "allow", i->text(0) } });
		}
	});
	connect(reset, &QPushButton::clicked, this, [this] {
		QMessageBox ask(QMessageBox::Question, T("WhiteGate"), T("Reset the numbers of blocked sites?"),
			QMessageBox::NoButton, this);
		QPushButton *yes = ask.addButton(T("Reset"), QMessageBox::DestructiveRole);
		ask.addButton(T("Cancel"), QMessageBox::RejectRole);
		ask.exec();
		if (ask.clickedButton() == static_cast<QAbstractButton *>(yes)) {
			change({ { "reset", true } });
		}
	});
}

void AdblockPage::change(const QJsonObject &c) {
	const QString error = m_client->setAdblock(c);
	if (!error.isEmpty()) {
		QMessageBox::warning(this, T("WhiteGate"), T("The setting couldn't be changed:") + "\n" + error);
	}
	setState(m_client->adblock(), m_client->status().value("mode").toString());
}

void AdblockPage::addList() {
	QDialog d(this);
	d.setWindowTitle(T("Add a list…"));
	auto *form = new QFormLayout(&d);
	auto *help = new QLabel(T("The web address of a filter list in AdGuard/uBlock form (||example.com^), hosts form, or one site per line."), &d);
	help->setWordWrap(true);
	form->addRow(help);
	auto *url = new QLineEdit(&d);
	url->setPlaceholderText("https://");
	url->setMinimumWidth(380);
	auto *name = new QLineEdit(&d);
	form->addRow(T("Address:"), url);
	form->addRow(T("Name:"), name);
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
	form->addRow(buttons);
	connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
	if (d.exec() != QDialog::Accepted || url->text().trimmed().isEmpty()) {
		return;
	}
	QJsonObject c{ { "add", url->text().trimmed() } };
	if (!name->text().trimmed().isEmpty()) {
		c.insert("name", name->text().trimmed());
	}
	change(c);
}

void AdblockPage::setState(const QJsonObject &state, const QString &mode) {
	m_state = state;
	m_filling = true;
	const bool on = state.value("enabled").toBool();
	m_on->setChecked(on);
	m_lists->setEnabled(on);
	m_update->setEnabled(on && !state.value("updating").toBool());
	m_update->setText(state.value("updating").toBool() ? T("Updating…") : T("Update now"));
	m_note->setText(on && mode == "log" ? T("Nothing is blocked in log mode: it starts when protection starts.") : QString());
	m_note->setVisible(!m_note->text().isEmpty());
	const QJsonObject sites = state.value("sites").toObject();
	m_summary->setText(T("Blocked so far: %1 times, %2 sites").arg(number((qint64)state.value("total").toDouble()))
		.arg(number(sites.size())));
	const QString current = m_lists->currentItem() ? m_lists->currentItem()->data(0, Qt::UserRole).toString() : QString();
	m_lists->clear();
	for (const auto &v : state.value("lists").toArray()) {
		const QJsonObject l = v.toObject();
		auto *i = new QTreeWidgetItem(m_lists);
		const QString id = l.value("id").toString();
		i->setText(0, l.value("custom").toBool() ? l.value("name").toString() : T(l.value("name").toString().toUtf8().constData()));
		i->setFlags(i->flags() | Qt::ItemIsUserCheckable);
		i->setCheckState(0, l.value("enabled").toBool() ? Qt::Checked : Qt::Unchecked);
		i->setData(0, Qt::UserRole, id);
		i->setData(0, Qt::UserRole + 1, l.value("custom").toBool());
		i->setToolTip(0, l.value("url").toString());
		const QString error = l.value("error").toString();
		i->setText(1, error.isEmpty() ? about(id) : T("Couldn't fetch:") + " " + error);
		i->setToolTip(1, i->text(1));
		const qint64 domains = (qint64)l.value("domains").toDouble();
		i->setText(2, domains ? number(domains) : QString("—"));
		i->setText(3, l.value("updated").toDouble() > 0 ? when((qint64)l.value("updated").toDouble())
			: (l.value("enabled").toBool() && on ? T("Not yet") : QString("—")));
		i->setText(4, number((qint64)l.value("blocked").toDouble()));
		for (int c : { 2, 4 }) {
			i->setTextAlignment(c, Qt::AlignRight | Qt::AlignVCenter);
		}
		if (!error.isEmpty()) {
			i->setForeground(1, QColor(0xB0, 0x20, 0x20));
		}
		if (id == current) {
			m_lists->setCurrentItem(i);
		}
	}
	/* Sites by times blocked; the ones let through, marked. */
	QStringList allowed;
	for (const auto &v : state.value("allow").toArray()) {
		allowed << v.toString();
	}
	const QString site = m_sites->currentItem() ? m_sites->currentItem()->text(0) : QString();
	m_sites->setSortingEnabled(false);
	m_sites->clear();
	for (auto it = sites.begin(); it != sites.end(); ++it) {
		const QJsonObject s = it.value().toObject();
		auto *i = new QTreeWidgetItem(m_sites);
		i->setText(0, it.key());
		i->setData(1, Qt::DisplayRole, (qlonglong)s.value("count").toDouble());
		i->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
		i->setText(2, when((qint64)s.value("last").toDouble()));
		QStringList apps;
		for (const auto &a : s.value("apps").toArray()) {
			apps << (a.toString() == "(unknown)" ? T("Unknown program") : a.toString());
		}
		i->setText(3, apps.join(", "));
		const bool let = allowed.contains(it.key());
		i->setData(0, Qt::UserRole, let);
		if (let) {
			i->setText(0, it.key());
			i->setToolTip(0, T("Not blocked (you let it through)"));
			for (int c = 0; c < 4; c++) {
				i->setForeground(c, QColor(0x80, 0x80, 0x80));
			}
			i->setText(3, T("Not blocked (you let it through)"));
		}
		if (it.key() == site) {
			m_sites->setCurrentItem(i);
		}
	}
	m_sites->setSortingEnabled(true);
	m_sites->sortByColumn(1, Qt::DescendingOrder);
	m_filling = false;
}
