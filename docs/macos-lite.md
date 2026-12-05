# WhiteGate for macOS 軽量版の要件

2026-12-05 作成。Network Extension を使わず、Apple の有料の開発者登録（年 99 ドル）なしで作る macOS 版。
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
WhiteGate.app（SwiftUI、ログインしたユーザーの権限で動く）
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

- DNS の応答を libpcap で読む（root）。
- 制約：ブラウザが DNS over HTTPS を使うと名前が分からない（Linux 版と同じ）。そのときは IP で表示する。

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
- 未確認：macOS のアップデートのあとに pf の規則が残るか（上の定期的な確認で補う）。

### OS の通信

- `/System`、`/usr` 以下、Apple の署名（platform binary）のものを「OS」としてまとめる。

### 通知

- 新しいアプリ・新しい待ち受けを通知センターで知らせる。
- 要検証：ad-hoc 署名のアプリで通知の許可が正しく出るか。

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

## 段階

| 段階 | 内容 |
|---|---|
| L1 | whitegated の骨組み、通信の収集、アプリの特定、log.json、画面の「アプリ」「OS」「いまの通信」 |
| L2 | DNS からホスト名、メニューバー、新しいアプリの通知、AI に聞く |
| L3 | 外からの受け付け（一覧、標準ファイアウォール、pf で LAN 内だけ・時間限定）、whitegatectl |
| L4 | `.pkg` とアンインストール、README、GitHub Actions でのビルド |
| 後で | 広告・追跡のブロック（hosts か、ローカルの DNS 転送）、Network Extension 版への移行 |

## 先に確かめること（L1 の最初に小さく試す）

1. ~~libproc で root やほかのユーザーのプロセスまで通信先を取れるか。1 秒ごとでどれだけ取りこぼすか。~~
   済み（2026-12-05）：NetworkStatistics を使う。下の「試作の結果」。
2. ~~pf のアンカー `com.apple/whitegate` が再起動やアップデートのあとも残るか。~~
   済み（2026-12-05）：動いている間は残る。再起動では消えるので起動時に入れ直す。下の「試作の結果」。
3. ad-hoc 署名の .app と LaunchDaemon が Gatekeeper の下で問題なく動くか。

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
