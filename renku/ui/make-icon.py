#!/usr/bin/env python3
"""WhiteGate's icon for RenkuOS, as HVIF (Haiku's vector icon format):
a white gate on a blue shield. Prints the bytes as rdef hex."""
import sys


def coord(v):
    if v == int(v) and -32 <= v <= 95:
        return bytes([int(v) + 32])
    n = int(round((v + 128) * 102))
    return bytes([0x80 | (n >> 8), n & 0xff])


def path(points):
    # closed, straight lines only
    out = bytes([(1 << 1) | (1 << 3), len(points)])
    for x, y in points:
        out += coord(x) + coord(y)
    return out


styles = [
    bytes([3, 0x1d, 0x4e, 0x89]),   # dark blue (edge)
    bytes([3, 0x3a, 0x7b, 0xd5]),   # blue
    bytes([3, 0xff, 0xff, 0xff]),   # white
    bytes([3, 0x9c, 0xb8, 0xdc]),   # gate's shade
]
paths = [
    path([(32, 2), (58, 10), (56, 36), (32, 62), (8, 36), (6, 10)]),
    path([(32, 6), (54, 13), (52, 35), (32, 57), (12, 35), (10, 13)]),
    path([(19, 48), (19, 27), (32, 17), (45, 27), (45, 48), (39.5, 48),
          (39.5, 30), (32, 24.5), (24.5, 30), (24.5, 48)]),
    path([(24.5, 48), (24.5, 46), (39.5, 46), (39.5, 48)]),
]
shapes = [(0, 0), (1, 1), (2, 2), (3, 3)]
data = b"ncif" + bytes([len(styles)]) + b"".join(styles)
data += bytes([len(paths)]) + b"".join(paths)
data += bytes([len(shapes)])
for style, p in shapes:
    data += bytes([10, style, 1, p, 0])
sys.stdout.write("".join("$\"%s\"\n" % data[i:i + 32].hex().upper() for i in range(0, len(data), 32)))
