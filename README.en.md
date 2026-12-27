# WhiteGate

[日本語](README.md) | English

**A watchman for your computer that lets through only what you allow.**

Apps on a computer sometimes talk to the Internet without you knowing.
WhiteGate shows, in plain words, which app is trying to reach where, and lets
through **only what you have allowed**. When an app connects for the first
time, it asks you.

Connections coming in from outside (file sharing or remote login from other
computers, for example) can also be accepted or refused service by service.

WhiteGate is made so that people who aren't network experts can use a
firewall safely and understand what it is doing.

![The connection question](docs/images/en/question.png)

- It avoids technical terms and puts "which app, and where to" first.
- It protects from the moment it is installed. Basic traffic, such as the
  system's software updates, is allowed from the start.
- What it records stays on your computer.
- ZacOS 9 JA (from 1.18.35+ja7) comes with it.

WhiteGate shows itself in English, or in Japanese on a Japanese desktop.

For the Mac there is **WhiteGate Lite**, a light version: it shows which program connects where and manages who may connect from outside, but does not block outgoing connections. See [macos/README.md](macos/README.md).

There is also a **RenkuOS version** (hpkgs for x86_64 and 32-bit x86_gcc2). See "RenkuOS" below.

## What it runs on

| Debian | CPU | File to download |
|---|---|---|
| 13 | 64-bit (amd64) | `whitegate_<version>_amd64.deb` |
| 13 | 32-bit (i386) | `whitegate_<version>_i386.deb` (from 0.1.6) |
| 13 | ARM 64-bit (arm64) | `whitegate_<version>_arm64.deb` (from 0.1.6) |
| 12 | 32-bit (i386) | `whitegate_<version>.deb12u1_i386.deb` (from 0.1.4; up to 0.1.5, `whitegate_<version>_i386.deb`) |

64-bit Debian 12 isn't supported yet (the amd64 file is for Debian 13 only).
For distributions that build it themselves, a source package
(`whitegate_<version>.dsc` and `.tar.xz`) is attached too.

To see which one your computer is, type these two commands in a terminal:

```sh
cat /etc/debian_version      # 13.x is Debian 13, 12.x is Debian 12
dpkg --print-architecture    # amd64 is 64-bit, i386 is 32-bit, arm64 is ARM
```

## Installing

1. Open the [releases page](https://github.com/wainohito/whitegate/releases)
   and, from the newest release at the top, download the file that matches
   your computer in the table above.
2. Open a terminal and go to the folder you downloaded it to (usually
   Downloads):

   ```sh
   cd ~/Downloads
   ```

3. Install it with apt. When asked for a password, type your login password.

   ```sh
   sudo apt install ./whitegate_0.1.4_amd64.deb    # use the name of the file you downloaded
   ```

   Don't forget the `./` (without it, apt looks for a package on the
   Internet instead of the file you downloaded).

Once installed, WhiteGate starts working right away in **protect mode**. No
restart is needed.

The part that shows the questions starts when you log in, though. After
installing, **log out and back in, or open WhiteGate's window** (see "The
WhiteGate window" below). Until then, connections that aren't allowed are
stopped without asking.

- Allowed from the start: the system's software updates (apt), name lookups
  (DNS), getting a network address (DHCP), setting the clock, and so on.
- Not allowed at first: connections from outside (file sharing, remote login
  over SSH, and so on).

Apps that are already running are asked about the next time they connect.

**Window Maker**: install **whitegate-wmaker** as well
(`whitegate-wmaker_<version>_<arch>.deb`). It adds an icon in the Dock
that shows WhiteGate's state and changes its mode, and draws WhiteGate's
windows in the NeXT look. Window Maker doesn't start the programs in
`/etc/xdg/autostart`, so copy `/usr/share/whitegate/wmaker/whitegate-autostart`
to `~/GNUstep/AutoStart/Enabled/` (Window Maker Live), or run it from
`~/GNUstep/Library/WindowMaker/autostart`. See [kits/wmaker](kits/wmaker/README.md).
(Without the kit, `/usr/share/whitegate/windowmaker/whitegate-autostart`
starts just the part that asks the questions.)

**Xfce, GNOME, KDE Plasma and others** work with WhiteGate alone: they
start its programs from `/etc/xdg/autostart`, and its windows follow the
desktop's look. Kits made for them are planned.

### RenkuOS

On RenkuOS (x86_64), use `whitegate-<version>-1-x86_64.hpkg`. It needs
RenkuOS's connection policy (the `network/policy` module and the TCP and
UDP hooks, [RenkuOS/Source #888 and #889](https://github.com/RenkuOS/Source/pull/889)),
so use **RenkuOS main (nightly) from December 11, 2026 or later**. On older
versions, pkgman refuses it because `net_policy` is missing.

```sh
pkgman install ./whitegate-0.3.0-2-x86_64.hpkg    # use the name of the file you downloaded
```

Restart after installing. The part that watches (whitegated) starts early
at boot, and the part that shows the questions starts with the desktop.
Open WhiteGate's window from its Deskbar icon or from WhiteGate in the
Applications menu.

How it differs from the Linux version:

- There is no traffic record yet (0.3.0's `traffic.sqlite`,
  `whitegatectl traffic`).
- On RenkuOS every app runs with the same rights (an administrator's), so a
  malicious app can also stop WhiteGate. WhiteGate watches apps that behave
  badly; it is not protection against viruses or malware.
- Commands don't need `sudo` (`whitegatectl status` and so on).
- The sources are in [renku/](renku/).

#### 32-bit (i386, x86_gcc2)

On 32-bit RenkuOS, use `whitegate-0.3.3-1-x86_gcc2.hpkg`. Like the 64-bit
version, it needs **main from December 11, 2026 or later**.

```sh
pkgman install ./whitegate-0.3.3-1-x86_gcc2.hpkg
```

pkgman gets GLib and JSON-GLib (`glib2_x86`, `json_glib_x86`) from HaikuPorts.

This version **does nothing until you open it**. Open WhiteGate in the
Applications menu: it starts watching, and its icon appears in the Deskbar.

- Closing the window leaves it watching. To end it, choose Quit WhiteGate…
  in the File menu or from the Deskbar icon. Nothing is stopped while it
  isn't running.
- To have it watch from the start of the computer on, choose Start with the
  computer in the File menu (it starts at boot only if
  `/boot/system/settings/whitegate/autostart` exists).
- Once it protects, connections from outside are refused until you allow
  them. If you use SSH or the like, allow it in Open to Others.

## Getting started

### When a question appears

When an app that hasn't been allowed yet tries to connect, a question appears
at the top of the screen (the picture above). It says which app is trying to
reach where.

| Button | What it does |
|---|---|
| **Allow** | This app may talk to this place from now on |
| **Only this time** | Lets it through this once; you are asked again next time |
| **Only for an hour** | Shown only for connections from outside: accepts them for an hour |
| **Refuse** | Doesn't let it through |
| **What is this? Ask an AI…** | When you can't tell what the connection is: shows the text it would send, then asks an AI (ChatGPT, Claude, Copilot or Gemini) in your browser |

If you don't answer within 30 seconds, the connection is **refused
automatically** (you can allow it later). **Refuse** is chosen at first, so
pressing Return by accident doesn't allow anything.

**If you're not sure**: if an app you opened yourself (a browser or a mail
program, say) connects to a well-known place (such as www.debian.org),
**Allow** is fine. If you don't recognize the app or the place, choose
**Refuse** or **Only this time**, and look it up with **Ask an AI…**.

For a browser, WhiteGate asks once for all the connections to the same site.
Several questions that come at the same time are shown together.

### The WhiteGate window

Open it with WhiteGate in your applications menu, or by typing `whitegate` in
a terminal.

![The WhiteGate window (the Apps tab)](docs/images/en/apps.png)

| Tab | What you can see and do |
|---|---|
| Apps | The apps that connected and where to. Choose an app and use "May talk to" to allow the Internet, the local network only, or nothing |
| System | The system's own connections, such as software updates and setting the clock, kept apart from the apps |
| Now | The connections open right now |
| Open to others | Services waiting for connections from other computers, and who may connect to them (the picture below) |
| Blocked connections | Connections WhiteGate stopped. If one was needed, allow it with **Allow…** |
| Rules | Everything allowed or refused. **Remove** a line to be asked again |
| Ads and trackers | Stops connections to ad and tracker sites from every app (off at first) |

Double-click a place to see its details and **Ask an AI…**.

### Connections from outside

![The Open to others tab](docs/images/en/services.png)

Services that wait for connections from other computers, such as file
sharing or remote login (SSH), are listed here. For each one, choose
**Anyone**, **The local network only**, **Ask each time** or **No one**. A
service that appears for the first time starts at **No one**.

## Modes

Switch them with **Mode** at the top right of the window.

| Mode | What happens | When to use it |
|---|---|---|
| **Protect (ask first)** | Lets through what is allowed and asks about the rest | Usually (the starting mode) |
| **Strict** | Stops everything that isn't allowed, without asking | When everything is set up and nothing new should connect |
| **Log only** | Stops nothing and only records. After a while, **Start protecting…** makes the rules from the record | When you want to see first what your computer normally does |
| **Off** | Does nothing (turning it off needs an administrator's password) | When you need WhiteGate out of the way for a while |

Before anyone logs in, or on a computer used only through commands, there is
no one to ask, so everything that isn't allowed is stopped.

## Blocking ads and trackers

Turned on in the **Ads and trackers** tab, WhiteGate uses public filter lists
(AdGuard/uBlock and hosts formats) to stop connections to ad and tracker
sites from every app. It is off at first.

## If something goes wrong

- **An app can't reach the Internet any more**: look at the **Blocked
  connections** tab. If the app is there, choose it and press **Allow…**.
- **You missed a question**: connections refused after 30 seconds stay in
  **Blocked connections**, where you can allow them.
- **You want to stop WhiteGate for a while**: type
  `sudo whitegatectl pause 15m` in a terminal to stop it for 15 minutes
  (`sudo whitegatectl resume` brings it back at once).
- **You want to remove WhiteGate**: type `sudo apt remove whitegate`.
  WhiteGate's settings are taken out of the network, and everything is as it
  was before.

## Commands (over SSH, for example)

```sh
whitegatectl status                      # the current state
whitegatectl pending                     # questions waiting on the desktop
sudo whitegatectl answer ID allow        # answer a question (also deny, always)
sudo whitegatectl allow ssh.service 2h   # accept SSH for 2 hours (15 minutes if no time is given)
sudo whitegatectl allow firefox 30m      # let an app through for 30 minutes
sudo whitegatectl pause 15m              # stop protecting for 15 minutes (resume brings it back)
sudo whitegatectl on | off
```

## Privacy

What WhiteGate records stays on your computer. WhiteGate itself connects out
only to download filter lists when ad and tracker blocking is on, and opens
your browser only when you choose **Ask an AI…**.

## Documents

- How WhiteGate differs from OpenSnitch: [docs/opensnitch.en.md](docs/opensnitch.en.md)
- Specification: [docs/spec.md](docs/spec.md) (in Japanese)
- Design: [docs/design.md](docs/design.md) (in Japanese)
- In ZacOS 9 JA, the help page "Security and WhiteGate": ZacOS's Help Center ▸ ZacOS Help

License: MIT ([LICENSE](LICENSE)), except the macOS version (`macos/`, in preparation), which is GPL-3.0 ([macos/LICENSE](macos/LICENSE)).
The licenses do not grant the right to use the name "WhiteGate" or its icon: if you distribute a modified version, please give it a different name and icon.
For contributing, see [CONTRIBUTING.md](CONTRIBUTING.md).
