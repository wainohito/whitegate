#include "aidialog.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QProcess>
#include <QDialogButtonBox>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSysInfo>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>

#include "words.h"

static QString packageVersion(const QString &package) {
	QProcess p;
	p.start("dpkg-query", { "-W", "-f", "${Version}", package });
	if (!p.waitForFinished(2000) || p.exitCode() != 0) {
		return QString();
	}
	return QString::fromUtf8(p.readAllStandardOutput()).trimmed();
}

/* The system the person sees: the desktop (ZacOS 9 JA, NextSpace-J), on
 * the distribution /etc/os-release names. */
static QString osName() {
	QString base = QSysInfo::prettyProductName();
	QFile f("/etc/os-release");
	if (f.open(QIODevice::ReadOnly)) {
		const QString s = QString::fromUtf8(f.readAll());
		const QRegularExpressionMatch m = QRegularExpression("PRETTY_NAME=\"?([^\"\\n]*)").match(s);
		if (m.hasMatch()) {
			base = m.captured(1);
		}
	}
	QString desktop;
	if (QFile::exists("/usr/bin/zacos9-menubar")) {
		desktop = QString("ZacOS 9 JA %1").arg(packageVersion("zacos9")).trimmed();
	} else if (QFile::exists("/usr/NextSpace")) {
		desktop = "NextSpace-J";
	}
	if (desktop.isEmpty()) {
		return base;
	}
	return japanese() ? QString("%1（%2 ベース）").arg(desktop, base)
		: QString("%1 (based on %2)").arg(desktop, base);
}

QString AiDialog::question(const QJsonObject &r) {
	const QString proto = r.value("proto").toString();
	const int port = r.value("port").toInt();
	const bool in = r.value("dir").toString() == "in";
	QStringList l;
	if (japanese()) {
		l << (r.contains("ask") ? "パソコンで次の通信を許可するか聞かれています。何のための通信か、許可してよいものか、初心者にも分かるように教えてください。"
			: "パソコンで次の通信が記録されました。何のための通信か、許可してよいものか、初心者にも分かるように教えてください。");
		l << "";
		l << "■ プログラム：" + programName(r);
		if (!r.value("exe").toString().isEmpty()) l << "  ・実行ファイル：" + r.value("exe").toString();
		if (!r.value("package").toString().isEmpty()) l << "  ・パッケージ（Debian）：" + r.value("package").toString();
		if (!r.value("unit").toString().isEmpty()) l << "  ・systemd のサービス：" + r.value("unit").toString();
		l << "  ・種類：" + QString(r.value("kind").toString() == "system" ? "OS（システム）のプログラム" : "ユーザーのアプリ");
		l << "■ 向き：" + QString(in ? "外からこのコンピュータへ" : "このコンピュータから外へ");
		l << "■ 相手：" + (r.value("host").toString().isEmpty() ? QString("（ホスト名不明）") : r.value("host").toString());
		l << "  ・IP アドレス：" + r.value("ip").toString() + "（" + placeOf(r) + "）";
		l << QString("■ ポート：%1/%2").arg(port).arg(proto) + (portUse(port, proto).isEmpty() ? QString() : "（" + portUse(port, proto) + "）");
		if (r.contains("ask")) {
			l << "■ 状況：このプログラムがいま通信を始めようとしていて、許可するかどうか確認されています。";
		} else {
			l << QString("■ 回数：%1 回（最初：%2、最後：%3）").arg((qint64)r.value("count").toDouble())
				.arg(when((qint64)r.value("first").toDouble()), when((qint64)r.value("last").toDouble()));
		}
		l << "■ OS：" + osName();
	} else {
		l << (r.contains("ask") ? "My computer is asking whether to allow the connection below. Please explain, for a beginner, what it is for and whether it is safe to allow."
			: "My computer recorded the connection below. Please explain, for a beginner, what it is for and whether it is safe to allow.");
		l << "";
		l << "- Program: " + programName(r);
		if (!r.value("exe").toString().isEmpty()) l << "  - Executable: " + r.value("exe").toString();
		if (!r.value("package").toString().isEmpty()) l << "  - Debian package: " + r.value("package").toString();
		if (!r.value("unit").toString().isEmpty()) l << "  - systemd service: " + r.value("unit").toString();
		l << "  - Kind: " + QString(r.value("kind").toString() == "system" ? "a system program" : "an app the user runs");
		l << "- Direction: " + QString(in ? "from outside to this computer" : "from this computer to outside");
		l << "- Other end: " + (r.value("host").toString().isEmpty() ? QString("(no host name)") : r.value("host").toString());
		l << "  - IP address: " + r.value("ip").toString() + " (" + placeOf(r) + ")";
		l << QString("- Port: %1/%2").arg(port).arg(proto) + (portUse(port, proto).isEmpty() ? QString() : " (" + portUse(port, proto) + ")");
		if (r.contains("ask")) {
			l << "- Situation: the program is trying to connect right now, and I am asked whether to allow it.";
		} else {
			l << QString("- Seen %1 times (first: %2, last: %3)").arg((qint64)r.value("count").toDouble())
				.arg(when((qint64)r.value("first").toDouble()), when((qint64)r.value("last").toDouble()));
		}
		l << "- OS: " + osName();
	}
	return l.join('\n');
}

AiDialog::AiDialog(const QJsonObject &record, QWidget *parent) : QDialog(parent) {
	setWindowTitle(T("Ask an AI"));
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(14, 12, 14, 16);
	auto *warn = new QLabel(T("This text will be sent to the service you choose. Check that it contains nothing you want to keep private."), this);
	warn->setWordWrap(true);
	layout->addWidget(warn);
	m_text = new QPlainTextEdit(question(record), this);
	m_text->setMinimumSize(520, 260);
	layout->addWidget(m_text, 1);
	auto *row = new QHBoxLayout;
	row->addWidget(new QLabel(T("Ask:"), this));
	m_service = new QComboBox(this);
	m_service->addItem("ChatGPT", "https://chatgpt.com/?q=");
	m_service->addItem("Claude", "https://claude.ai/new?q=");
	m_service->addItem("Microsoft Copilot", "https://copilot.microsoft.com/?q=");
	m_service->addItem("Google Gemini", "https://gemini.google.com/app");
	row->addWidget(m_service, 1);
	layout->addLayout(row);
	auto *buttons = new QDialogButtonBox(this);
	buttons->setCenterButtons(true); /* clear of the window's resize corner */
	QPushButton *go = buttons->addButton(T("Open in browser"), QDialogButtonBox::AcceptRole);
	buttons->addButton(T("Cancel"), QDialogButtonBox::RejectRole);
	go->setDefault(true);
	connect(buttons, &QDialogButtonBox::accepted, this, [this] { openInBrowser(); });
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);
}

void AiDialog::openInBrowser() {
	const QString text = m_text->toPlainText();
	QApplication::clipboard()->setText(text);
	QString url = m_service->currentData().toString();
	if (url.endsWith("?q=")) {
		url += QString::fromUtf8(QUrl::toPercentEncoding(text));
	}
	/* The browser directly: through the desktop portal (QT_USE_PORTAL) a
	 * page may silently not open. */
	if (!QProcess::startDetached("xdg-open", { url })) {
		QDesktopServices::openUrl(QUrl(url));
	}
	accept();
}
