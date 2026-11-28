#include "words.h"

#include <QDateTime>
#include <QHash>
#include <QLocale>

bool japanese() {
	static const bool ja = QLocale().name().startsWith("ja");
	return ja;
}

QString T(const char *english) {
	static const QHash<QString, QString> ja = {
		{ "WhiteGate", "WhiteGate" },
		{ "Log mode: WhiteGate is only recording, not blocking anything.",
		  "記録モード：WhiteGate はいま、通信を止めずに記録だけしています。" },
		{ "Please use the computer as usual for a while: open the apps you use, browse the web, and check for software updates once. WhiteGate notes which app talks to where, so you can choose later what to allow.",
		  "しばらくのあいだ、ふだんどおりにコンピュータを使ってください。いつも使うアプリを開き、Web を見て、ソフトウェアの更新も一度行ってください。どのアプリがどこと通信したかを記録するので、あとから許可するものを選べます。" },
		{ "The WhiteGate service isn't running.", "WhiteGate のサービスが動いていません。" },
		{ "Start it with: sudo systemctl start whitegated", "次のコマンドで起動してください：sudo systemctl start whitegated" },
		{ "Apps", "アプリ" },
		{ "System", "OS（システム）" },
		{ "Now", "いまの通信" },
		{ "Open to others", "外からの受け付け" },
		{ "App", "アプリ" },
		{ "Program", "プログラム" },
		{ "Talked to", "通信先" },
		{ "places", "か所" },
		{ "Place", "通信先" },
		{ "Where", "場所" },
		{ "For", "用途" },
		{ "Times", "回数" },
		{ "Last", "最後" },
		{ "Direction", "向き" },
		{ "Out", "外へ" },
		{ "In", "外から" },
		{ "Internet", "インターネット" },
		{ "Local network", "ローカルネットワーク" },
		{ "This computer", "このコンピュータ" },
		{ "Today", "今日" },
		{ "Yesterday", "昨日" },
		{ "Ask an AI what this is…", "これは何？ AI に聞く…" },
		{ "Clear the record…", "記録を消去…" },
		{ "Clear everything WhiteGate has recorded so far?", "これまでの記録をすべて消去しますか？" },
		{ "Clear", "消去" },
		{ "The record couldn't be cleared:", "記録を消去できませんでした：" },
		{ "By app", "アプリごと" },
		{ "By place", "通信先ごと" },
		{ "Connections open right now.", "いま開いている通信です。" },
		{ "Services that wait for connections. Those open to the network can be reached by other computers.",
		  "接続を待ち受けているサービスです。「ネットワークから」のものは、ほかのコンピュータから接続できます。" },
		{ "Service", "サービス" },
		{ "Who can connect", "接続できる相手" },
		{ "Only this computer", "このコンピュータの中だけ" },
		{ "Other computers on the network", "ネットワークのほかの機器から" },
		{ "Port", "ポート" },
		{ "No records yet. Use the computer for a while and they appear here.",
		  "まだ記録がありません。しばらくコンピュータを使うと、ここに表示されます。" },
		{ "Choose an app on the left to see where it talked to.",
		  "左のアプリを選ぶと、通信した相手が表示されます。" },
		{ "Program file", "プログラムのファイル" },
		{ "Package", "パッケージ" },
		{ "Service name", "サービス名" },
		{ "Unknown program", "不明なプログラム" },
		{ "Name lookups (DNS)", "名前の問い合わせ（DNS）" },
		{ "System", "OS（システム）" },
		{ "Closed port", "待ち受けていないポートへの接続" },
		{ "Software updates (apt)", "ソフトウェアの更新（apt）" },
		{ "Ask an AI", "AI に聞く" },
		{ "This text will be sent to the service you choose. Check that it contains nothing you want to keep private.",
		  "次の内容を、選んだサービスに送ります。知られたくない情報が含まれていないか確認してください。" },
		{ "Ask:", "聞く相手：" },
		{ "Open in browser", "ブラウザで開く" },
		{ "Cancel", "キャンセル" },
		{ "The text is also on the clipboard: paste it if the page doesn't show it.",
		  "同じ内容をクリップボードにもコピーしました。ページに入っていなければ貼り付けてください。" },
		{ "Web pages (encrypted)", "Web ページ（暗号化）" },
		{ "Web pages", "Web ページ" },
		{ "Name lookup", "名前の問い合わせ" },
		{ "Setting the clock", "時刻合わせ" },
		{ "Remote login (SSH)", "リモートログイン（SSH）" },
		{ "Mail", "メール" },
		{ "Finding devices nearby", "近くの機器を探す" },
		{ "Getting a network address", "ネットワークの設定を受け取る" },
		{ "Printing", "印刷" },
		{ "File sharing", "ファイル共有" },
		{ "Screen sharing", "画面共有" },
		{ "Fast web (QUIC)", "Web ページ（QUIC）" },
		{ "Refresh", "最新の状態に" },
		{ "Recording since", "記録の開始" },
		{ "Double-click a place for its details.", "通信先をダブルクリックすると詳細を表示します。" },
		{ "Details…", "詳細…" },
		{ "Ask an AI…", "AI に聞く…" },
		{ "Close", "閉じる" },
		{ "From outside to this computer", "外からこのコンピュータへ" },
		{ "From this computer to outside", "このコンピュータから外へ" },
		{ "(no name known)", "（名前は不明）" },
		{ "Address", "アドレス" },
		{ "First", "最初" },
		{ "At the same time", "同時に通信した先" },
		{ "Path", "パス" },
		{ "Log mode: recording only, nothing is blocked. Use the computer as usual for a while.",
		  "記録モード：通信は止めずに記録だけしています。しばらく、ふだんどおりに使ってください。" },
		{ "Open the apps you use and check for software updates once. You can choose later what to allow.",
		  "いつも使うアプリを開き、ソフトウェアの更新も一度行ってください。許可するものはあとから選べます。" },
		{ "Finding devices nearby (Avahi)", "近くの機器を探すサービス（Avahi）" },
		{ "Printing (CUPS)", "印刷サービス（CUPS）" },
		{ "Finding printers (CUPS)", "プリンタを探すサービス（CUPS）" },
		{ "Network settings (NetworkManager)", "ネットワークの設定（NetworkManager）" },
		{ "Network settings", "ネットワークの設定" },
		{ "File sharing (Windows)", "ファイル共有（Windows 向け）" },
		{ "File sharing (Mac)", "ファイル共有（Mac 向け）" },
		{ "Bluetooth", "Bluetooth" },
		{ "Mobile network (ModemManager)", "モバイル通信（ModemManager）" },
		{ "Software updates (PackageKit)", "ソフトウェアの更新（PackageKit）" },
		{ "Automatic updates", "自動更新" },
		{ "Firmware updates", "ファームウェアの更新" },
		{ "Location", "位置情報" },
		{ "Color profiles", "色の設定" },
		{ "Wi-Fi", "Wi-Fi" },
		{ "Closed port", "閉じたポートへの接続" },
	};
	if (japanese()) {
		const auto it = ja.constFind(QString::fromUtf8(english));
		if (it != ja.constEnd()) {
			return it.value();
		}
	}
	return QString::fromUtf8(english);
}

QString portUse(int port, const QString &proto) {
	const bool tcp = proto == "tcp";
	switch (port) {
	case 443: return tcp ? T("Web pages (encrypted)") : T("Fast web (QUIC)");
	case 80: return T("Web pages");
	case 53: return T("Name lookup");
	case 123: return T("Setting the clock");
	case 22: return T("Remote login (SSH)");
	case 25: case 465: case 587: case 993: case 995: case 143: case 110: return T("Mail");
	case 5353: case 1900: case 3702: return T("Finding devices nearby");
	case 67: case 68: case 546: case 547: return T("Getting a network address");
	case 631: case 9100: case 515: return T("Printing");
	case 445: case 139: case 548: case 2049: return T("File sharing");
	case 5900: case 3389: return T("Screen sharing");
	default: return QString();
	}
}

/* Plain names for the services and system programs most computers have. */
static QString plainService(const QString &unit, const QString &package) {
	static const QList<QPair<const char *, const char *>> units = {
		{ "avahi-daemon", "Finding devices nearby (Avahi)" },
		{ "ssh", "Remote login (SSH)" },
		{ "cups", "Printing (CUPS)" },
		{ "cups-browsed", "Finding printers (CUPS)" },
		{ "NetworkManager", "Network settings (NetworkManager)" },
		{ "ifup@", "Network settings" },
		{ "networking", "Network settings" },
		{ "systemd-networkd", "Network settings" },
		{ "systemd-timesyncd", "Setting the clock" },
		{ "chrony", "Setting the clock" },
		{ "ntpsec", "Setting the clock" },
		{ "systemd-resolved", "Name lookups (DNS)" },
		{ "smbd", "File sharing (Windows)" },
		{ "nmbd", "File sharing (Windows)" },
		{ "wsdd2", "File sharing (Windows)" },
		{ "netatalk", "File sharing (Mac)" },
		{ "bluetooth", "Bluetooth" },
		{ "ModemManager", "Mobile network (ModemManager)" },
		{ "packagekit", "Software updates (PackageKit)" },
		{ "apt-daily", "Software updates (apt)" },
		{ "unattended-upgrades", "Automatic updates" },
		{ "fwupd", "Firmware updates" },
		{ "geoclue", "Location" },
		{ "colord", "Color profiles" },
		{ "wpa_supplicant", "Wi-Fi" },
		{ "dhclient", "Network settings" },
	};
	for (const auto &u : units) {
		const QString name = QString::fromUtf8(u.first);
		if (unit == name + ".service" || (name.endsWith('@') && unit.startsWith(name)) ||
				(!unit.isEmpty() && unit.startsWith(name + "@"))) {
			return T(u.second);
		}
	}
	if (package == "apt") {
		return T("Software updates (apt)");
	}
	return QString();
}

QString programName(const QJsonObject &o) {
	const QString app = o.value("app").toString();
	const QString plain = plainService(o.value("unit").toString(), o.value("package").toString());
	if (!plain.isEmpty()) {
		return plain;
	}
	if (app == "(dns)") {
		return T("Name lookups (DNS)");
	}
	if (app == "(unknown)") {
		return T("Unknown program");
	}
	if (app == "(system)") {
		return T("System");
	}
	if (app == "(closed)") {
		return T("Closed port");
	}
	if (app == "package:apt") {
		return T("Software updates (apt)");
	}
	if (japanese() && !o.value("name_ja").toString().isEmpty()) {
		return o.value("name_ja").toString();
	}
	const QString name = o.value("name").toString();
	return name.isEmpty() ? app : name;
}

QIcon programIcon(const QJsonObject &o) {
	const QString icon = o.value("icon").toString();
	if (!icon.isEmpty()) {
		const QIcon i = icon.startsWith('/') ? QIcon(icon) : QIcon::fromTheme(icon);
		if (!i.isNull()) {
			return i;
		}
	}
	const bool system = o.value("kind").toString() == "system";
	return QIcon::fromTheme(system ? "preferences-system" : "application-x-executable");
}

QString placeOf(const QJsonObject &o) {
	if (o.value("lan").toBool()) {
		return T("Local network");
	}
	return T("Internet");
}

QString peerName(const QJsonObject &o) {
	const QString host = o.value("host").toString();
	return host.isEmpty() ? o.value("ip").toString() : host;
}

QString when(qint64 secs) {
	if (secs <= 0) {
		return QString();
	}
	const QDateTime t = QDateTime::fromSecsSinceEpoch(secs);
	const QDate today = QDate::currentDate();
	const QString hm = t.toString("HH:mm");
	if (t.date() == today) {
		return T("Today") + " " + hm;
	}
	if (t.date() == today.addDays(-1)) {
		return T("Yesterday") + " " + hm;
	}
	return t.toString("MM/dd ") + hm;
}
