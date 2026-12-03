# whitegate-wmaker

WhiteGate for Window Maker (Window Maker Live and others).
Window Maker 向けの WhiteGate のキットです。

![WhiteGate in Window Maker Live: the NeXT look and the Dock icon](../../docs/images/en/wmaker.png)

- **Dock icon** (`WhiteGate.app`, GNUstep): a shield in the colour of
  WhiteGate's state (green: protecting, yellow: log only, grey: off).
  Its menu changes the mode, pauses, and opens WhiteGate's window.
  Dock のアイコン。盾の色で状態を示し、メニューからモードの切り替え・一時停止・画面を開くことができます。
- **NeXT look** (`whitegate-nextstyle.so`, a Qt 6 style): WhiteGate's
  windows drawn like Window Maker's. Used only for WhiteGate, only when
  started from Window Maker: other desktops (Xfce and so on) keep their look.
  NeXT 風の見た目。Window Maker から開いた WhiteGate の画面にだけ使い、Xfce などの見た目は変わりません。
- **At login**: `/usr/share/whitegate/wmaker/whitegate-autostart` starts
  the Dock icon, the part that asks about new connections, and the
  first-run window. Copy it to `~/GNUstep/AutoStart/Enabled/` (Window Maker
  Live; `/etc/skel/GNUstep/AutoStart/Enabled/` for new accounts), or run it
  from `~/GNUstep/Library/WindowMaker/autostart`.
  ログインのときに起動するスクリプト。`~/GNUstep/AutoStart/Enabled/` にコピーしてください。

The Dock icon may change WhiteGate's mode as WhiteGate's own window can:
the package lists it in `/etc/whitegate/trusted-programs.d/whitegate-wmaker`.
Dock のアイコンからモードを変えられるよう、信頼するプログラムとして登録します。

The Dock icon and the style come from NEXTSPACE-J, by the same author, and
are under WhiteGate's MIT licence here.
Dock のアイコンとスタイルは、同じ作者の NEXTSPACE-J から移したもので、ここでは WhiteGate と同じ MIT ライセンスです。
