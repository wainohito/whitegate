#include "rulespage.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMap>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "client.h"
#include "words.h"

/* Each row says what it is: kind ("app", "host" or "service"), the
 * program or service, and the place for a host rule. */
enum { KindRole = Qt::UserRole, AppRole, HostRole };

RulesPage::RulesPage(Client *client, QWidget *parent) : QWidget(parent), m_client(client) {
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(6, 6, 6, 6);
	auto *about = new QLabel(T("What is allowed and what is refused. Remove a line to decide again."), this);
	about->setWordWrap(true);
	layout->addWidget(about);
	m_tree = new QTreeWidget(this);
	m_tree->setHeaderHidden(true);
	/* Every row as tall as one with an icon (headings have none). */
	m_tree->setUniformRowHeights(false);
	m_tree->setStyleSheet("QTreeView::item { min-height: 20px; }");
	m_tree->setIconSize(QSize(16, 16));
	layout->addWidget(m_tree, 1);
	auto *row = new QHBoxLayout;
	row->addStretch();
	m_remove = new QPushButton(T("Remove"), this);
	m_remove->setEnabled(false);
	row->addWidget(m_remove);
	layout->addLayout(row);
	connect(m_tree, &QTreeWidget::itemSelectionChanged, this, [this] {
		QTreeWidgetItem *i = m_tree->currentItem();
		m_remove->setEnabled(i && !i->data(0, KindRole).toString().isEmpty());
	});
	connect(m_remove, &QPushButton::clicked, this, [this] { removeChosen(); });
}

void RulesPage::setRules(const QJsonObject &rules, const QJsonArray &log) {
	/* Names and icons for the programs, from what was seen. */
	QMap<QString, QJsonObject> seen;
	for (const auto &v : log) {
		const QJsonObject r = v.toObject();
		if (!seen.contains(r.value("app").toString())) {
			seen.insert(r.value("app").toString(), r);
		}
	}
	auto named = [&](const QString &app) {
		QJsonObject o = seen.value(app);
		if (o.isEmpty()) {
			o.insert("app", app);
			o.insert("name", app.section('/', -1));
		}
		return o;
	};
	QSet<QString> open;
	for (int i = 0; i < m_tree->topLevelItemCount(); i++) {
		if (m_tree->topLevelItem(i)->isExpanded()) {
			open.insert(m_tree->topLevelItem(i)->text(0));
		}
	}
	m_tree->clear();
	QMap<QString, QTreeWidgetItem *> groups;
	auto group = [&](const QString &title) {
		QTreeWidgetItem *g = groups.value(title);
		if (!g) {
			g = new QTreeWidgetItem(m_tree);
			g->setText(0, title);
			QFont f = g->font(0);
			f.setBold(true);
			g->setFont(0, f);
			groups.insert(title, g);
		}
		return g;
	};
	const QStringList order = { T("Internet and LAN"), T("LAN only"), T("Refused (no network)"),
		T("Places allowed"), T("Places refused"), T("Accepted from anyone"),
		T("Accepted from the local network"), T("Asked each time"), T("Accepted from no one") };
	for (const QString &title : order) {
		group(title);
	}
	const QJsonObject apps = rules.value("apps").toObject();
	for (auto it = apps.begin(); it != apps.end(); ++it) {
		const QJsonObject rule = it.value().toObject();
		const QString net = rule.value("net").toString("internet");
		const QJsonObject who = named(it.key());
		auto *item = new QTreeWidgetItem(group(net == "none" ? T("Refused (no network)")
			: net == "lan" ? T("LAN only") : T("Internet and LAN")));
		item->setText(0, programName(who));
		item->setIcon(0, programIcon(who));
		item->setData(0, KindRole, "app");
		item->setData(0, AppRole, it.key());
		const QJsonObject hosts = rule.value("hosts").toObject();
		for (auto h = hosts.begin(); h != hosts.end(); ++h) {
			auto *hi = new QTreeWidgetItem(group(h.value().toString() == "allow" ? T("Places allowed") : T("Places refused")));
			hi->setText(0, QString("%1 → %2").arg(programName(who), h.key()));
			hi->setData(0, KindRole, "host");
			hi->setData(0, AppRole, it.key());
			hi->setData(0, HostRole, h.key());
		}
	}
	const QJsonObject services = rules.value("services").toObject();
	for (auto it = services.begin(); it != services.end(); ++it) {
		const QString accept = it.value().toObject().value("accept").toString("none");
		const QJsonObject who = named(it.key());
		auto *item = new QTreeWidgetItem(group(accept == "any" ? T("Accepted from anyone")
			: accept == "lan" ? T("Accepted from the local network")
			: accept == "ask" ? T("Asked each time") : T("Accepted from no one")));
		item->setText(0, programName(who));
		item->setIcon(0, programIcon(who));
		item->setData(0, KindRole, "service");
		item->setData(0, AppRole, it.key());
	}
	for (QTreeWidgetItem *g : groups) {
		g->setText(0, QString("%1 (%2)").arg(g->text(0)).arg(g->childCount()));
		g->setExpanded(g->childCount() > 0);
		g->setHidden(g->childCount() == 0);
	}
}

void RulesPage::removeChosen() {
	QTreeWidgetItem *i = m_tree->currentItem();
	if (!i) {
		return;
	}
	const QString kind = i->data(0, KindRole).toString();
	const QString app = i->data(0, AppRole).toString();
	QString error;
	if (kind == "host") {
		error = m_client->setHostRule(app, i->data(0, HostRole).toString(), QString());
	} else if (!kind.isEmpty()) {
		error = m_client->forgetRule(app);
	}
	if (!error.isEmpty()) {
		QMessageBox::warning(this, T("WhiteGate"), T("The setting couldn't be changed:") + "\n" + error);
	}
}
