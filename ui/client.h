#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>

/* whitegated over D-Bus: each answer is JSON. Changes return an empty
 * string, or why they couldn't be made (not an administrator, say). */
class Client : public QObject {
	Q_OBJECT
public:
	explicit Client(QObject *parent = nullptr);
	bool available() const;
	QJsonObject status() const;
	QJsonArray log() const;
	QJsonArray connections() const;
	QJsonArray listeners() const;
	QJsonObject rules() const;
	QJsonArray pending() const;
	QString clearLog() const;
	QString setMode(const QString &mode) const;
	QString startProtection(const QString &mode) const;
	/* net: "internet", "lan" or "none"; ask: each new place asked. */
	QString setAppRule(const QString &app, const QString &net, bool ask) const;
	QString setHostRule(const QString &app, const QString &host, const QString &verdict) const;
	/* accept: "any", "lan", "ask" or "none". */
	QString setServiceRule(const QString &service, const QString &accept) const;
	QString forgetRule(const QString &app) const;
	QString answer(uint id, const QJsonObject &answer) const;
	QJsonObject adblock() const;
	QString setAdblock(const QJsonObject &change) const;
	QString updateAdblock() const;
	QString setEnabled(bool on) const;
	/* This desktop session can be asked (the agent says so at start). */
	void registerAgent() const;
signals:
	void changed(const QString &what);
	void asked(const QJsonObject &question);
	void askDone(uint id);
	/* whitegated (re)started: say again what was said to it. */
	void serviceStarted();
private slots:
	void onChanged(const QString &what);
	void onAsk(const QString &json);
	void onAskDone(uint id);
private:
	QString call(const char *method) const;
	QString change(const char *method, const QVariantList &args) const;
};
