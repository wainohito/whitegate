#pragma once

#include <QIcon>
#include <QJsonObject>
#include <QString>

class QTreeWidget;

/* Everything the window says, in the person's language (Japanese or
 * English), and plain names for the technical things it shows. */
QString T(const char *english);
bool japanese();

/* "Web pages (encrypted)" for 443/tcp, and so on; empty if not known. */
QString portUse(int port, const QString &proto);
/* The name to show for a program record or socket. */
QString programName(const QJsonObject &o);
QIcon programIcon(const QJsonObject &o);
/* "Internet", "Local network" or "This computer" for an address. */
QString placeOf(const QJsonObject &o);
/* The other end: its host name, else its address. */
QString peerName(const QJsonObject &o);
/* The rule a program or service goes by, found as whitegated finds it:
 * its own (by the record's app), else its package's ("package:apt", as the
 * rules shipped with the system name them). section: "apps" or "services";
 * found says whether there is one. */
QJsonObject ruleFor(const QJsonObject &rules, const QString &section, const QString &app,
	const QString &package, bool *found = nullptr);
/* Widens the columns whose heading doesn't fit: the widths are set for
 * Japanese headings, and some English ones are longer ("Direction"). */
void fitHeadings(QTreeWidget *tree);
/* "Today 14:03", "Yesterday 09:12", "11/27 08:00". */
QString when(qint64 secs);
