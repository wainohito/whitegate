#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>

class Client;
class QDialog;

/* Runs in each person's session (whitegate --agent, started at login):
 * whitegated asks it about each connection it doesn't know, and it shows
 * the question in a small window. */
class Agent : public QObject {
public:
	explicit Agent(Client *client);

private:
	void ask(const QJsonObject &q);
	void done(uint id);
	Client *m_client;
	QHash<uint, QDialog *> m_open;
};
