#pragma once

#include <QJsonArray>
#include <QWidget>

class QTreeWidget;

/* The services waiting for connections, and who could reach them. */
class ListenPage : public QWidget {
public:
	explicit ListenPage(QWidget *parent = nullptr);
	void setListeners(const QJsonArray &all);

private:
	QTreeWidget *m_tree;
};
