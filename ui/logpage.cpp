#include "logpage.h"

#include <QDateTime>
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QHeaderView>
#include <QLabel>
#include <QMap>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "client.h"
#include "detaildialog.h"
#include "words.h"

/* Places first reached within this many seconds of the one before belong
 * to the same moment: a page and the images, fonts and ads it loads. */
static const qint64 TOGETHER_SECS = 3;

/* What a program may do, in a word for the list. */
static QString ruleWord(const QJsonObject &rules, const QString &app, const QString &package) {
	bool found = false;
	const QJsonObject rule = ruleFor(rules, "apps", app, package, &found);
	if (!found) {
		return app.startsWith('(') ? QString() : T("Not set");
	}
	const QString net = rule.value("net").toString();
	return net == "none" ? T("No network") : net == "lan" ? T("LAN only") : T("Internet");
}

LogPage::LogPage(const QString &kind, Client *client, QWidget *parent)
		: QWidget(parent), m_client(client), m_kind(kind) {
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(6, 6, 6, 6);
	m_empty = new QLabel(T("No records yet. Use the computer for a while and they appear here."), this);
	m_empty->setWordWrap(true);
	layout->addWidget(m_empty);

	auto *split = new QSplitter(this);
	m_programs = new QTreeWidget(split);
	m_programs->setHeaderLabels({ kind == "app" ? T("App") : T("Program"), T("Allowed"), T("Talked to") });
	m_programs->setRootIsDecorated(false);
	m_programs->setUniformRowHeights(true);
	m_programs->setIconSize(QSize(16, 16));
	m_programs->header()->setStretchLastSection(false);
	m_programs->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	m_programs->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	m_programs->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);

	auto *right = new QWidget(split);
	auto *rl = new QVBoxLayout(right);
	rl->setContentsMargins(0, 0, 0, 0);
	rl->setSpacing(4);
	m_about = new QLabel(T("Choose an app on the left to see where it talked to."), right);
	m_about->setWordWrap(true);
	m_about->setTextInteractionFlags(Qt::TextSelectableByMouse);
	rl->addWidget(m_about);
	/* What this program may do. */
	m_ruleRow = new QWidget(right);
	auto *rule = new QHBoxLayout(m_ruleRow);
	rule->setContentsMargins(0, 0, 0, 0);
	rule->addWidget(new QLabel(T("May talk to:"), m_ruleRow));
	m_net = new QComboBox(m_ruleRow);
	m_net->addItem(T("The Internet and the local network"), "internet");
	m_net->addItem(T("The local network only"), "lan");
	m_net->addItem(T("Nothing (blocked)"), "none");
	m_net->addItem(T("Not set yet (asks first)"), "");
	rule->addWidget(m_net);
	m_askEach = new QCheckBox(T("Ask before each new place"), m_ruleRow);
	rule->addWidget(m_askEach);
	rule->addStretch();
	rl->addWidget(m_ruleRow);
	connect(m_net, qOverload<int>(&QComboBox::activated), this, [this] { ruleChosen(); });
	connect(m_askEach, &QCheckBox::clicked, this, [this] { ruleChosen(); });
	m_places = new QTreeWidget(right);
	m_places->setHeaderLabels({ T("Place"), T("Where"), T("For"), T("Direction"), T("Times"), T("Last") });
	m_places->setUniformRowHeights(true);
	m_places->setAllColumnsShowFocus(true);
	/* Every column can be dragged wider or narrower; the widths are kept. */
	m_places->header()->setSectionResizeMode(QHeaderView::Interactive);
	m_places->header()->setStretchLastSection(true);
	const QList<int> widths = { 180, 96, 136, 40, 40 };
	for (int c = 0; c < widths.size(); c++) {
		m_places->setColumnWidth(c, widths[c]);
	}
	fitHeadings(m_places);
	QSettings st;
	m_places->header()->restoreState(st.value("columns/places-" + kind).toByteArray());
	rl->addWidget(m_places, 1);
	auto *buttons = new QHBoxLayout;
	auto *hint = new QLabel(T("Double-click a place for its details."), right);
	QFont small = hint->font();
	small.setPointSizeF(small.pointSizeF() * 0.9);
	hint->setFont(small);
	buttons->addWidget(hint);
	buttons->addStretch();
	m_details = new QPushButton(T("Details…"), right);
	m_details->setEnabled(false);
	buttons->addWidget(m_details);
	rl->addLayout(buttons);
	split->setStretchFactor(0, 2);
	split->setStretchFactor(1, 5);
	split->setSizes({ 240, 600 });
	layout->addWidget(split, 1);

	connect(m_programs, &QTreeWidget::itemSelectionChanged, this, [this] { showProgram(); });
	connect(m_places, &QTreeWidget::itemSelectionChanged, this, [this] {
		m_details->setEnabled(m_places->currentItem() != nullptr);
	});
	connect(m_places, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item) {
		showDetails(item);
	});
	connect(m_details, &QPushButton::clicked, this, [this] { showDetails(m_places->currentItem()); });
}

LogPage::~LogPage() {
	QSettings st;
	st.setValue("columns/places-" + m_kind, m_places->header()->saveState());
}

static bool belongs(const QJsonObject &r, const QString &kind) {
	const QString k = r.value("kind").toString();
	if (kind == "app") {
		return k == "app" || k == "unknown";
	}
	return k == "system" || k == "none";
}

void LogPage::setRecords(const QJsonArray &all, const QJsonObject &rules) {
	m_rules = rules;
	const QString keep = m_programs->currentItem() ? m_programs->currentItem()->data(0, Qt::UserRole).toString() : QString();
	m_records = QJsonArray();
	for (const auto &v : all) {
		if (belongs(v.toObject(), m_kind)) {
			m_records.append(v);
		}
	}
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
	m_programs->blockSignals(true);
	m_programs->clear();
	QTreeWidgetItem *select = nullptr;
	for (const QString &app : apps) {
		auto *item = new QTreeWidgetItem(m_programs);
		item->setText(0, programName(first.value(app)));
		item->setIcon(0, programIcon(first.value(app)));
		item->setText(1, ruleWord(rules, app, first.value(app).value("package").toString()));
		item->setText(2, QString::number(places.value(app)));
		item->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
		item->setData(0, Qt::UserRole, app);
		if (app == keep) {
			select = item;
		}
	}
	m_programs->blockSignals(false);
	m_empty->setVisible(apps.isEmpty());
	if (!select && m_programs->topLevelItemCount() > 0) {
		select = m_programs->topLevelItem(0);
	}
	if (select) {
		m_programs->setCurrentItem(select);
	}
	showProgram();
}

static void fillRow(QTreeWidgetItem *item, const QJsonObject &r) {
	const QString proto = r.value("proto").toString();
	const int port = r.value("port").toInt();
	const QString use = portUse(port, proto);
	item->setText(0, peerName(r));
	item->setToolTip(0, r.value("ip").toString());
	item->setText(1, placeOf(r));
	item->setText(2, use.isEmpty() ? QString("%1/%2").arg(port).arg(proto) : use);
	item->setToolTip(2, QString("%1/%2").arg(port).arg(proto));
	item->setText(3, r.value("dir").toString() == "in" ? T("In") : T("Out"));
	const qint64 blocked = (qint64)r.value("blocked").toDouble();
	const qint64 count = (qint64)r.value("count").toDouble();
	/* Refused ones say so, in red: "Blocked 3". */
	item->setText(4, blocked ? (count ? QString("%1 / %2 %3").arg(count).arg(T("Blocked")).arg(blocked)
		: QString("%1 %2").arg(T("Blocked")).arg(blocked)) : QString::number(count));
	item->setTextAlignment(4, Qt::AlignRight | Qt::AlignVCenter);
	item->setText(5, when(qMax((qint64)r.value("last").toDouble(), (qint64)r.value("last_blocked").toDouble())));
	if (blocked && !count) {
		for (int c = 0; c < 6; c++) {
			item->setForeground(c, QColor(0xB0, 0x20, 0x20));
		}
	}
}

void LogPage::showProgram() {
	m_places->clear();
	m_rows.clear();
	m_groups.clear();
	QTreeWidgetItem *cur = m_programs->currentItem();
	if (!cur) {
		m_about->setText(T("Choose an app on the left to see where it talked to."));
		m_details->setEnabled(false);
		m_ruleRow->setVisible(false);
		return;
	}
	const QString app = cur->data(0, Qt::UserRole).toString();
	showRule(app);
	for (const auto &v : m_records) {
		if (v.toObject().value("app").toString() == app) {
			m_rows << v.toObject();
		}
	}
	/* In the order first reached, so each moment's places stay together. */
	std::sort(m_rows.begin(), m_rows.end(), [](const QJsonObject &a, const QJsonObject &b) {
		return a.value("first").toDouble() < b.value("first").toDouble();
	});
	if (!m_rows.isEmpty()) {
		const QJsonObject &r = m_rows.first();
		QStringList about;
		about << "<b>" + programName(r).toHtmlEscaped() + "</b>";
		if (!r.value("package").toString().isEmpty()) {
			about << T("Package") + ": " + r.value("package").toString().toHtmlEscaped();
		} else if (!r.value("exe").toString().isEmpty()) {
			about << r.value("exe").toString().toHtmlEscaped();
		}
		m_about->setText(about.join("  "));
	}
	/* Moments: a place, and the ones first reached a few seconds after. */
	qint64 start = -1000000;
	for (int i = 0; i < m_rows.size(); i++) {
		const qint64 t = (qint64)m_rows[i].value("first").toDouble();
		if (m_groups.isEmpty() || t - start > TOGETHER_SECS || m_rows[i].value("dir").toString() == "in") {
			m_groups.append(QList<int>{ i });
			start = t;
		} else {
			m_groups.last().append(i);
			start = t; /* a page that keeps loading stays one moment */
		}
	}
	/* Newest moment first. A moment of several places is a row of its own
	 * ("07:39:12  www.example.com and 24 more"), the places under it: which
	 * of them was the page itself can't be told (it is encrypted), but the
	 * time and the first name say when and roughly what. */
	for (int g = m_groups.size() - 1; g >= 0; g--) {
		const QList<int> &group = m_groups[g];
		QTreeWidgetItem *parent = nullptr;
		if (group.size() > 1) {
			parent = new QTreeWidgetItem(m_places);
			const QJsonObject &first = m_rows[group.first()];
			const QString time = QDateTime::fromSecsSinceEpoch((qint64)first.value("first").toDouble()).toString("HH:mm:ss");
			parent->setText(0, time + "  " + peerName(first) + " " +
				(japanese() ? QString("ほか %1 か所").arg(group.size() - 1)
				            : QString("and %1 more").arg(group.size() - 1)));
			parent->setFirstColumnSpanned(true);
			QFont bold = parent->font(0);
			bold.setBold(true);
			parent->setFont(0, bold);
			parent->setData(0, Qt::UserRole, -1);
			parent->setData(1, Qt::UserRole, g);
		}
		for (int k = 0; k < group.size(); k++) {
			auto *item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_places);
			fillRow(item, m_rows[group[k]]);
			item->setData(0, Qt::UserRole, group[k]);
			item->setData(1, Qt::UserRole, g);
		}
	}
	if (m_places->topLevelItemCount() > 0) {
		m_places->setCurrentItem(m_places->topLevelItem(0));
	}
	m_details->setEnabled(m_places->currentItem() != nullptr);
}

void LogPage::showDetails(QTreeWidgetItem *item) {
	if (!item) {
		return;
	}
	const int i = item->data(0, Qt::UserRole).toInt();
	const int g = item->data(1, Qt::UserRole).toInt();
	if (i < 0) {
		return; /* a moment: the list opens and closes it itself */
	}
	if (i >= m_rows.size()) {
		return;
	}
	QList<QJsonObject> together;
	if (g >= 0 && g < m_groups.size()) {
		for (int k : m_groups[g]) {
			together << m_rows[k];
		}
	}
	DetailDialog d(m_rows[i], together, this);
	d.exec();
}

void LogPage::showRule(const QString &app) {
	m_app = app;
	/* Stand-ins (name lookups, closed ports) have no rule of their own. */
	m_ruleRow->setVisible(!app.startsWith('('));
	QString package;
	for (const auto &v : m_records) {
		if (v.toObject().value("app").toString() == app) {
			package = v.toObject().value("package").toString();
			break;
		}
	}
	bool found = false;
	const QJsonObject rule = ruleFor(m_rules, "apps", app, package, &found);
	const QString net = found ? rule.value("net").toString("internet") : QString();
	m_net->setCurrentIndex(qMax(0, m_net->findData(net)));
	m_askEach->setChecked(rule.value("ask").toBool());
	m_askEach->setEnabled(net == "internet");
}

void LogPage::ruleChosen() {
	const QString net = m_net->currentData().toString();
	QString error;
	if (net.isEmpty()) {
		error = m_client->forgetRule(m_app);
	} else {
		error = m_client->setAppRule(m_app, net, net == "internet" && m_askEach->isChecked());
	}
	if (!error.isEmpty()) {
		QMessageBox::warning(this, T("WhiteGate"), T("The setting couldn't be changed:") + "\n" + error);
	}
	m_askEach->setEnabled(net == "internet");
}
