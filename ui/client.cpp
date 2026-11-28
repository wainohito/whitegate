#include "client.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QJsonDocument>

static const char SERVICE[] = "org.whitegate.Daemon1";
static const char PATH[] = "/org/whitegate/Daemon1";
static const char IFACE[] = "org.whitegate.Daemon1";

Client::Client(QObject *parent) : QObject(parent) {
	QDBusConnection::systemBus().connect(SERVICE, PATH, IFACE, "Changed", this,
		SLOT(onChanged(QString)));
}

void Client::onChanged(const QString &) {
	emit changed();
}

QString Client::call(const char *method) const {
	QDBusInterface i(SERVICE, PATH, IFACE, QDBusConnection::systemBus());
	QDBusReply<QString> r = i.call(method);
	return r.isValid() ? r.value() : QString();
}

bool Client::available() const {
	return !call("GetStatus").isEmpty();
}

QJsonObject Client::status() const {
	return QJsonDocument::fromJson(call("GetStatus").toUtf8()).object();
}

QJsonArray Client::log() const {
	return QJsonDocument::fromJson(call("GetLog").toUtf8()).array();
}

QJsonArray Client::connections() const {
	return QJsonDocument::fromJson(call("GetConnections").toUtf8()).array();
}

QJsonArray Client::listeners() const {
	return QJsonDocument::fromJson(call("GetListeners").toUtf8()).array();
}

QString Client::clearLog() const {
	QDBusInterface i(SERVICE, PATH, IFACE, QDBusConnection::systemBus());
	QDBusMessage r = i.call("ClearLog");
	return r.type() == QDBusMessage::ErrorMessage ? r.errorMessage() : QString();
}
