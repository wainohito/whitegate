# WhiteGate Lite（WhiteGate for macOS）

日本語 | English below

macOS 版の WhiteGate の軽量版 **WhiteGate Lite** です。Network Extension を使わずに、次のことをします。

- どのプログラムが、どこ（インターネット、LAN、仮想マシン、この Mac の中）と通信したかを記録して見せる。
  相手は IP アドレスではなく、できるだけ名前（DNS、TLS・QUIC のサイト名）で出します。
- ほかのコンピュータからの接続を待っているサービスを一覧にし、サービスごとに
  「誰でも・LAN 内だけ・受け付けない・1 時間だけ誰でも」を決める（最初は何も止めません）。
- 新しいアプリがはじめて通信したとき、新しいサービスが待ち受けを始めたときに知らせる。
- 分からないプログラムを AI に聞き、その答えを覚えておく。

![WhiteGate Lite の「アプリ」のタブ](../docs/images/macos-apps.png)

![「外からの受け付け」のタブ](../docs/images/macos-services.png)

外への通信を止める機能（ホワイトリスト）はありません。それは Network Extension を使う版で扱う予定です。
要件は [docs/macos-lite.md](../docs/macos-lite.md) を見てください。

## 入れる

macOS 14 以降。Intel と Apple シリコンのどちらでも動きます。

1. [リリース](https://github.com/wainohito/whitegate/releases)から `WhiteGate-Lite-版.pkg` をダウンロードします。
2. ダブルクリックします。Apple の開発者の署名がないので、最初は「開けません」と出ます。
   **システム設定 → プライバシーとセキュリティ** の下のほうにある「このまま開く」を押して、もう一度開いてください。
   ターミナルからなら `sudo installer -pkg WhiteGate-Lite-版.pkg -target /` でも入れられます。
3. インストールが終わると、記録をするサービス（whitegated）が動き始めます。Mac を再起動しても動きます。
   「アプリケーション」の **WhiteGate Lite** を開くと、画面が出ます。

入るもの：

| 場所 | 何か |
|---|---|
| `/Applications/WhiteGate Lite.app` | 画面とメニューバーのアイコン |
| `/usr/local/libexec/whitegate/whitegated` | 記録と受け付けの管理をするサービス（root で動く） |
| `/Library/LaunchDaemons/org.whitegate.whitegated.plist` | サービスを起動する設定 |
| `/usr/local/bin/whitegatectl` | コマンド |
| `/Library/Application Support/WhiteGate/` | 記録（root だけが読める） |

ソースから作るとき：`cd macos && make && sudo make install`（Xcode か Command Line Tools が要ります）。
インストーラーは `make pkg` で `.build/pkg/` にできます。

## 使う

- **画面**：「アプリ」「OS」「いまの通信」「外からの受け付け」のタブ。行をダブルクリックすると説明、右クリックで AI に聞けます。
- **メニューバー**：盾のアイコン。塗りつぶしは記録中、輪郭だけはサービスが止まっているとき。
  ウインドウを閉じても、ここに残ります。ログイン時に開くかどうかは「設定」で選べます。
- **設定**：サービスを止める・動かす、通知、記録を消す、取り除く。
- **外からの受け付け**：タブの上の「管理する…」でオンにします。その時点で待っているサービスは「LAN 内だけ」、
  後から現れたものは「受け付けない」から始まり、通知で知らせます。この Mac の中からの接続はいつも通します。
  仕組みは pf（macOS に入っているパケットフィルター）です。システムのファイルは書き換えません。
- **コマンド**（管理者でない人には、自分のプログラムの記録だけを見せます）：

```sh
whitegatectl status                  # 状態
whitegatectl apps                    # プログラムと通信先
whitegatectl about Safari            # 何のプログラムか、どこと通信したか
whitegatectl listening               # 外からの接続を待っているサービスと、その受け付け
whitegatectl traffic 24h              # 直近 24 時間の、プログラムごとの送受信の量（hosts で通信先ごと）
sudo whitegatectl inbound on         # 外からの受け付けを管理する
sudo whitegatectl accept smbd lan    # ファイル共有を LAN 内だけに
sudo whitegatectl allow sshd 2h      # リモートログインを 2 時間だけ誰でも
sudo whitegatectl clear 30           # 30 日より前の記録を消す
```

## 取り除く

「設定」の「WhiteGate Lite を取り除く…」か、ターミナルで：

```sh
sudo /usr/local/libexec/whitegate/uninstall              # 記録も消す
sudo /usr/local/libexec/whitegate/uninstall --keep-log   # 記録は残す
```

サービスを止めると、外からの受け付けの規則も外れます。
記録をするサービス（whitegated）は [Olaireky](https://github.com/wainohito/olaireky)（通信量を見るアプリ）と共通です。
Olaireky も入っていれば、サービスと記録は残し、WhiteGate Lite のアプリだけを取り除きます。

## ライセンス

このフォルダ（`macos/`）の中は **GNU General Public License version 3**（GPL-3.0、[LICENSE](LICENSE)）です。
リポジトリのほかの部分（Linux 版）は、これまでどおり MIT（[../LICENSE](../LICENSE)）です。

## 名前とアイコン

ライセンスは「WhiteGate」の名前とアイコンを使う許可を含みません。
改造して配るときは、別の名前とアイコンにしてください。

## 貢献

`macos/` へのコードの提供（プルリクエスト）は、受け付けの仕組み（CLA）を用意するまで
お受けしていません。不具合の報告や提案は Issue で歓迎します。
詳しくは [CONTRIBUTING.md](../CONTRIBUTING.md) を見てください。

---

**WhiteGate Lite** is the light version of WhiteGate for macOS, without Network Extension.
It records which program connects where (named by DNS and by TLS and QUIC server names where it
can), lists the services waiting for connections and decides, for each, who may connect (anyone,
the LAN only, no one, or anyone for an hour; at first nothing is refused). It tells you when an
app connects for the first time, and lets you ask an AI what a program is. It does not block
outgoing connections.

![WhiteGate Lite's Apps tab](../docs/images/en/macos-apps.png)

![The Waiting for connections tab](../docs/images/en/macos-services.png)

## Install

macOS 14 or later, Intel or Apple silicon.

1. Download `WhiteGate-Lite-VERSION.pkg` from the [releases](https://github.com/wainohito/whitegate/releases).
2. Open it. It is not signed by an Apple Developer ID, so macOS refuses it at first: choose
   **System Settings → Privacy & Security → Open Anyway**, then open it again.
   Or, in Terminal: `sudo installer -pkg WhiteGate-Lite-VERSION.pkg -target /`.
3. The service (whitegated) starts, and starts again with the Mac. Open **WhiteGate Lite**
   from Applications for the window.

From source: `cd macos && make && sudo make install` (Xcode or the Command Line Tools);
`make pkg` makes the installer in `.build/pkg/`.

## Remove

From Settings ("Remove WhiteGate Lite…"), or `sudo /usr/local/libexec/whitegate/uninstall`
(add `--keep-log` to keep the log). Stopping the service takes its rules away.

## License

Everything in this folder (`macos/`) is licensed under the **GNU General Public License
version 3** (GPL-3.0, [LICENSE](LICENSE)). The rest of the repository (the Linux version)
stays under the MIT License ([../LICENSE](../LICENSE)).

## Name and icon

The license does not grant the right to use the name "WhiteGate" or its icon.
If you distribute a modified version, please give it a different name and icon.

## Contributing

Code contributions (pull requests) to `macos/` are not accepted until a contributor
license agreement (CLA) is in place. Bug reports and suggestions are welcome as issues.
See [CONTRIBUTING.md](../CONTRIBUTING.md).
