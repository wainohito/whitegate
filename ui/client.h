#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>

/* whitegated over D-Bus: each answer is JSON. */
class Client : public QObject {
	Q_OBJECT
public:
	explicit Client(QObject *parent = nullptr);
	bool available() const;
	QJsonObject status() const;
	QJsonArray log() const;
	QJsonArray connections() const;
	QJsonArray listeners() const;
	/* Empty on success, else why not. */
	QString clearLog() const;
signals:
	void changed();
private slots:
	void onChanged(const QString &what);
private:
	QString call(const char *method) const;
};
