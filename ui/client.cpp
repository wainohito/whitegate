#include "client.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QJsonDocument>

static const char SERVICE[] = "org.whitegate.Daemon1";
static const char PATH[] = "/org/whitegate/Daemon1";
static const char IFACE[] = "org.whitegate.Daemon1";

Client::Client(QObject *parent) : QObject(parent) {
	QDBusConnection bus = QDBusConnection::systemBus();
	bus.connect(SERVICE, PATH, IFACE, "Changed", this, SLOT(onChanged(QString)));
	bus.connect(SERVICE, PATH, IFACE, "Ask", this, SLOT(onAsk(QString)));
	bus.connect(SERVICE, PATH, IFACE, "AskDone", this, SLOT(onAskDone(uint)));
	auto *watch = new QDBusServiceWatcher(SERVICE, bus, QDBusServiceWatcher::WatchForRegistration, this);
	connect(watch, &QDBusServiceWatcher::serviceRegistered, this, &Client::serviceStarted);
}

void Client::onChanged(const QString &what) {
	emit changed(what);
}

void Client::onAsk(const QString &json) {
	emit asked(QJsonDocument::fromJson(json.toUtf8()).object());
}

void Client::onAskDone(uint id) {
	emit askDone(id);
}

QString Client::call(const char *method) const {
	QDBusInterface i(SERVICE, PATH, IFACE, QDBusConnection::systemBus());
	QDBusReply<QString> r = i.call(method);
	return r.isValid() ? r.value() : QString();
}

QString Client::change(const char *method, const QVariantList &args) const {
	QDBusInterface i(SERVICE, PATH, IFACE, QDBusConnection::systemBus());
	QDBusMessage r = i.callWithArgumentList(QDBus::Block, method, args);
	return r.type() == QDBusMessage::ErrorMessage ? r.errorMessage() : QString();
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

QJsonObject Client::rules() const {
	return QJsonDocument::fromJson(call("GetRules").toUtf8()).object();
}

QJsonArray Client::pending() const {
	return QJsonDocument::fromJson(call("GetPending").toUtf8()).array();
}

QString Client::clearLog() const {
	return change("ClearLog", {});
}

QString Client::setMode(const QString &mode) const {
	return change("SetMode", { mode });
}

QString Client::startProtection(const QString &mode) const {
	return change("StartProtection", { mode });
}

QString Client::setAppRule(const QString &app, const QString &net, bool ask) const {
	QJsonObject o{ { "net", net }, { "ask", ask } };
	return change("SetAppRule", { app, QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)) });
}

QString Client::setHostRule(const QString &app, const QString &host, const QString &verdict) const {
	return change("SetHostRule", { app, host, verdict });
}

QString Client::setServiceRule(const QString &service, const QString &accept) const {
	return change("SetServiceRule", { service, accept });
}

QString Client::forgetRule(const QString &app) const {
	return change("ForgetRule", { app });
}

QString Client::answer(uint id, const QJsonObject &a) const {
	return change("Answer", { QVariant::fromValue(id), QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact)) });
}

QJsonObject Client::adblock() const {
	return QJsonDocument::fromJson(call("GetAdblock").toUtf8()).object();
}

QString Client::setAdblock(const QJsonObject &c) const {
	return change("SetAdblock", { QString::fromUtf8(QJsonDocument(c).toJson(QJsonDocument::Compact)) });
}

QString Client::updateAdblock() const {
	return change("UpdateAdblock", {});
}

QString Client::setEnabled(bool on) const {
	return change("SetEnabled", { on });
}

void Client::registerAgent() const {
	change("RegisterAgent", {});
}
