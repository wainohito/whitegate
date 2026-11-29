#pragma once

#include <QMainWindow>

class AdblockPage;
class BlockedPage;
class Client;
class QComboBox;
class QPushButton;
class RulesPage;
class ListenPage;
class LogPage;
class NowPage;
class QLabel;
class QStackedWidget;
class QTabWidget;
class QTimer;

class MainWindow : public QMainWindow {
public:
	explicit MainWindow(Client *client);
	void showTab(const QString &name);

private:
	void refresh();
	void refreshNow();
	void clearLog();
	void modeChosen();
	void startProtecting();
	QComboBox *m_mode;
	QPushButton *m_start;
	QLabel *m_icon;
	BlockedPage *m_blocked;
	RulesPage *m_rules;
	AdblockPage *m_adblock;
	Client *m_client;
	QStackedWidget *m_stack;
	QLabel *m_bannerTitle;
	QLabel *m_bannerText;
	QTabWidget *m_tabs;
	LogPage *m_apps;
	LogPage *m_system;
	NowPage *m_now;
	ListenPage *m_listen;
	QTimer *m_settle;
	QTimer *m_nowTimer;
};
