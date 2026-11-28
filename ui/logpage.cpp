#include "logpage.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMap>
#include <QPushButton>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "words.h"

LogPage::LogPage(const QString &kind, QWidget *parent) : QWidget(parent), m_kind(kind) {
	auto *layout = new QVBoxLayout(this);
	m_empty = new QLabel(T("No records yet. Use the computer for a while and they appear here."), this);
	m_empty->setWordWrap(true);
	layout->addWidget(m_empty);

	auto *split = new QSplitter(this);
	m_programs = new QTreeWidget(split);
	m_programs->setHeaderLabels({ kind == "app" ? T("App") : T("Program"), T("Talked to") });
	m_programs->setRootIsDecorated(false);
	m_programs->setIconSize(QSize(24, 24));
	m_programs->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	m_programs->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);

	auto *right = new QWidget(split);
	auto *rl = new QVBoxLayout(right);
	rl->setContentsMargins(0, 0, 0, 0);
	m_about = new QLabel(T("Choose an app on the left to see where it talked to."), right);
	m_about->setWordWrap(true);
	m_about->setTextInteractionFlags(Qt::TextSelectableByMouse);
	rl->addWidget(m_about);
	m_places = new QTreeWidget(right);
	m_places->setHeaderLabels({ T("Place"), T("Where"), T("For"), T("Direction"), T("Times"), T("Last") });
	m_places->setRootIsDecorated(false);
	m_places->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	for (int c = 1; c < 6; c++) {
		m_places->header()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
	}
	rl->addWidget(m_places);
	auto *buttons = new QHBoxLayout;
	buttons->addStretch();
	m_ask = new QPushButton(T("Ask an AI what this is…"), right);
	m_ask->setEnabled(false);
	buttons->addWidget(m_ask);
	rl->addLayout(buttons);
	split->setStretchFactor(0, 2);
	split->setStretchFactor(1, 5);
	m_programs->setMinimumWidth(240);
	split->setSizes({ 280, 760 });
	layout->addWidget(split, 1);

	connect(m_programs, &QTreeWidget::itemSelectionChanged, this, [this] { showProgram(); });
	connect(m_places, &QTreeWidget::itemSelectionChanged, this, [this] {
		m_ask->setEnabled(!m_places->selectedItems().isEmpty());
	});
	connect(m_places, &QTreeWidget::itemDoubleClicked, this, [this] {
		if (askAi && !chosenRecord().isEmpty()) {
			askAi(chosenRecord());
		}
	});
	connect(m_ask, &QPushButton::clicked, this, [this] {
		if (askAi && !chosenRecord().isEmpty()) {
			askAi(chosenRecord());
		}
	});
}

static bool belongs(const QJsonObject &r, const QString &kind) {
	const QString k = r.value("kind").toString();
	if (kind == "app") {
		return k == "app" || k == "unknown";
	}
	return k == "system" || k == "none";
}

void LogPage::setRecords(const QJsonArray &all) {
	const QString keep = m_programs->currentItem() ? m_programs->currentItem()->data(0, Qt::UserRole).toString() : QString();
	m_records = QJsonArray();
	for (const auto &v : all) {
		if (belongs(v.toObject(), m_kind)) {
			m_records.append(v);
		}
	}
	/* One row per program: how many places, most recent first. */
	QMap<QString, QJsonObject> first;
	QMap<QString, int> places;
	QMap<QString, qint64> last;
	for (const auto &v : m_records) {
		const QJsonObject r = v.toObject();
		const QString app = r.value("app").toString();
		if (!first.contains(app)) {
			first.insert(app, r);
		}
		places[app]++;
		last[app] = qMax(last.value(app), (qint64)r.value("last").toDouble());
	}
	QList<QString> apps = first.keys();
	std::sort(apps.begin(), apps.end(), [&](const QString &a, const QString &b) {
		return last.value(a) > last.value(b);
	});
	m_programs->clear();
	QTreeWidgetItem *select = nullptr;
	for (const QString &app : apps) {
		auto *item = new QTreeWidgetItem(m_programs);
		item->setText(0, programName(first.value(app)));
		item->setIcon(0, programIcon(first.value(app)));
		item->setText(1, QString("%1 %2").arg(places.value(app)).arg(T("places")));
		item->setData(0, Qt::UserRole, app);
		if (app == keep) {
			select = item;
		}
	}
	m_empty->setVisible(apps.isEmpty());
	if (select) {
		m_programs->setCurrentItem(select);
	} else if (m_programs->topLevelItemCount() > 0 && keep.isEmpty()) {
		m_programs->setCurrentItem(m_programs->topLevelItem(0));
	}
	showProgram();
}

void LogPage::showProgram() {
	const QString keepPlace = m_places->currentItem() ? m_places->currentItem()->data(0, Qt::UserRole).toString() : QString();
	m_places->clear();
	QTreeWidgetItem *cur = m_programs->currentItem();
	if (!cur) {
		m_about->setText(T("Choose an app on the left to see where it talked to."));
		m_ask->setEnabled(false);
		return;
	}
	const QString app = cur->data(0, Qt::UserRole).toString();
	QList<QJsonObject> rows;
	for (const auto &v : m_records) {
		if (v.toObject().value("app").toString() == app) {
			rows << v.toObject();
		}
	}
	std::sort(rows.begin(), rows.end(), [](const QJsonObject &a, const QJsonObject &b) {
		return a.value("last").toDouble() > b.value("last").toDouble();
	});
	if (!rows.isEmpty()) {
		const QJsonObject &r = rows.first();
		QStringList about;
		about << "<b>" + programName(r).toHtmlEscaped() + "</b>";
		if (!r.value("exe").toString().isEmpty()) {
			about << T("Program file") + ": " + r.value("exe").toString().toHtmlEscaped();
		}
		if (!r.value("package").toString().isEmpty()) {
			about << T("Package") + ": " + r.value("package").toString().toHtmlEscaped();
		}
		if (!r.value("unit").toString().isEmpty()) {
			about << T("Service name") + ": " + r.value("unit").toString().toHtmlEscaped();
		}
		m_about->setText(about.join("<br>"));
	}
	QTreeWidgetItem *select = nullptr;
	for (int i = 0; i < rows.size(); i++) {
		const QJsonObject &r = rows[i];
		auto *item = new QTreeWidgetItem(m_places);
		const QString proto = r.value("proto").toString();
		const int port = r.value("port").toInt();
		const QString use = portUse(port, proto);
		item->setText(0, peerName(r));
		item->setToolTip(0, r.value("ip").toString());
		item->setText(1, placeOf(r));
		item->setText(2, use.isEmpty() ? QString("%1/%2").arg(port).arg(proto) : use);
		item->setToolTip(2, QString("%1/%2").arg(port).arg(proto));
		item->setText(3, r.value("dir").toString() == "in" ? T("In") : T("Out"));
		item->setText(4, QString::number((qint64)r.value("count").toDouble()));
		item->setText(5, when((qint64)r.value("last").toDouble()));
		const QString key = peerName(r) + "|" + QString::number(port) + "|" + proto + "|" + r.value("dir").toString();
		item->setData(0, Qt::UserRole, key);
		item->setData(1, Qt::UserRole, i);
		if (key == keepPlace) {
			select = item;
		}
	}
	m_placesRows = rows;
	if (!select && m_places->topLevelItemCount() > 0) {
		select = m_places->topLevelItem(0); /* so "Ask an AI" works at once */
	}
	if (select) {
		m_places->setCurrentItem(select);
	}
	m_ask->setEnabled(m_places->currentItem() != nullptr);
}

QJsonObject LogPage::chosenRecord() const {
	QTreeWidgetItem *item = m_places->currentItem();
	if (!item) {
		return {};
	}
	const int i = item->data(1, Qt::UserRole).toInt();
	return i >= 0 && i < m_placesRows.size() ? m_placesRows[i] : QJsonObject();
}
