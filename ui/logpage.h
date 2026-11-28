#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QWidget>

class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

/* What the apps (or the system's programs) talked to: programs on the
 * left; on the right, the places the chosen one talked to, each with the
 * places reached within a few seconds of it (a web page and what it
 * loaded) underneath. */
class LogPage : public QWidget {
public:
	LogPage(const QString &kind, QWidget *parent = nullptr);
	~LogPage() override;
	void setRecords(const QJsonArray &all);

private:
	void showProgram();
	void showDetails(QTreeWidgetItem *item);
	QString m_kind;
	QJsonArray m_records;
	QList<QJsonObject> m_rows;          /* the chosen program's, by index */
	QList<QList<int>> m_groups;         /* rows that started together */
	QTreeWidget *m_programs;
	QTreeWidget *m_places;
	QLabel *m_about;
	QLabel *m_empty;
	QPushButton *m_details;
};
