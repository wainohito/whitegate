#pragma once

#include <QJsonArray>
#include <QWidget>

class Client;
class QTreeWidget;

/* The services waiting for connections, and who could reach them. */
class ListenPage : public QWidget {
public:
	explicit ListenPage(Client *client, QWidget *parent = nullptr);
	void setListeners(const QJsonArray &all, const QJsonObject &rules);

private:
	Client *m_client;
	QTreeWidget *m_tree;
};
