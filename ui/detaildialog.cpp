#include "detaildialog.h"

#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

#include "aidialog.h"
#include "words.h"

static QLabel *value(const QString &text, QWidget *parent) {
	auto *l = new QLabel(text, parent);
	l->setTextInteractionFlags(Qt::TextSelectableByMouse);
	/* One line each: a wrapped label asks for more height than it shows. */
	/* The facts keep their height when the window grows: only the list of
	 * places reached at the same time takes the room. */
	l->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	return l;
}

DetailDialog::DetailDialog(const QJsonObject &r, const QList<QJsonObject> &together, QWidget *parent)
		: QDialog(parent) {
	setWindowTitle(peerName(r));
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(14, 12, 14, 16);
	/* Label and fact side by side, each row as tall as it needs; the list of
	 * places reached at the same time takes any extra height. */
	auto *form = new QGridLayout;
	form->setHorizontalSpacing(8);
	form->setVerticalSpacing(4);
	form->setColumnStretch(1, 1);
	int rows = 0;
	auto addRow = [&](QWidget *label, QWidget *field) {
		const bool list = qobject_cast<QListWidget *>(field) != nullptr;
		form->addWidget(label, rows, 0, Qt::AlignRight | (list ? Qt::AlignTop : Qt::AlignVCenter));
		if (list) {
			form->addWidget(field, rows, 1);
		} else {
			form->addWidget(field, rows, 1, Qt::AlignLeft | Qt::AlignVCenter);
		}
		rows++;
	};
	auto heading = [this](const QString &text) {
		auto *l = new QLabel(text, this);
		l->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
		return l;
	};
	addRow(heading(T("Program") + ":"), value(programName(r), this));
	if (!r.value("exe").toString().isEmpty()) {
		addRow(heading(T("Path") + ":"), value(r.value("exe").toString(), this));
	}
	if (!r.value("package").toString().isEmpty()) {
		addRow(heading(T("Package") + ":"), value(r.value("package").toString(), this));
	}
	if (!r.value("unit").toString().isEmpty()) {
		addRow(heading(T("Service name") + ":"), value(r.value("unit").toString(), this));
	}
	const bool in = r.value("dir").toString() == "in";
	addRow(heading(T("Direction") + ":"), value(in ? T("From outside to this computer") : T("From this computer to outside"), this));
	addRow(heading(T("Place") + ":"), value(r.value("host").toString().isEmpty() ? T("(no name known)") : r.value("host").toString(), this));
	addRow(heading(T("Address") + ":"), value(r.value("ip").toString() + " (" + placeOf(r) + ")", this));
	const int port = r.value("port").toInt();
	const QString proto = r.value("proto").toString();
	const QString use = portUse(port, proto);
	addRow(heading(T("Port") + ":"), value(QString("%1/%2").arg(port).arg(proto) + (use.isEmpty() ? QString() : "  " + use), this));
	/* Times, first and last on one line: the window stays short. */
	addRow(heading(T("Times") + ":"), value(QString("%1　　%2: %3　　%4: %5")
		.arg((qint64)r.value("count").toDouble())
		.arg(T("First"), when((qint64)r.value("first").toDouble()))
		.arg(T("Last"), when((qint64)r.value("last").toDouble())), this));
	if (!together.isEmpty()) {
		QStringList names;
		for (const QJsonObject &o : together) {
			if (peerName(o) != peerName(r) && !names.contains(peerName(o))) {
				names << peerName(o);
			}
		}
		if (!names.isEmpty()) {
			/* In a box of its own that scrolls: a web page can reach dozens. */
			auto *list = new QListWidget(this);
			list->addItems(names);
			list->setSelectionMode(QAbstractItemView::NoSelection);
			const int row = list->sizeHintForRow(0) > 0 ? list->sizeHintForRow(0) : 18;
			list->setMinimumHeight(row * qMin(6, (int)names.size()) + 2 * list->frameWidth() + 2);
			list->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
			/* The count under the label, so the labels stay narrow. */
			auto *label = new QLabel(T("At the same time") + ":\n" +
				(japanese() ? QString("%1 か所").arg(names.size()) : QString("%1 places").arg(names.size())), this);
			label->setAlignment(Qt::AlignRight | Qt::AlignTop);
			label->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
			addRow(label, list);
			form->setRowStretch(rows - 1, 1);
		}
	}
	layout->addLayout(form, 1);
	auto *buttons = new QDialogButtonBox(this);
	/* In the middle, clear of the window's resize corner. */
	buttons->setCenterButtons(true);
	QPushButton *ask = buttons->addButton(T("Ask an AI…"), QDialogButtonBox::ActionRole);
	QPushButton *close = buttons->addButton(T("Close"), QDialogButtonBox::RejectRole);
	close->setDefault(true);
	connect(ask, &QPushButton::clicked, this, [this, r] {
		AiDialog d(r, this);
		d.exec();
	});
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);
	setMinimumWidth(460);
}
