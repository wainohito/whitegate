#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QWidget>

class Client;
class QLabel;
class QPushButton;
class QTreeWidget;

/* The connections WhiteGate refused, newest first, each one allowable. */
class BlockedPage : public QWidget {
public:
	BlockedPage(Client *client, QWidget *parent = nullptr);
	void setRecords(const QJsonArray &all);

private:
	void allowChosen();
	Client *m_client;
	QList<QJsonObject> m_rows;
	QTreeWidget *m_tree;
	QPushButton *m_allow;
	QLabel *m_note;
};
