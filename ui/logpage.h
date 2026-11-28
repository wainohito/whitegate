#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QWidget>
#include <functional>

class QLabel;
class QPushButton;
class QTreeWidget;

/* What the apps (or the system's programs) talked to: programs on the
 * left, the places the chosen one talked to on the right. */
class LogPage : public QWidget {
public:
	LogPage(const QString &kind, QWidget *parent = nullptr);
	void setRecords(const QJsonArray &all);
	/* The record behind the chosen place, if any. */
	QJsonObject chosenRecord() const;
	std::function<void(const QJsonObject &)> askAi;

private:
	void showProgram();
	QString m_kind;
	QJsonArray m_records;
	QList<QJsonObject> m_placesRows;
	QTreeWidget *m_programs;
	QTreeWidget *m_places;
	QLabel *m_about;
	QLabel *m_empty;
	QPushButton *m_ask;
};
