#!/usr/bin/env python3
"""WhiteGate's icon for RenkuOS, as HVIF (Haiku's vector icon format): the
green shield with W over G of the Mac and Linux versions, from the same
shapes as macos/icon/make-icon.swift (its 1024 square, y up), made larger
to fill the icon. Prints the bytes as rdef hex, for WhiteGate.rdef."""
import math
import struct
import sys

# The shield's top (y 872) to bottom (y 140) fills 60 of the icon's 64.
S = 60 / 732


def at(x, y):
    """A point of the 1024 square, in the icon (64 square, y down)."""
    return (32 + (x - 512) * S, 2 + (872 - y) * S)


def coord(v):
    if v == int(v) and -32 <= v <= 95:
        return bytes([int(v) + 32])
    n = int(round((v + 128) * 102))
    return bytes([0x80 | (n >> 8), n & 0xff])


def float24(f):
    if f == 0:
        return b"\0\0\0"
    i = struct.unpack(">I", struct.pack(">f", f))[0]
    sign = i >> 31
    exponent = ((i >> 23) & 0xff) - 127
    mantissa = i & 0x7fffff
    if not -32 < exponent < 32:
        return b"\0\0\0"
    v = (sign << 23) | ((exponent + 32) << 17) | (mantissa >> 6)
    return bytes([(v >> 16) & 0xff, (v >> 8) & 0xff, v & 0xff])


def curved(points, closed=True):
    """POINTS: (point, in, out), each in the 1024 square."""
    out = bytes([(1 << 1) if closed else 0, len(points)])
    for p, i, o in points:
        for x, y in (p, i, o):
            px, py = at(x, y)
            out += coord(round(px, 2)) + coord(round(py, 2))
    return out


def straight(points, closed):
    return curved([(p, p, p) for p in points], closed)


def third(a, b):
    """The control point two thirds of the way from A to B (a quadratic
    curve's as a cubic's)."""
    return (a[0] + (b[0] - a[0]) * 2 / 3, a[1] + (b[1] - a[1]) * 2 / 3)


def shield_points(scale=1.0, cx=512, cy=512):
    def t(p):
        return (cx + (p[0] - cx) * scale, cy + (p[1] - cy) * scale)
    v0, v1, v2, v3, v4, v5 = (512, 872), (790, 790), (790, 560), (512, 140), (234, 560), (234, 790)
    pts = [
        (v0, third(v0, (364, 872)), third(v0, (660, 872))),
        (v1, third(v1, (660, 872)), v1),
        (v2, v2, (790, 320)),
        (v3, (650, 200), (374, 200)),
        (v4, (234, 320), v4),
        (v5, v5, third(v5, (364, 872))),
    ]
    return [(t(p), t(i), t(o)) for p, i, o in pts]


def arc(center, r, start, sweep, parts):
    """A circle's arc as cubic curves: (point, in, out) from START degrees,
    SWEEP degrees counter-clockwise (y up)."""
    step = math.radians(sweep) / parts
    k = 4 / 3 * math.tan(step / 4) * r
    pts = []
    for n in range(parts + 1):
        a = math.radians(start) + step * n
        p = (center[0] + r * math.cos(a), center[1] + r * math.sin(a))
        tangent = (-math.sin(a), math.cos(a))
        i = (p[0] - tangent[0] * k, p[1] - tangent[1] * k)
        o = (p[0] + tangent[0] * k, p[1] + tangent[1] * k)
        pts.append((p, i if n else p, o if n < parts else p))
    return pts


def gradient(start, end, stops):
    """A linear gradient from START to END (1024 square)."""
    (x0, y0), (x1, y1) = at(*start), at(*end)
    dx, dy = (x1 - x0) / 128, (y1 - y0) / 128
    matrix = [dx, dy, -dy, dx, (x0 + x1) / 2, (y0 + y1) / 2]
    out = bytes([2, 0, (1 << 1) | (1 << 2), len(stops)])
    out += b"".join(float24(m) for m in matrix)
    for offset, (r, g, b) in stops:
        out += bytes([offset, r, g, b])
    return out


def stroke(width, join=0, cap=0, miter=4):
    return bytes([23, width + 128, join | (cap << 4), miter])


styles = [
    gradient((300, 880), (700, 140), [(0, (97, 217, 140)), (255, (23, 133, 82))]),
    bytes([1, 0, 20, 10, 41]),         # the right half, darker
    bytes([1, 255, 255, 255, 230]),    # the rim
    bytes([1, 255, 255, 255, 115]),    # the letters (0.45 white)
]
shield = shield_points()
right = [shield[0], shield[1], shield[2], (shield[3][0], shield[3][1], shield[3][0])]
right[0] = (shield[0][0], shield[0][0], shield[0][2])
rim = shield_points(0.88, 512, 505)
w = straight([(398, 766), (440, 572), (512, 714), (584, 572), (626, 766)], False)
# G: the bowl from 38 degrees round to its right, then up and in as the bar.
g_arc = arc((512, 416), 96, 38, 322, 4)
g = g_arc + [((608, 445),) * 3, ((530, 445),) * 3]
paths = [curved(shield), curved(right), curved(rim), w, curved(g, False)]

data = b"ncif" + bytes([len(styles)]) + b"".join(styles)
data += bytes([len(paths)]) + b"".join(paths)
shapes = [
    (0, [0], b""),
    (1, [1], b""),
    (2, [2], stroke(2, join=2)),       # round joins (agg: 2)
    (3, [3, 4], stroke(5, join=0)),    # miter joins, butt caps
]
data += bytes([len(shapes)])
for style, ps, transformer in shapes:
    flags = (1 << 4) if transformer else 0
    data += bytes([10, style, len(ps)]) + bytes(ps) + bytes([flags])
    if transformer:
        data += bytes([1]) + transformer
sys.stdout.write("".join("$\"%s\"\n" % data[i:i + 32].hex().upper() for i in range(0, len(data), 32)))
