# WhiteGate Lite（macOS 軽量版）の要件

2026-12-05 作成。名前は **WhiteGate Lite**（アプリは「WhiteGate Lite.app」、デーモンは whitegated、
CLI は whitegatectl のまま）。Network Extension を使わず、Apple の有料の開発者登録（年 99 ドル）なしで作る macOS 版。
方針の経緯は [design.md](design.md) の「macOS 版で決まったこと」。

## 目的と範囲

有料の開発者登録なしで、自分の Mac で WhiteGate の「見える化」と「外からの受け付けの管理」を実現する。

| 機能 | 軽量版 | 備考 |
|---|---|---|
| アプリと通信先の一覧（ログモード） | ○ | 中心の機能 |
| いまの通信 | ○ | |
| ホスト名での表示 | ○ | DNS の応答を読む（Linux 版と同じ考え方） |
| OS の通信をアプリと分けて表示 | ○ | Apple の署名で見分ける |
| 新しいアプリが通信を始めたら通知 | ○ | 止めはせず、知らせるだけ |
| 外からの受け付けの一覧と設定 | ○ | 誰でも／LAN 内だけ／受け付けない、時間限定の許可 |
| 外からの接続の「そのつど確認」 | × | ダイアログで尋ねる仕組みがない |
| 広告・追跡のブロック | △ | アプリ単位ではなく Mac 全体。後の段階で |
| AI に聞く | ○ | Linux 版と同じ |
| アプリごとに外への通信を止める・確認ダイアログ | × | Network Extension が必須。将来の版で |

## 構成

```
WhiteGate Lite.app（SwiftUI、ログインしたユーザーの権限で動く）
  ├ メイン画面：アプリ / OS / いまの通信 / 外からの受け付け / AI に聞く
  └ メニューバー（MenuBarExtra）と通知
        │ Unix ソケット + JSON（メソッド名は D-Bus API と同じ：GetLog, GetListeners, SetServiceRule…）
whitegated（Swift、root、/Library/LaunchDaemons で起動）
  ├ 通信の収集：NetworkStatistics（非公開）で新しい通信ごとに通知を受ける
  ├ 名前の解決：libpcap で DNS の応答（53 番）を読み、IP→ホスト名を TTL つきで保存
  ├ アプリの特定：pid → 実行ファイル → .app → 名前・アイコン・コード署名（Team ID、Apple 製か）
  ├ 外からの受け付け：待ち受けの一覧（libproc）、標準ファイアウォールと pf での制御
  └ 保存：/Library/Application Support/WhiteGate/（log.json、rules.json は Linux 版と同じ形）
whitegatectl（Swift の CLI、同じソケットにつなぐ）
```

- XPC ではなく Unix ソケットにする。ad-hoc 署名では、つないできたアプリを署名で確かめられないため。
  代わりに相手の uid を `getpeereid` で確かめ、設定の変更は管理者だけに許す（Linux 版と同じ考え方）。
- 通信の収集の部分は、あとで Network Extension 版（`NEFilterDataProvider`）に差し替えられるよう分けておく。

## 技術的な要件と制約

### 通信の収集

- 非公開の NetworkStatistics フレームワーク（`nettop` やアクティビティモニタと同じ仕組み）を
  dlopen で使い、新しい通信（source）ごとに通知を受ける。すべてのプロセスを見るため、whitegated（root）が行う。
  試作で、短い通信も取りこぼさないことを確かめた（下の「試作の結果」）。
- 通信先は、通信ができた直後の説明ではまだ空（`[::]:0`）のことがあるので、説明の更新を待って記録する。
- 制約：Apple が公開していない仕組みなので、macOS の更新で変わるおそれがある。動かないときは
  libproc を数秒ごとに読む方式に切り替える（短い通信は取りこぼす）。Mac App Store では使えない。
- 待ち受けの一覧と、pid から実行ファイルをたどるのは libproc（`proc_pidpath`、`PROC_PIDFDSOCKETINFO`）。
  すぐに終わったプロセスは実行ファイルをたどれず、名前だけになることがある。
- T2 チップとの内部の通信（`fe80::aede:48ff:…` どうし）は一覧から外す。
- 補助ヘルパー（`… Helper`）や XPC サービスは、親の .app にまとめて表示する。

### ホスト名

次の順で名前を付ける（2026-12-05 に決定、試作の結果は下の「名前」）。

1. DNS の応答を libpcap で読む（root）。問い合わせた名前（CNAME の先ではなく）を使う。
2. TLS の ClientHello のサイト名（SNI）。デーモンの起動前からの接続や、DNS を読めなかったときの補い。
3. 名前の分かっている相手：このネットワークの DNS サーバー、公開 DNS（Google、Cloudflare、Quad9、
   OpenDNS、AdGuard。443・853 番なら「暗号化 DNS」）、Apple のプライバシー中継（行き先は隠されている）。
4. どれでも分からないときだけ逆引き（PTR）。CDN の名前になりやすいので「（逆引き）」と添え、
   記録は IP ごとのままにする。
5. QUIC の最初のパケット（Initial）からサイト名（v1・v2。2 つのパケットに分かれた ClientHello もつなぐ）。
   2026-12-05：入れ替え後のインターネットへの記録 97 件すべてに名前（DNS 63、QUIC 27、TLS 7）。

- 名前はメモリにだけ置く（最大 5 万件）。記録には `host`、`host_from`（dns・sni・ptr）、`known` を入れる。
- 読むのは、動いていて link-local 以外のアドレスを持つインターフェース（仮想マシン用は除く）。10 秒ごとに見直す。
- 制約：アプリやブラウザが自分で暗号化 DNS を使うと名前は分からない（Linux 版と同じ）。

### 外からの受け付け

- アプリ単位の「受け付ける／受け付けない」：標準ファイアウォールを
  `/usr/libexec/ApplicationFirewall/socketfilterfw`（`--add`、`--blockapp`、`--unblockapp`）で操作する。
- 「LAN 内だけ」と「1 時間だけ」：pf のアンカー `com.apple/150.WhiteGate` にポート単位の規則を入れる。
  標準の pf.conf の `anchor "com.apple/*"` に乗るので、システムのファイルは書き換えない。
  名前の 150 は、標準ファイアウォール（`250.ApplicationFirewall`）より先に評価されるため。規則には `quick` を付ける。
  時間限定は whitegated がタイマーで規則を戻す。
- pf は `pfctl -E` で参照を取って有効にし、正常に止めるときに `pfctl -X` で返す（ほかの仕組みとぶつからない）。
  再起動で pf は無効に戻り、アンカーも消えるので、whitegated は起動時に有効にし直して規則を入れ直す。
  念のため、規則が残っているかを定期的（1 分ごとなど）に確かめ、消えていれば入れ直す。
- 新しく現れた待ち受けは「受け付けない」から始める（Linux 版と同じ）。
- 待ち受けの一覧から外すもの：T2 チップとの内部の接続（remoted など）、UDP の一時ポート（49152 番以上。
  アプリの通信の自分側で、サービスではない）、同じソケットの重複。
- L3 で：launchd が代わりに待ち受けて、接続が来たらサービスを起動するもの（137、138 番の netbiosd、
  8021 番など）は、launchd ではなくそのサービス（launchd のジョブ）の名前で出す。
- 未確認：macOS のアップデートのあとに pf の規則が残るか（上の定期的な確認で補う）。
- 2026-12-05 の実装（L3）：
  - 規則はポートではなくプログラムごと（rules.json）。AirPlay や rapportd はポートが変わるため。
    同じポートを複数のプログラムが使うときは、より開いた設定にする。
  - 管理は最初はオフ。オンにした時点の待ち受けは「LAN 内だけ」、後から現れたものは「受け付けない」と通知。
  - pf の規則：LAN の各ネットワーク（つながっている全インターフェースのもの、fe80::/10、169.254/16）から
    `pass quick … keep state`、その後に `block drop quick`。TCP は `flags S/SA` で新しい接続だけ。
    lo0 と T2 チップのインターフェースには規則を付けない。DHCP の 68・546 番は常に通す。
    アンカーの中のテーブル（`from ! <wg_lan>`）では LAN からも通らなかったため、テーブルは使わない。
  - 確認：同じ LAN の機器（192.168.0.31）から、受け付けないときはつながらず、LAN 内だけでつながった
    （pf の数で「LAN から通す」の規則に当たったことを確かめた）。
  - 仮想マシン（UTM の共有ネットワーク、bridge100 の 192.168.69.0/24）からも、受け付けないときは bridge100 の
    「止める」規則に当たってつながらず、LAN 内だけで「LAN から通す」規則に当たってつながった（2026-12-06）。
  - 仮想マシンを起動すると macOS が bootpd（67）と dhcp6d（547）を動かす。これが「受け付けない」になると
    仮想マシンがアドレスを取れないので、DHCP のサーバー側の 67・547 番も常に通す。
  - 標準ファイアウォール（socketfilterfw）のアプリごとの許可は使わず、オン・オフの表示だけ。

### 通信量の記録（2026-12-08、Olaireky のため）

Olaireky（アプリ別の通信量を記録して見せるツール）の macOS 版は、
whitegated を収集部として使い、インストーラーに同梱する。WhiteGate Lite の画面でも、あとで量を出せる。

- NetworkStatistics の送受信バイト数（rxBytes、txBytes）を、通信ごとに前回との差で数える。
  数えるのは TCP・UDP の中身（TLS や HTTP の分は入り、IP や TCP のヘッダは入らない）。
  通信が終わる直前に最後のバイト数が届くので、短い通信も取りこぼさない（2026-12-08 に確かめた：
  ローカルの 5 MB の取得で rx=5000204）。続いている通信は 10 秒ごとの問い合わせで数える。
- 起動から 5 秒の間に見つかった通信（whitegated より前からあるもの）は、それまでの量を数えない。
  前の whitegated がすでに数えているかもしれないため。
- 数えた量は分ごとにためて、1 分ごとに `traffic.sqlite`（SQLite、WAL、root だけが読める）へまとめて書く。
  通信先の名前は書くときに決める（TLS のサイト名は通信ができた少し後に届くため）。
- 表（`Sources/WGCore/Traffic.swift`）：`apps`（プログラムと、それを動かしたユーザー）、
  `minutes`・`hours`・`days`（同じ列：時刻、プログラム、プロトコル、向き、相手、ポート、受信、送信、通信の数）、
  `usage`（whitegated 自身の CPU とメモリ、1 分ごと）。
  相手は、分かれば名前（DNS・TLS・QUIC）、名前はないが何か分かっている相手（Apple のプライバシー中継など）は `(apple-relay)` のように 1 つにまとめ、それ以外は IP。逆引きの名前は添えるだけで、まとめる単位にはしない。
- 残す期間：分ごとは 2 日、時間ごとは 90 日、日ごとは 2 年。古いものは 1 時間ごとに消す。`ClearLog` で一緒に消える。
- API：`GetTraffic({since, until?, by: app|remote, where?, top?})` と
  `GetTrafficSeries({since, until?, step?, by: app|remote|total, app?, where?})`。since が負なら「今からその秒数前」。
  管理者でない人には、ほかの記録と同じく自分のプログラムの分だけを返す。
  `GetStatus` に `api: 2`、`features: ["traffic"]`、`usage`（CPU とメモリ）を足した。使う側はこれで対応を確かめる。
- `whitegatectl traffic [1h|24h|7d|30d] [apps|hosts] [--all]`。
- 試した結果（2026-12-08、macOS 15.8.2、Intel）：
  - root なし：CPU 0.1%、メモリ 3.8 MB（通信 13 本のとき）。
  - root（LaunchDaemon）：curl で 5 つのサイトに通信すると、5 つとも名前（DNS）で記録された。量は curl が受け取った
    量に TLS などの分を足したものになった（www.apple.com：本文 253 KB、記録 259 KB）。
  - 負荷：ふだんは CPU 0.3〜0.4%、メモリ 10〜13 MB（通信 65 本前後のとき）。6 秒で短い通信を 300 本
    （ループバック、計 1.5 GB）流した 1 分は CPU 2.2%。量は 1.5 GB とぴったり合った。

### OS の通信

- `/System`、`/usr` 以下、Apple の署名（platform binary）のものを「OS」としてまとめる。

### 通知

- 新しいアプリ・新しい待ち受けを通知センターで知らせる。
- 要検証：ad-hoc 署名のアプリで通知の許可が正しく出るか。

### 見せ方：隠さず、分けて説明する（2026-12-05）

lsof -i と見比べて「載っていないものがある」と不安にならないよう、何も一覧から外さず、
何なのかを言葉で添える。

- 相手の場所を 4 つに分ける：インターネット／LAN／この Mac の中（ループバック）／
  Mac の内部の部品（T2 チップとの内部の接続、`fe80::aede:48ff:…`）。
- 待ち受けは、届く範囲（ほかのコンピュータから／この Mac の中だけ／内部の T2 チップだけ）と、
  役割（サービス／アプリの UDP の通信の自分側の口：49152 番以上）を示す。
- すべてのソケット（lsof -i と同じ範囲）も見られるようにする。ポートのない UDP（lsof の `*:*`）は
  「ポートなし（設定の問い合わせ用か、まだ使っていない）」と書く。

### macOS のプログラムの説明と「AI に聞く」の答えの保存（2026-12-05）

macOS のプログラムの名前（mobileactivationd、remoted…）からは何なのか分からないので、
分かりやすい呼び名と一言の説明を付ける。

- 組み込みの説明（`Sources/WGCore/Programs.swift`）：確かなものだけを書く。
  分からないもの（corekdld、lskdd、replicatord など）には書かない。推測で間違えないため。
- 説明のない Apple のプログラムは「macOS の一部（Apple の署名あり）。まだ説明がありません」とし、
  「AI に聞く」へ案内する。
- 「AI に聞く」の質問の最後に「名前：…／説明：…」の形でまとめるよう頼み、その答えを貼り付けると
  WhiteGate が覚える（`notes.json`）。次からはそのプログラムの説明として出す。
  覚えた説明には、どの AI の答えか・いつ保存したかを添え、「WhiteGate では確かめていない」と示す。
- 覚えさせる・消すのは管理者だけ（ほかの変更と同じ）。
- 将来：よく聞かれるものの答えを確かめて、組み込みの説明に加える。

## 開発環境

- Xcode（無料。Apple ID の有料登録は不要）。
- 対応は macOS 14 以降。Universal Binary。
- 署名は ad-hoc（`codesign -s -`）。
- OS に依存しない部分（ルールの判定、DNS の解析、サイトのまとめ方）は Swift Package にしてテストを書く。

## 配布（GitHub、無料）

- 本命：ソースからビルドしてインストールするスクリプト（`make install`）。
  自分でビルドしたものには Gatekeeper の警告が出ない。
- ほかの人向け：GitHub Releases に ad-hoc 署名の `.pkg`（アプリ、whitegated、LaunchDaemon の設定）。
  初回は「開発元を確認できない」と出るので、システム設定 ▸ プライバシーとセキュリティ ▸
  「このまま開く」が要る（macOS 15 から Control キーを押しながらのクリックでは開けない）。
  README に手順を画像つきで書く。
- Homebrew の公式 cask は使えない（公証していないアプリは受け付けられなくなる流れ）。
- アンインストールのスクリプトを付ける：pf のアンカー、標準ファイアウォールの設定、LaunchDaemon を元に戻す。
- 0.3.0 から（2026-12-08、Olaireky と whitegated を共有するため）：
  - `.pkg` の中を 2 つのパッケージに分けた。`org.whitegate.whitegated.pkg`（whitegated、whitegatectl、LaunchDaemon の設定、
    uninstall、version.plist）と `org.whitegate.WhiteGateLite.pkg`（アプリだけ）。`make daemon-pkg` で前者だけを作れ、
    Olaireky のインストーラーはそれを同梱する。
  - whitegated を入れるのは、入っているものが古いとき（`/usr/local/libexec/whitegate/version.plist` の版で比べる。
    無ければ 0.3.0 より前とみなす）か、入っていないときだけ（`pkg/whitegated-choice.js`、両方のインストーラーで共通）。
    `make install` も version.plist を書く。
  - `uninstall` は既定で WhiteGate Lite を、`--app olaireky` で Olaireky を、`--all` で両方を取り除く。
    whitegated（と記録）は、どちらのアプリも無くなったときだけ取り除く。
  - 確かめたこと（2026-12-08）：0.2.x の whitegated が入った Mac に Olaireky の `.pkg` を入れると 0.3.0 に入れ替わる。
    `uninstall --app olaireky` は WhiteGate Lite があるので whitegated を残す。もう一度入れると、同じ版の whitegated は
    入れ直さない（ファイルの更新時刻が変わらない）。

## 段階

| 段階 | 内容 |
|---|---|
| L1 | whitegated の骨組み、通信の収集、アプリの特定、log.json、画面の「アプリ」「OS」「いまの通信」（済み） |
| L2 | DNS・TLS・QUIC からホスト名、メニューバー、新しいアプリの通知、AI に聞く、設定画面（済み） |
| L3 | 外からの受け付け（一覧、pf で誰でも・LAN 内だけ・受け付けない・時間限定、launchd のジョブの名前）、whitegatectl（済み） |
| L4 | `.pkg` とアンインストール、README、GitHub Actions でのビルド（済み。ダウンロードした `.pkg` の Gatekeeper は最初のリリースで確かめる） |
| 後で | 広告・追跡のブロック（hosts か、ローカルの DNS 転送）、Network Extension 版への移行 |

## 先に確かめること（L1 の最初に小さく試す）

1. ~~libproc で root やほかのユーザーのプロセスまで通信先を取れるか。1 秒ごとでどれだけ取りこぼすか。~~
   済み（2026-12-05）：NetworkStatistics を使う。下の「試作の結果」。
2. ~~pf のアンカー `com.apple/whitegate` が再起動やアップデートのあとも残るか。~~
   済み（2026-12-05）：動いている間は残る。再起動では消えるので起動時に入れ直す。下の「試作の結果」。
3. ~~ad-hoc 署名の .app と LaunchDaemon が Gatekeeper の下で問題なく動くか。~~
   済み（2026-12-05）：ここでビルドして ad-hoc 署名した whitegated が LaunchDaemon として動き、
   root のプロセス（mDNSResponder、apsd、syspolicyd など）の通信も記録できた。
   ダウンロードした `.pkg` での確認は L4 で。
4. 済み（下の「名前」）。L2 の最初に：mDNSResponder が 443 番につないでいた。macOS が DNS を暗号化して問い合わせている
   （DNS over HTTPS、プライベートリレーなど）と、DNS の応答を読んでもホスト名が分からない。
   どの問い合わせが平文で流れているかを確かめ、足りなければほかの方法（mDNSResponder のログ、
   TLS の SNI など）を考える。

## 試作の結果（2026-12-05、macOS 15.8.2、Intel）

試作は `macos/spikes/`（`sockets/`：libproc、`nstat/`：NetworkStatistics、`run-as-root.sh`）。
`curl` で 20 回ずつ短い通信をして、何回を捉えたかを数えた。

| 方式 | ループバック（数ミリ秒） | apple.com の HTTPS（0.1〜0.2 秒） | 見える範囲 |
|---|---|---|---|
| libproc、1 秒ごと | 0/20 | 1/20 | root なし：自分のプロセスだけ（669 中 284 は読めない）。root：すべて |
| libproc、0.2 秒ごと | 0/20 | 18/20 | 同上。1 回の走査は 3〜4 ms、CPU は 1 コアの約 1.6% |
| `nettop -L`、1 秒ごと | 0/20 | 7/20 | root なしでもすべて（Apple 専用の権限によるものと思われる） |
| NetworkStatistics | 20/20 | 20/20 | root なし：自分のプロセスだけ。root：すべて（mDNSResponder、airportd、launchd なども） |

- 結論：whitegated（root）は NetworkStatistics で通信を集める。libproc は待ち受けの一覧と、
  pid から実行ファイルをたどるのに使う。
- DNS の問い合わせ（mDNSResponder の UDP）は通信先が空のまま見えるので、ホスト名には予定どおり
  libpcap で DNS の応答を読む必要がある。
- まだ測っていないこと：通信の多いとき（ブラウザで重いページを開いたとき）の NetworkStatistics の負荷。

### 名前（`macos/spikes/names/`、確かめること 4）

- この Mac の DNS はルーターへの平文の問い合わせで、システム全体の暗号化 DNS は使っていなかった。
- 90 秒、Safari などで Web を見ながら読んだ：DNS の応答 359 件、TLS のサイト名 98 件。
  同じ時間のインターネットへの記録 62 件のうち 49 件（79%）に DNS で名前が付いた。
- 付かなかった 13 件：試作の開始前に問い合わせ済み（Safari の GitHub、Apple の 2403:300::/32 など）、
  アプリ自身の暗号化 DNS（balenaEtcher → Google Public DNS の 443/udp）、Apple のプライバシー中継
  （mDNSResponder・Safari → `*.akaquill.net`。前に見えた mDNSResponder の 443 番はこれ）、
  DNS サーバーそのもの、QUIC。デーモンは起動からずっと読むので、最初のものはほぼなくなる。
- 逆引きは弱い：`*.akamaitechnologies.com`、`*.1e100.net` など配信業者の名前か、名前なし（Apple の 17.0.0.0/8）。

### pf の規則（`macos/spikes/pf/pf-spike.sh`）

ポート 18766 に「LAN 内だけ」の規則を `com.apple/150.WhiteGate` に入れて試した。

| 確かめたこと | 結果 |
|---|---|
| 規則なしで 127.0.0.1 から | つながる |
| 規則ありで 127.0.0.1 から（LAN の外の代わり） | つながらない（止まる） |
| 規則ありで この Mac の LAN の IP（192.168.0.51）から | つながる（通る） |
| `pfctl -f /etc/pf.conf`（起動時と同じ読み直し）のあと | 規則は残り、効いている |
| 標準ファイアウォールのオン・オフのあと | 規則は残り、効いている |
| スリープと復帰のあと | 規則は残り、pf も有効のまま |
| 再起動のあと | 規則は消え、pf は無効に戻る（見込みどおり） |

- `pfctl -E` で取った参照は、取ったプロセスが終わっても `pfctl -X` まで残る。
- Apple の `pfd`（必要なときに起動する）も参照を取って pf を有効にすることがある。
- 外のマシンからの接続では試していない（L3 で、仮想マシンのネットワーク bridge100/101 などから試す）。
