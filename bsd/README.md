# WhiteGate Lite for NextBSD (Gershwin)

What this computer's programs connect to, how much they send and receive,
and who may connect to it from outside: the Linux version's whitegated with
the ways of finding them written for BSD. Like the macOS Lite, it records and
manages who may connect from outside (pf); it does not stop connections out
(NextBSD's kernel has nothing like Linux's NFQUEUE).

- `bsd/`: whitegated and whitegatectl. Sockets from `net.inet.{tcp,udp}.pcblist`,
  their processes from `kern.file`, connections and DNS answers through bpf
  (libpcap), who may connect from outside through pf (the anchor "whitegate").
  A launchd LaunchDaemon; the records in /Local/Library/WhiteGate/State.
- `gnustep/`: WhiteGate.app (the window: the programs and where they connected,
  the connections now, who waits for connections and who may reach them,
  a program's details and Ask an AI) and `gnustep/menuextra`, the menu extra
  for Gershwin's menu bar.
- Olaireky's GNUstep window builds as it is and reads the same record
  (the olaireky package).

## インストール（Installing）

[リリース](https://github.com/wainohito/whitegate/releases) から `whitegate-<版>-gershwin.pkg` を
ダウンロードして、端末で入れます（Olaireky も使うときは、Olaireky のリリースの
`olaireky-<版>-gershwin.pkg` も）。

    sudo pkg add whitegate-0.3.0-gershwin.pkg
    sudo pkg add olaireky-0.1.2-gershwin.pkg

- WhiteGate.app と Olaireky.app は /Local/Applications に入ります。メニューバーの WhiteGate は、
  ログインし直すと出ます。
- 初めて入れたときから、外からの受け付けを管理します（pf を有効にします）。そのとき待ち受けている
  プログラムは「LAN 内だけ」、あとから待ち受けを始めたプログラムは「受け付けない」になります。
  WhiteGate の「外からの受け付け」タブで、プログラムごとに変えられます。
- `sudo pkg delete whitegate` で外すと、受け付けの管理をやめ、pf を入れる前の状態に戻します。
  記録（/Local/Library/WhiteGate/State）は残ります。

NextBSD の pkg は、NextBSD のものでないパッケージを /usr/local と /var の中にだけ入れるので、
中身は /usr/local（`libexec/whitegate`、`share/whitegate`、`share/olaireky`）にあり、
/Local にはそのリンクと launchd の設定を置きます。

### Build から入れる（From Build's catalog）

Gershwin の Build（Build.app）のカタログで WhiteGate を選ぶと、ソースからビルドして入れます
（Olaireky も同じくカタログから）。管理者のパスワードを聞かれます。

- WhiteGate.app は /System/Applications に、メニューバーの WhiteGate は
  /System/Library/MenuExtras に入ります。whitegated と記録は、パッケージと同じく
  /Local/Library/WhiteGate にあります。
- パッケージと違い、外からの受け付けの管理は自動では始めません。WhiteGate の
  「外からの受け付け」タブの「管理する…」で始めます。
- パッケージで入れてあるときは、入れずに止まります。先に `sudo pkg delete whitegate` で外します。

Build runs the repository's top `GNUmakefile`, which builds and installs all
of it (`gmake && sudo -E gmake install`, or `sudo -E gmake uninstall`); off
NextBSD it builds only the window and the menu extra.

The package needs glib, json-glib, libpsl and sqlite3, which Gershwin has.
`sh bsd/package.sh` (and Olaireky's `sh gnustep/package-nextbsd.sh`) builds it.

## Building and installing by hand

Needs clang, gmake, pkg-config, glib, json-glib, libpsl and sqlite3
(`pkg install glib json-glib libpsl sqlite3 gmake pkgconf`); libpcap is in the
base system.

    cd bsd && gmake && sudo gmake install          # whitegated, as a LaunchDaemon
    . /System/Library/Makefiles/GNUstep.sh
    cd ../gnustep && gmake && sudo -E gmake install GNUSTEP_INSTALLATION_DOMAIN=LOCAL
    cd menuextra && gmake && sudo -E gmake install  # /Local/Library/MenuExtras

`gmake install` also puts the D-Bus policy in /usr/local/etc/dbus-1/system.d,
and tells the system bus to read it again.

Checks: `sudo ./t_sock` (in bsd/) lists the TCP sockets with their programs;
`gnustep/menuextra/test` loads the menu extra outside Menu.
