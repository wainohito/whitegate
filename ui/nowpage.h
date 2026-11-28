#pragma once

#include <QJsonArray>
#include <QWidget>

class QRadioButton;
class QTreeWidget;

/* The connections open right now, grouped by app or by place. */
class NowPage : public QWidget {
public:
	explicit NowPage(QWidget *parent = nullptr);
	void setConnections(const QJsonArray &all);

private:
	void fill();
	QJsonArray m_all;
	QRadioButton *m_byApp;
	QTreeWidget *m_tree;
};
