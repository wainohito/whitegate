#pragma once

#include <QDialog>
#include <QJsonObject>
#include <QList>

/* Everything known about one place a program talked to, and the places
 * it talked to at the same moment; "Ask an AI…" goes on to the check of
 * what would be sent. */
class DetailDialog : public QDialog {
public:
	DetailDialog(const QJsonObject &record, const QList<QJsonObject> &together, QWidget *parent = nullptr);
};
