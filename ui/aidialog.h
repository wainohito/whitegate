#pragma once

#include <QDialog>
#include <QJsonObject>

class QComboBox;
class QPlainTextEdit;

/* "What is this connection?": the question, shown in full before it is
 * sent anywhere, then opened in the chosen AI service in the browser. */
class AiDialog : public QDialog {
public:
	AiDialog(const QJsonObject &record, QWidget *parent = nullptr);
	static QString question(const QJsonObject &record);

private:
	void openInBrowser();
	QPlainTextEdit *m_text;
	QComboBox *m_service;
};
