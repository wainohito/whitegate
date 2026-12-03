# How WhiteGate differs from OpenSnitch

[日本語](opensnitch.md) | English

[OpenSnitch](https://github.com/evilsocket/opensnitch) is a widely used application firewall for Linux. Like it, WhiteGate checks which app talks to where, but the two aim at different people.

**WhiteGate puts first that people who aren't network experts can use it safely and without getting lost.** OpenSnitch is a flexible, powerful tool for people who want to decide the details.

## The main differences

| | WhiteGate | OpenSnitch |
|---|---|---|
| The question | Says in words which app wants to reach where; the buttons are just Allow, Only this time and Refuse | Shows the executable, command line, destination address and port, user and more, and lets you choose what the rule matches and for how long |
| Words | Turns ports and services into plain words, such as "Web pages (encrypted)", "Setting the clock" or "Finding devices nearby" | Shows the technical fields as they are |
| Connections from outside | Lists the services waiting for connections; for each, choose Anyone, The local network only, Ask each time or No one. With Ask each time, it asks when a connection comes in (it can also accept for an hour) | Asks mainly about outgoing connections; incoming ones are set up as firewall rules |
| Getting started | Protects from the moment it is installed, with Debian's basic traffic (apt, DNS, DHCP, setting the clock and so on) already allowed. A "Log only" mode can also record for a while and make the rules from the record | You build the rules one by one; what happens when a question isn't answered (allow or deny) is a setting |
| The system's traffic | Lists apt, NetworkManager and the like apart from the apps, as "System", and allows them by package | Rules are made the same way as for apps, by executable and so on |
| When you can't tell | "Ask an AI…" shows the text it would send, then asks an AI in your browser what the connection is | — |
| Look | Built from the desktop's own widgets (Qt) to match the desktop; made for ZacOS 9 JA and NextSpace-J | Its own window (Qt) |
| Inside | The daemon is written in C. It uses nftables, NFLOG/NFQUEUE and sock_diag, and decides known traffic inside the kernel | The daemon is written in Go and the window in Python; it can also use eBPF to find the process |
| License | MIT | GPL-3.0 |

## When OpenSnitch is the better choice

- You want detailed rules (by command line or user, regular expressions, time limits and so on).
- You want to manage the rules of several computers from one window.
- You want a tool with a long track record. WhiteGate is new software, started in 2026.

## When WhiteGate is the better choice

- You want clear protection for yourself or family members who aren't network experts.
- You want to decide about connections from outside (file sharing, remote login) in the same plain way.
- You use ZacOS 9 JA or NextSpace-J.

> What this page says about OpenSnitch was true when it was written. Check OpenSnitch's own documentation for what it can do now.
