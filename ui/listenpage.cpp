#include "listenpage.h"

#include <QHeaderView>
#include <QJsonObject>
#include <QLabel>
#include <QMap>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "words.h"

ListenPage::ListenPage(QWidget *parent) : QWidget(parent) {
	auto *layout = new QVBoxLayout(this);
	auto *about = new QLabel(T("Services that wait for connections. Those open to the network can be reached by other computers."), this);
	about->setWordWrap(true);
	layout->addWidget(about);
	m_tree = new QTreeWidget(this);
	m_tree->setHeaderLabels({ T("Service"), T("Who can connect"), T("For"), T("Port") });
	m_tree->setRootIsDecorated(false);
	m_tree->setIconSize(QSize(16, 16));
	m_tree->setUniformRowHeights(true);
	m_tree->header()->setSectionResizeMode(QHeaderView::Interactive);
	const QList<int> widths = { 240, 200, 170 };
	for (int c = 0; c < widths.size(); c++) {
		m_tree->setColumnWidth(c, widths[c]);
	}
	layout->addWidget(m_tree, 1);
}

void ListenPage::setListeners(const QJsonArray &all) {
	m_tree->clear();
	/* One row per service: its ports together, IPv4 and IPv6 as one;
	 * reachable from the network if any of its ports is. */
	struct Row { QJsonObject first; bool network = false; QStringList ports; QString use; };
	QMap<QString, Row> rows;
	for (const auto &v : all) {
		const QJsonObject l = v.toObject();
		Row &r = rows[l.value("app").toString()];
		if (r.first.isEmpty()) {
			r.first = l;
		}
		r.network = r.network || l.value("reach").toString() == "network";
		const QString port = QString("%1/%2").arg(l.value("lport").toInt()).arg(l.value("proto").toString());
		if (!r.ports.contains(port)) {
			r.ports << port;
		}
		const QString use = portUse(l.value("lport").toInt(), l.value("proto").toString());
		if (r.use.isEmpty()) {
			r.use = use;
		}
	}
	QList<Row> sorted = rows.values();
	std::sort(sorted.begin(), sorted.end(), [](const Row &a, const Row &b) {
		return a.network != b.network ? a.network : programName(a.first) < programName(b.first);
	});
	for (const Row &row : sorted) {
		const QJsonObject &l = row.first;
		auto *item = new QTreeWidgetItem(m_tree);
		item->setText(0, programName(l));
		item->setIcon(0, programIcon(l));
		const bool network = row.network;
		item->setText(1, network ? T("Other computers on the network") : T("Only this computer"));
		item->setText(2, row.use);
		QStringList ports = row.ports;
		std::sort(ports.begin(), ports.end(), [](const QString &a, const QString &b) {
			return a.section('/', 0, 0).toInt() < b.section('/', 0, 0).toInt();
		});
		QString shown = ports.mid(0, 2).join(", ");
		if (ports.size() > 2) {
			shown += japanese() ? QString(" ほか %1 個").arg(ports.size() - 2)
				: QString(" and %1 more").arg(ports.size() - 2);
		}
		item->setText(3, shown);
		item->setToolTip(3, ports.join(", "));
		QStringList tip;
		if (!l.value("unit").toString().isEmpty()) {
			tip << T("Service name") + ": " + l.value("unit").toString();
		}
		if (!l.value("exe").toString().isEmpty()) {
			tip << T("Program file") + ": " + l.value("exe").toString();
		}
		item->setToolTip(0, tip.join('\n'));
		if (network) {
			QFont f = item->font(1);
			f.setBold(true);
			item->setFont(1, f);
		}
	}
}
