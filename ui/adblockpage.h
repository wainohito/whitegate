#pragma once

#include <QJsonObject>
#include <QWidget>

class Client;
class QCheckBox;
class QLabel;
class QPushButton;
class QTreeWidget;

/* Ad and tracker blocking: whether to, with which filter lists, and what
 * it has blocked so far, in numbers. */
class AdblockPage : public QWidget {
public:
	AdblockPage(Client *client, QWidget *parent = nullptr);
	void setState(const QJsonObject &state, const QString &mode);

private:
	void change(const QJsonObject &c);
	void addList();
	Client *m_client;
	QJsonObject m_state;
	bool m_filling = false;
	QCheckBox *m_on;
	QLabel *m_summary;
	QLabel *m_note;
	QTreeWidget *m_lists;
	QPushButton *m_update;
	QPushButton *m_remove;
	QTreeWidget *m_sites;
	QPushButton *m_allow;
};
