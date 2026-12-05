// Plain names and a word about the macOS programs one meets in the list,
// whose own names say little (mobileactivationd, remoted…). Only what is
// known for sure is written here; for the rest the screens say there is no
// explanation yet and offer "Ask an AI".
import Foundation

public struct ProgramAbout: Sendable {
	public var plain: String    // English
	public var plainJa: String
	public var about: String
	public var aboutJa: String

	public func json() -> [String: Any] {
		["plain": plain, "plain_ja": plainJa, "about": about, "about_ja": aboutJa]
	}
}

public enum Programs {
	/// The program's file name -> what it is.
	static let table: [String: ProgramAbout] = [
		"launchd": .init(
			plain: "Starting programs (launchd)", plainJa: "プログラムの起動役（launchd）",
			about: "Starts and looks after every program of macOS. For some services it opens their port itself and starts the service when a connection comes.",
			aboutJa: "macOS のすべてのプログラムを起動して見守る親です。サービスによっては代わりにポートを開けて待ち、接続が来たときにそのサービスを起動します。"),
		"mDNSResponder": .init(
			plain: "Name lookups and Bonjour", plainJa: "名前の問い合わせと Bonjour",
			about: "Looks up the addresses of sites by name (DNS) for every app, and finds printers, Macs and other devices on the local network (Bonjour, port 5353).",
			aboutJa: "アプリに代わってサイトの名前から IP アドレスを調べ（DNS）、LAN の中のプリンタや Mac などを見つけます（Bonjour、5353 番）。"),
		"netbiosd": .init(
			plain: "Windows file sharing names (NetBIOS)", plainJa: "Windows のファイル共有の名前（NetBIOS）",
			about: "Tells and learns computer names on the local network the way Windows does (ports 137 and 138), for file sharing with Windows.",
			aboutJa: "Windows と同じ方式で、LAN の中のコンピュータの名前を知らせ合います（137・138 番）。Windows とのファイル共有のためです。"),
		"remoted": .init(
			plain: "Link to the T2 chip and devices", plainJa: "T2 チップや機器との連絡役",
			about: "Carries messages between macOS and the T2 chip inside this Mac (Intel Macs), or a connected iPhone or iPad, over a link inside the Mac.",
			aboutJa: "macOS と、この Mac の中の T2 チップ（Intel の Mac）や、つないだ iPhone・iPad との間で、内部の接続を通して連絡を中継します。"),
		"mobileactivationd": .init(
			plain: "Activation", plainJa: "アクティベーション",
			about: "Proves that this Mac is a genuine Apple device and handles Activation Lock. On an Intel Mac it talks to the T2 chip inside, which keeps the device's identity.",
			aboutJa: "この Mac が本物の Apple 製品であることの証明や、アクティベーションロックを扱います。Intel の Mac では、身元の情報を持つ中の T2 チップと内部で通信します。"),
		"findmydeviced": .init(
			plain: "Find My", plainJa: "探す",
			about: "Lets Find My show where this Mac is, and lock or erase it when it is lost.",
			aboutJa: "「探す」で Mac の場所を知らせたり、なくしたときにロック・消去できるようにします。"),
		"biometrickitd": .init(
			plain: "Touch ID", plainJa: "Touch ID",
			about: "Touch ID. The fingerprints stay in the chip that keeps them, which it talks to inside the Mac.",
			aboutJa: "Touch ID（指紋認証）です。指紋の情報は専用のチップの中にあり、Mac の中でそのチップと連絡します。"),
		"corespeechd": .init(
			plain: "Siri listening", plainJa: "Siri の聞き取り",
			about: "Listens for \"Hey Siri\" and handles speech for Siri and dictation.",
			aboutJa: "「Hey Siri」の聞き取りや、Siri・音声入力の音声を扱います。"),
		"assistantd": .init(
			plain: "Siri", plainJa: "Siri",
			about: "Siri: sends what you ask to Apple and brings back the answer.",
			aboutJa: "Siri です。たずねた内容を Apple に送り、答えを受け取ります。"),
		"SubmitDiagInfo": .init(
			plain: "Sending diagnostics", plainJa: "診断情報の送信",
			about: "Sends analytics and diagnostics to Apple. It can be turned off in System Settings ▸ Privacy & Security ▸ Analytics & Improvements.",
			aboutJa: "解析・診断の情報を Apple に送ります。システム設定 ▸ プライバシーとセキュリティ ▸ 解析と改善 で止められます。"),
		"bosUpdateProxy": .init(
			plain: "T2 chip updates", plainJa: "T2 チップの更新",
			about: "Passes software updates to the T2 chip's own system (bridgeOS) inside an Intel Mac.",
			aboutJa: "Intel の Mac の中の T2 チップのシステム（bridgeOS）に、ソフトウェアの更新を渡します。"),
		"airportd": .init(
			plain: "Wi-Fi", plainJa: "Wi-Fi",
			about: "Runs Wi-Fi: finds networks and joins them.",
			aboutJa: "Wi-Fi を動かします。ネットワークを探して接続します。"),
		"wifip2pd": .init(
			plain: "Wi-Fi between devices", plainJa: "機器どうしの Wi-Fi",
			about: "Wi-Fi straight between Apple devices, for AirDrop, AirPlay and the like.",
			aboutJa: "AirDrop や AirPlay などのための、Apple の機器どうしの直接の Wi-Fi です。"),
		"configd": .init(
			plain: "Network settings", plainJa: "ネットワークの設定",
			about: "Keeps the network settings and sets up each network as it comes and goes.",
			aboutJa: "ネットワークの設定を持ち、つながる・切れるのに合わせて設定します。"),
		"trustd": .init(
			plain: "Checking certificates", plainJa: "証明書の確認",
			about: "Checks that the certificates of sites and apps are valid and not revoked, asking Apple or the certificate authority.",
			aboutJa: "Web サイトやアプリの証明書が有効で取り消されていないかを、Apple や認証局に問い合わせて確かめます。"),
		"apsd": .init(
			plain: "Apple notifications (push)", plainJa: "Apple の通知（プッシュ通知）",
			about: "Keeps a connection to Apple open to receive notifications for apps, iMessage and more (port 5223).",
			aboutJa: "アプリや iMessage などの通知を受け取るため、Apple との接続を開いたままにします（5223 番）。"),
		"nsurlsessiond": .init(
			plain: "Downloads in the background", plainJa: "裏でのダウンロード",
			about: "Downloads and uploads on behalf of apps, so they go on when the app is closed.",
			aboutJa: "アプリに代わってダウンロード・アップロードをします。アプリを閉じても続けられるようにするためです。"),
		"syspolicyd": .init(
			plain: "Gatekeeper", plainJa: "Gatekeeper（アプリの安全確認）",
			about: "Checks apps from the Internet before they first open, asking Apple whether they were notarized.",
			aboutJa: "インターネットから入れたアプリを初めて開く前に、Apple の公証を受けているかを問い合わせて確かめます。"),
		"taskgated-helper": .init(
			plain: "Checking app permissions", plainJa: "アプリの権限の確認",
			about: "Helps check the permissions an app is signed with (its provisioning profile), asking Apple when needed.",
			aboutJa: "アプリの署名に含まれる権限（プロビジョニングプロファイル）の確認を手伝い、必要なら Apple に問い合わせます。"),
		"identityservicesd": .init(
			plain: "iMessage and FaceTime accounts", plainJa: "iMessage と FaceTime のアカウント",
			about: "Keeps the accounts and keys of iMessage, FaceTime and other Apple services in step with Apple.",
			aboutJa: "iMessage や FaceTime などのアカウントと鍵を、Apple と同じ状態に保ちます。"),
		"sharingd": .init(
			plain: "AirDrop and Handoff", plainJa: "AirDrop と Handoff",
			about: "AirDrop, Handoff and the other ways of sharing with nearby Apple devices.",
			aboutJa: "AirDrop や Handoff など、近くの Apple の機器と共有する機能です。"),
		"rapportd": .init(
			plain: "Working with nearby devices", plainJa: "近くの機器との連携",
			about: "Lets this Mac work with your other Apple devices nearby (Universal Clipboard, unlocking with Apple Watch and the like).",
			aboutJa: "近くにある自分の Apple の機器と連携します（ユニバーサルクリップボード、Apple Watch でのロック解除など）。"),
		"PowerChime": .init(
			plain: "Power sound", plainJa: "電源の音",
			about: "Plays the sound when the power adapter is plugged in.",
			aboutJa: "電源アダプタをつないだときの音を鳴らします。"),
		"softwareupdated": .init(
			plain: "Software Update", plainJa: "ソフトウェア・アップデート",
			about: "Looks for macOS updates and downloads them.",
			aboutJa: "macOS のアップデートを探してダウンロードします。"),
		"timed": .init(
			plain: "Setting the clock", plainJa: "時刻合わせ",
			about: "Keeps the clock right, asking Apple's time servers.",
			aboutJa: "Apple の時刻サーバーに問い合わせて、時計を合わせます。"),
		"cloudd": .init(
			plain: "iCloud", plainJa: "iCloud",
			about: "Keeps app data in step with iCloud.",
			aboutJa: "アプリのデータを iCloud と同じ状態に保ちます。"),
		"akd": .init(
			plain: "Apple Account sign-in", plainJa: "Apple アカウントのサインイン",
			about: "Signs in to your Apple Account for the system and apps.",
			aboutJa: "システムやアプリのために、Apple アカウントにサインインします。"),
		"bluetoothd": .init(
			plain: "Bluetooth", plainJa: "Bluetooth",
			about: "Runs Bluetooth.",
			aboutJa: "Bluetooth を動かします。"),
		"networkserviceproxy": .init(
			plain: "iCloud Private Relay", plainJa: "iCloud プライベートリレー",
			about: "Sends Safari's and other traffic through iCloud Private Relay, when it is on.",
			aboutJa: "iCloud プライベートリレーがオンのとき、Safari などの通信をそれを通して送ります。"),
		"parsecd": .init(
			plain: "Suggestions in search", plainJa: "検索の候補",
			about: "Asks Apple for suggestions in Spotlight, Safari and Siri as you type.",
			aboutJa: "Spotlight や Safari、Siri で入力した言葉から、候補を Apple に問い合わせます。"),
		"storedownloadd": .init(
			plain: "App Store downloads", plainJa: "App Store のダウンロード",
			about: "Downloads apps and their updates from the App Store.",
			aboutJa: "App Store からアプリやそのアップデートをダウンロードします。"),
		"com.apple.WebKit.Networking": .init(
			plain: "Web page loading", plainJa: "Web ページの読み込み",
			about: "Loads web pages for Safari and the apps that show web pages.",
			aboutJa: "Safari や、Web ページを表示するアプリに代わってページを読み込みます。"),
	]

	/// What a program is, by its path (or, if it is gone, its short name).
	public static func about(exe: String?, name: String) -> ProgramAbout? {
		let file = exe.map { ($0 as NSString).lastPathComponent } ?? name
		return table[file] ?? table[name]
	}

	/// For a program of macOS not in the table.
	public static let unknownSystem = ProgramAbout(
		plain: "", plainJa: "",
		about: "Part of macOS, signed by Apple. There is no explanation of it here yet: Ask an AI to learn more.",
		aboutJa: "macOS の一部です（Apple の署名あり）。ここにはまだ説明がありません。詳しくは「AI に聞く」で。")
}
