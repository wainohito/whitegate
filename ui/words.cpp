#include "words.h"

#include <QDateTime>
#include <QFontMetrics>
#include <QHeaderView>
#include <QTreeWidget>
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
		{ "At the same time", "同時通信先" },
		{ "Path", "パス" },
		{ "Not set", "未設定" },
		{ "No network", "通信しない" },
		{ "LAN only", "LAN 内だけ" },
		{ "Allowed", "許可" },
		{ "May talk to:", "通信の許可：" },
		{ "The Internet and the local network", "インターネットと LAN" },
		{ "The local network only", "LAN 内だけ" },
		{ "Nothing (blocked)", "通信しない（ブロック）" },
		{ "Not set yet (asks first)", "未設定（使うときに確認）" },
		{ "Ask before each new place", "新しい通信先のたびに確認する" },
		{ "Blocked", "ブロック" },
		{ "The setting couldn't be changed:", "設定を変更できませんでした：" },
		{ "Who can reach it now", "いま接続できる相手" },
		{ "Accept", "受け付け" },
		{ "Anyone", "誰でも" },
		{ "Ask each time", "そのつど確認" },
		{ "No one", "受け付けない" },
		{ "Mode:", "動作モード：" },
		{ "Log only", "記録だけ" },
		{ "Protect (ask first)", "保護（確認する）" },
		{ "From outside only", "外からだけ止める" },
		{ "Connections from outside are stopped. What this computer sends is only recorded.",
		  "外からの接続は止めています。このコンピュータからの通信は、止めずに記録だけします。" },
		{ "Choose in Open to Others what others may reach.",
		  "外から受け付けるものは「外からの受け付け」で選べます。" },
		{ "Strict", "厳格" },
		{ "Start protecting…", "保護を始める…" },
		{ "Protecting: anything not allowed is asked about before it connects.",
		  "保護中：許可していない通信は、始まる前に確認します。" },
		{ "Change what is allowed in Apps, System and Open to Others.",
		  "許可の設定は「アプリ」「OS（システム）」「外からの受け付け」で変えられます。" },
		{ "Strict: only what is allowed can connect. Nothing is asked.",
		  "厳格モード：許可したもの以外は一切通信させません（確認もしません）。" },
		{ "Allow a new app here before using it.",
		  "新しいアプリを使うときは、先にここで許可してください。" },
		{ "Start protecting with what was recorded?", "記録をもとに保護を始めますか？" },
		{ "The apps and system programs in the record are allowed as they were used. A new app that tries to connect is asked about first. Services others could reach stay as they were used; the rest ask first, and new ones are refused.",
		  "記録にあるアプリと OS のプログラムは、使ったとおりに許可します。記録にない新しいアプリが通信しようとすると、確認のダイアログを出します。外からの受け付けは、使われていたものはそのまま許可し、ほかはそのつど確認、新しく始まったサービスは受け付けません。" },
		{ "Start", "保護を始める" },
		{ "Stop protecting and only record again?", "保護をやめて、記録だけに戻しますか？" },
		{ "Nothing will be blocked until protection is started again.", "保護を始め直すまで、通信は止めません。" },
		{ "Record only", "記録だけに戻す" },
		{ "Blocked connections", "ブロック" },
		{ "Connections WhiteGate refused. Allow one if it should work.",
		  "WhiteGate が止めた通信です。必要なものは「許可する…」で通せるようになります。" },
		{ "Allow…", "許可する…" },
		{ "Allow it?", "許可しますか？" },
		{ "Rules", "許可リスト" },
		{ "What is allowed and what is refused. Remove a line to decide again.",
		  "許可しているもの・止めているものの一覧です。行を削除すると、次に使うときに改めて確認します。" },
		{ "Remove", "削除" },
		{ "Internet and LAN", "インターネットと LAN" },
		{ "Refused (no network)", "通信しない（ブロック）" },
		{ "Places allowed", "許可した通信先" },
		{ "Places refused", "拒否した通信先" },
		{ "Accepted from anyone", "外から：誰でも" },
		{ "Accepted from the local network", "外から：LAN 内だけ" },
		{ "Asked each time", "外から：そのつど確認" },
		{ "Accepted from no one", "外から：受け付けない" },
		{ "Connection check", "通信の確認" },
		{ "wants to connect to", "が次の相手に接続しようとしています" },
		{ "Someone outside wants to connect to", "外部から次のサービスへの接続要求があります" },
		{ "Allow", "許可する" },
		{ "Only this time", "今回だけ" },
		{ "Only for an hour", "1 時間だけ" },
		{ "Refuse", "拒否する" },
		{ "What is this? Ask an AI…", "これは何？ AI に聞く…" },
		{ "Refused automatically in %1 s.", "%1 秒後に自動的に拒否します。" },
		{ "This app has not been allowed yet.", "このアプリはまだ許可されていません。" },
		{ "This place is new for this app.", "このアプリにとって新しい通信先です。" },
		{ "From", "相手" },
		{ "Name not known", "名前不明" },
		{ "Off", "オフ" },
		{ "WhiteGate is off: nothing is checked or recorded.", "WhiteGate はオフです。通信の確認も記録もしていません。" },
		{ "Choose a mode to turn it on again.", "動作モードを選ぶと、またオンになります。" },
		{ "Paused until %1: nothing is stopped meanwhile.", "%1 まで一時停止中：その間は通信を止めません。" },
		{ "Protection starts again by itself (or: sudo whitegatectl resume).", "時間になると自動で保護に戻ります（すぐ戻すには sudo whitegatectl resume）。" },
		{ "Turn WhiteGate off?", "WhiteGate をオフにしますか？" },
		{ "Every program can then connect anywhere, and nothing is recorded.", "オフにすると、どのプログラムもどこへでも通信できるようになり、記録もされません。" },
		{ "Turn off", "オフにする" },
		{ "Ads and trackers", "広告・追跡" },
		{ "Block connections to ad and tracker sites", "広告・追跡サイトへの接続をブロックする" },
		{ "Uses public filter lists. Sites on the chosen lists are refused without asking, from every app. Pages load faster and fewer questions are asked; once in a while a page may not work, then let that site through in Sites blocked.",
		  "公開されているフィルタリストを使います。選んだリストに載っているサイトへの接続は、どのアプリからでも確認なしで拒否します。ページが速くなり、確認のダイアログも減ります。まれにページが正しく動かなくなることがあり、そのときは「ブロックしたサイト」でそのサイトを「ブロックしない」にしてください。" },
		{ "Filter lists", "フィルタリスト" },
		{ "List", "リスト" },
		{ "Contents", "内容" },
		{ "Sites", "サイト数" },
		{ "Updated", "更新" },
		{ "Add a list…", "リストを追加…" },
		{ "Update now", "今すぐ更新" },
		{ "Updating…", "更新中…" },
		{ "Sites blocked", "ブロックしたサイト" },
		{ "Site", "サイト" },
		{ "Times", "回数" },
		{ "Apps", "アプリ" },
		{ "Reset the numbers", "数字をリセット" },
		{ "Reset the numbers of blocked sites?", "ブロックしたサイトの数字をリセットしますか？" },
		{ "Reset", "リセット" },
		{ "Don't block this site", "このサイトはブロックしない" },
		{ "Block it again", "ブロックに戻す" },
		{ "Not blocked (you let it through)", "ブロックしない（あなたが許可）" },
		{ "Unknown program", "不明なプログラム" },
		{ "Blocked so far: %1 times, %2 sites", "これまでのブロック：%1 回、%2 サイト" },
		{ "Nothing is blocked in log mode: it starts when protection starts.",
		  "記録だけのモードではブロックしません。保護を始めると有効になります。" },
		{ "Not yet", "未取得" },
		{ "Couldn't fetch:", "取得できませんでした：" },
		{ "Address:", "アドレス：" },
		{ "Name:", "名前：" },
		{ "The web address of a filter list in AdGuard/uBlock form (||example.com^), hosts form, or one site per line.",
		  "フィルタリストの URL を入力してください。AdGuard／uBlock 形式（||example.com^）、hosts 形式、1 行に 1 サイトの形式が使えます。" },
		{ "AdGuard DNS filter", "AdGuard DNS フィルタ" },
		{ "AdGuard Japanese filter", "AdGuard 日本語フィルタ" },
		{ "Peter Lowe's list", "Peter Lowe のリスト" },
		{ "StevenBlack hosts (ads and malware)", "StevenBlack hosts（広告・マルウェア）" },
		{ "Ads and trackers. Made for blocking by name; few mistakes. Recommended.", "広告・追跡。この使い方向けに作られていて誤ブロックが少ない。おすすめ。" },
		{ "Ads, trackers and scams. Larger; may sometimes block a site you need.", "広告・追跡・詐欺サイト。大きめで、まれに必要なサイトも止めることがある。" },
		{ "Japanese ad servers (few: most of this list hides parts of pages).", "日本の広告サーバ（少数。このリストの大半はページの一部を隠すルールのため使えない）。" },
		{ "Ads and trackers. Small and long-standing.", "広告・追跡。小さく、昔からあるリスト。" },
		{ "Ads and malware sites. Large.", "広告・マルウェアサイト。大きめ。" },
		{ "Added by you.", "あなたが追加したリスト。" },
		{ "And %1 other places, answered together:", "ほかに %1 か所（まとめて答えます）：" },
		{ "The answer also applies to the rest of %1.", "答えは %1 全体（同じドメイン）に適用します。" },
		{ "Server name", "サーバ名" },
		{ "Looking up…", "調べています…" },
		{ "None", "なし" },
		{ "IP address", "IP アドレス" },
		{ "a place whose name isn't known", "名前の分からない相手" },
		{ "Only an administrator can answer.", "管理者だけが答えられます。" },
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
		{ "The program had already given up this connection when WhiteGate looked, so it can't be told which program it was. If an app doesn't work, try again: WhiteGate then asks about it by name.",
		  "WhiteGate が調べたときには、プログラムがこの接続をもうやめていたため、どのプログラムか分かりません。アプリが動かないときは、もう一度試してください。そのときはプログラムの名前でたずねます。" },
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

QJsonObject ruleFor(const QJsonObject &rules, const QString &section, const QString &app,
		const QString &package, bool *found) {
	const QJsonObject all = rules.value(section).toObject();
	QString key = app;
	if (!all.contains(key) && !package.isEmpty()) {
		key = "package:" + package;
	}
	if (found) {
		*found = all.contains(key);
	}
	return all.value(key).toObject();
}

void fitHeadings(QTreeWidget *tree) {
	const QFontMetrics fm(tree->header()->font());
	QTreeWidgetItem *h = tree->headerItem();
	for (int c = 0; c < tree->columnCount() - 1; c++) {
		/* Room for the text, the margins and a sort arrow. */
		const int need = fm.horizontalAdvance(h->text(c)) + 24;
		if (tree->columnWidth(c) < need) {
			tree->setColumnWidth(c, need);
		}
	}
}
