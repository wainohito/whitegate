#include "detaildialog.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

#include "aidialog.h"
#include "words.h"

static QLabel *value(const QString &text, QWidget *parent) {
	auto *l = new QLabel(text, parent);
	l->setTextInteractionFlags(Qt::TextSelectableByMouse);
	l->setWordWrap(true);
	return l;
}

DetailDialog::DetailDialog(const QJsonObject &r, const QList<QJsonObject> &together, QWidget *parent)
		: QDialog(parent) {
	setWindowTitle(peerName(r));
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(14, 12, 14, 16);
	auto *form = new QFormLayout;
	form->setLabelAlignment(Qt::AlignRight);
	form->addRow(T("Program") + ":", value(programName(r), this));
	if (!r.value("exe").toString().isEmpty()) {
		form->addRow(T("Path") + ":", value(r.value("exe").toString(), this));
	}
	if (!r.value("package").toString().isEmpty()) {
		form->addRow(T("Package") + ":", value(r.value("package").toString(), this));
	}
	if (!r.value("unit").toString().isEmpty()) {
		form->addRow(T("Service name") + ":", value(r.value("unit").toString(), this));
	}
	const bool in = r.value("dir").toString() == "in";
	form->addRow(T("Direction") + ":", value(in ? T("From outside to this computer") : T("From this computer to outside"), this));
	form->addRow(T("Place") + ":", value(r.value("host").toString().isEmpty() ? T("(no name known)") : r.value("host").toString(), this));
	form->addRow(T("Address") + ":", value(r.value("ip").toString() + " (" + placeOf(r) + ")", this));
	const int port = r.value("port").toInt();
	const QString proto = r.value("proto").toString();
	const QString use = portUse(port, proto);
	form->addRow(T("Port") + ":", value(QString("%1/%2").arg(port).arg(proto) + (use.isEmpty() ? QString() : "  " + use), this));
	/* Times, first and last on one line: the window stays short. */
	form->addRow(T("Times") + ":", value(QString("%1　　%2: %3　　%4: %5")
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
			list->setFixedHeight(row * qMin(6, (int)names.size()) + 2 * list->frameWidth() + 2);
			/* The count under the label, so the labels stay narrow. */
			auto *label = new QLabel(T("At the same time") + ":\n" +
				(japanese() ? QString("%1 か所").arg(names.size()) : QString("%1 places").arg(names.size())), this);
			label->setAlignment(Qt::AlignRight | Qt::AlignTop);
			form->addRow(label, list);
		}
	}
	layout->addLayout(form);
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
