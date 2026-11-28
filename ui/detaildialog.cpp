#include "detaildialog.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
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
	auto *form = new QFormLayout;
	form->setLabelAlignment(Qt::AlignRight);
	form->addRow(T("Program") + ":", value(programName(r), this));
	if (!r.value("exe").toString().isEmpty()) {
		form->addRow(T("Program file") + ":", value(r.value("exe").toString(), this));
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
	form->addRow(T("Times") + ":", value(QString::number((qint64)r.value("count").toDouble()), this));
	form->addRow(T("First") + ":", value(when((qint64)r.value("first").toDouble()), this));
	form->addRow(T("Last") + ":", value(when((qint64)r.value("last").toDouble()), this));
	if (!together.isEmpty()) {
		QStringList names;
		for (const QJsonObject &o : together) {
			if (peerName(o) != peerName(r) && !names.contains(peerName(o))) {
				names << peerName(o);
			}
		}
		if (!names.isEmpty()) {
			QStringList shown = names.mid(0, 12);
			if (names.size() > 12) {
				shown << (japanese() ? QString("ほか %1 か所").arg(names.size() - 12)
				                     : QString("and %1 more").arg(names.size() - 12));
			}
			form->addRow(T("At the same time") + ":", value(shown.join('\n'), this));
		}
	}
	layout->addLayout(form);
	auto *buttons = new QDialogButtonBox(this);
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
