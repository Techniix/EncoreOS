"""
Grace & Dread art: large scenery (scenery.png): standing crops; boulders; ferns and tall grass; the round clay homes
of the Grimlings. 16 art pixels make one tile.

Copyright (c) 2026 Techniix
SPDX-License-Identifier: MIT
"""
import math
import numpy as np
from pixel import Canvas, ramp, shade, hsh, OUTLINE, TEAM, WINDOW


def _noise(x, y, seed):
    """smooth value noise over arrays"""
    xi, yi = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = x - xi, y - yi
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)

    def h(a, b):
        v = (a * 374761393 + b * 668265263 + seed * 982451653) & 0xffffffff
        v = ((v ^ (v >> 13)) * 1274126177) & 0xffffffff
        return ((v ^ (v >> 16)) & 0xffff) / 65535.0
    return (h(xi, yi) * (1 - fx) + h(xi + 1, yi) * fx) * (1 - fy) + (h(xi, yi + 1) * (1 - fx) + h(xi + 1, yi + 1) * fx) * fy


def crop(v, kind=0):
    """a tile of standing corn (or greens): many stalks, heads bent over"""
    c = Canvas(22, 26)
    yb = 22
    straw = ramp(0xdcb048, 5) if kind == 0 else ramp(0x6fa044, 5)
    for row in range(5):
        y = yb - 13 + row * 3
        for x in range(2 + (row % 2), 20, 2):
            h = hsh(x, row, v * 7 + kind)
            tall = (7 if kind == 0 else 4) + h % 3
            lean = (h >> 4) % 3 - 1
            for k in range(tall):
                xx = x + (lean if k > tall - 3 else 0)
                i = 1 if k < 2 else 2 if k < tall - 3 else 3
                c.put(xx, y - k, straw[i])
            if kind == 0:
                c.put(x + lean, y - tall, straw[4])
                c.put(x + lean * 2, y - tall + 1, straw[4] if h % 2 else straw[3])
                c.put(x + lean + 1, y - tall + 1, straw[2])
            elif h % 5 == 0:
                c.put(x, y - tall, ((222, 80, 60), (240, 190, 80), (250, 250, 240))[h % 3])
    for x in range(3, 20):
        if hsh(x, 9, v) % 2:
            c.put(x, yb, straw[0])
    return c, (11, yb - 6)


def boulders(v):
    c = Canvas(44, 34)
    yb = 30
    t = ramp(0xa09a94, 5)
    rnd = [((14, 10, 9), (26, 8, 7), (35, 5, 4)), ((22, 13, 11), (8, 5, 5), (37, 6, 5)), ((12, 7, 6), (24, 10, 9), (35, 6, 6)), ((20, 9, 8), (31, 6, 5), (9, 4, 3))][v]
    for (cx, rx, ry) in rnd:
        def px(nx, ny, x, y):
            i = int((-(nx * 0.55 + ny * 0.85) * 0.55 + 0.5) * 5)
            if ny > 0.3 and nx > -0.2:
                i -= 1
            if hsh(x // 3, y // 2, v) % 7 == 0:
                i += 1
            if y > yb:
                return None
            return t[max(0, min(4, i))]
        c.ellipse(cx, yb - ry * 0.7, rx, ry, px)
    for k in range(9):
        x = 6 + k * 4
        for j in range(2 + hsh(k, v) % 3):
            c.put(x + (j > 1), yb - j, (106, 142, 66) if j else (78, 110, 56))
    c.outline((62, 56, 56))
    return c, (22, yb)


def fern(v):
    c = Canvas(28, 24)
    cx, yb = 13, 21
    g = ramp((0x5a9a4a, 0x7cab48, 0x4e8c58, 0x92b04c)[v], 4)
    for s in range(-3, 4):
        n = 11 - abs(s)
        for k in range(n):
            f = k / n
            x = cx + s * (1.2 + f * 2.8)
            y = yb - math.sin(f * 2.2 + 0.25) * (13 - abs(s) * 1.6)
            c.put(x, y, g[3 if s < 1 and f > 0.3 else 2 if s < 2 else 1])
            if k > 2 and k % 2 == 0:
                c.put(x - 1, y + 1, g[2])
                c.put(x + 1, y + 1, g[1])
    return c, (cx, yb)


def reeds(v):
    c = Canvas(24, 20)
    yb = 17
    g = ramp((0x8aa848, 0xa8b454)[v % 2], 4)
    for k in range(9):
        x = 4 + k * 2
        h = 6 + hsh(k, v) % 7
        lean = hsh(k, v, 3) % 3 - 1
        for j in range(h):
            c.put(x + (lean if j > h // 2 else 0), yb - j, g[3 if j > h - 3 else 2 if j > 2 else 1])
    return c, (12, yb)


def flames(f, big):
    """a stand of flame, six frames: tongues that lean, split and let go"""
    w, h = (30, 34) if big else (20, 22)
    c = Canvas(w, h)
    tone = [(0xc8, 0x34, 0x14), (0xf0, 0x6a, 0x1c), (0xff, 0x9e, 0x2c), (0xff, 0xd2, 0x58), (0xff, 0xf6, 0xc0)]
    ph = f * math.pi / 3
    tongues = [(0.50, 1.0, 0), (0.26, 0.66, 2.1), (0.74, 0.72, 4.0), (0.40, 0.84, 5.0), (0.62, 0.8, 1.2)]
    heat = {}
    for (tx, tall, p) in tongues:
        reach = (h - 4) * tall * (0.82 + 0.18 * math.sin(ph + p))
        for k in range(int(reach)):
            t = k / reach
            half = w * 0.17 * min(1, 0.45 + k * 0.2) * (1 - t) ** 0.75 * (1 + 0.25 * math.sin(t * 6 - ph * 2 + p)) + 0.4
            cx = w * tx + math.sin(t * 4.2 - ph + p) * w * 0.07 * t * 1.6
            for x in range(int(cx - half), int(cx + half) + 1):
                q = 1 - abs(x + 0.5 - cx) / (half + 0.6)
                v = q * (1.15 - t * 0.75)
                y = h - 3 - k
                if 0 <= x < w and 0 <= y < h:
                    heat[(x, y)] = max(heat.get((x, y), 0), v)
    for (x, y), v in heat.items():
        c.put(x, y, tone[min(4, max(0, int(v * 5.4)))], 254)
    for k in range(3):                                 # sparks let go
        a = (f * 0.17 + k * 0.37) % 1
        c.put(w * (0.3 + 0.2 * k) + math.sin(a * 7 + k) * 2, h * 0.4 * (1 - a), tone[3], 254)
    return c, (w // 2, h - 3)


def draw(sheet):
    for f in range(6):
        for big in range(2):
            c, foot = flames(f, big)
            sheet.add(f"flame{big}{f}", c, foot)
    for v in range(4):
        sheet.add(f"wheat{v}", *crop(v, 0))
        sheet.add(f"greens{v}", *crop(v, 1))
        sheet.add(f"boulders{v}", *boulders(v))
        sheet.add(f"fern{v}", *fern(v))
        sheet.add(f"tallgrass{v}", *reeds(v))
