#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QWidget>

class Client;
class QPushButton;
class QTreeWidget;

/* The allow list and the block list at a glance, by what they allow. */
class RulesPage : public QWidget {
public:
	RulesPage(Client *client, QWidget *parent = nullptr);
	void setRules(const QJsonObject &rules, const QJsonArray &log);

private:
	void removeChosen();
	Client *m_client;
	QTreeWidget *m_tree;
	QPushButton *m_remove;
};
