#include "nowpage.h"

#include <QButtonGroup>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonObject>
#include <QLabel>
#include <QMap>
#include <QRadioButton>
#include <QSet>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "words.h"

NowPage::NowPage(QWidget *parent) : QWidget(parent) {
	auto *layout = new QVBoxLayout(this);
	auto *top = new QHBoxLayout;
	top->addWidget(new QLabel(T("Connections open right now."), this));
	top->addStretch();
	m_byApp = new QRadioButton(T("By app"), this);
	auto *byPlace = new QRadioButton(T("By place"), this);
	m_byApp->setChecked(true);
	auto *group = new QButtonGroup(this);
	group->addButton(m_byApp);
	group->addButton(byPlace);
	top->addWidget(m_byApp);
	top->addWidget(byPlace);
	layout->addLayout(top);
	m_tree = new QTreeWidget(this);
	m_tree->setIconSize(QSize(16, 16));
	m_tree->setUniformRowHeights(true);
	m_tree->header()->setSectionResizeMode(QHeaderView::Interactive);
	m_tree->setColumnWidth(0, 320);
	m_tree->setColumnWidth(1, 150);
	layout->addWidget(m_tree, 1);
	connect(m_byApp, &QRadioButton::toggled, this, [this] { fill(); });
}

void NowPage::setConnections(const QJsonArray &all) {
	m_all = all;
	fill();
}

/* "Web pages (encrypted)" or "443/tcp". */
static QString useOf(const QJsonObject &c) {
	const QString use = portUse(c.value("port").toInt(), c.value("proto").toString());
	return use.isEmpty() ? QString("%1/%2").arg(c.value("port").toInt()).arg(c.value("proto").toString()) : use;
}

void NowPage::fill() {
	const bool byApp = m_byApp->isChecked();
	QSet<QString> open;
	for (int i = 0; i < m_tree->topLevelItemCount(); i++) {
		if (m_tree->topLevelItem(i)->isExpanded()) {
			open.insert(m_tree->topLevelItem(i)->data(0, Qt::UserRole).toString());
		}
	}
	m_tree->clear();
	m_tree->setHeaderLabels(byApp ? QStringList{ T("App"), T("Where"), T("For") }
		: QStringList{ T("Place"), T("Where"), T("For") });
	QMap<QString, QTreeWidgetItem *> groups;
	for (const auto &v : m_all) {
		const QJsonObject c = v.toObject();
		const QString key = byApp ? c.value("app").toString() : peerName(c);
		QTreeWidgetItem *g = groups.value(key);
		if (!g) {
			g = new QTreeWidgetItem(m_tree);
			g->setData(0, Qt::UserRole, key);
			if (byApp) {
				g->setText(0, programName(c));
				g->setIcon(0, programIcon(c));
			} else {
				g->setText(0, peerName(c));
				g->setText(1, placeOf(c));
				g->setToolTip(0, c.value("ip").toString());
			}
			groups.insert(key, g);
		}
		auto *item = new QTreeWidgetItem(g);
		if (byApp) {
			item->setText(0, peerName(c));
			item->setToolTip(0, c.value("ip").toString());
			item->setText(1, placeOf(c));
		} else {
			item->setText(0, programName(c));
			item->setIcon(0, programIcon(c));
		}
		item->setText(2, useOf(c));
	}
	for (QTreeWidgetItem *g : groups) {
		g->setText(2, QString::number(g->childCount()));
		g->setExpanded(open.isEmpty() || open.contains(g->data(0, Qt::UserRole).toString()));
	}
	m_tree->sortItems(0, Qt::AscendingOrder);
}
