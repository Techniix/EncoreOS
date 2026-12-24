"""
Firmament art: large scenery (scenery.png). Mountains worked out as real
heights, ridges and all, lit from the upper left and cut down to a few
tones; standing crops; boulders; ferns and tall grass; the round clay homes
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


PURPLE = [(58, 44, 84), (78, 62, 108), (100, 82, 132), (124, 104, 156), (150, 130, 180), (178, 158, 204), (206, 190, 226), (232, 222, 244)]
GREY = [(48, 46, 54), (70, 66, 76), (92, 88, 96), (116, 110, 116), (140, 134, 138), (166, 160, 162), (194, 188, 188), (222, 218, 216)]


def massif(seed, w, peaks, tones, snow=0.0):
    """a mountain w art pixels wide: peaks (x, height) with ridges running down"""
    depth = int(w * 0.42)
    n = w * 2                                         # worked at twice the size
    m = depth * 4
    gx, gy = np.meshgrid(np.linspace(-1, 1, n), np.linspace(-1, 1, m))
    z = np.zeros((m, n))
    for k, (px, ph, pr) in enumerate(peaks):
        dx, dy = (gx - px) / pr, (gy + 0.15) / 0.95
        ang = np.arctan2(dy, dx)
        r = np.sqrt(dx * dx + dy * dy)
        # ridges: spokes that wander as they come down
        wob = _noise(gx * 5 + 9, gy * 5 + 9, seed + k) * 1.9
        spokes = np.abs(np.sin(ang * 3.5 + wob * 1.6 + seed + k * 1.7))
        cone = np.clip(1 - r, 0, 1)
        z = np.maximum(z, ph * (cone ** 1.12) * (0.60 + 0.40 * (1 - spokes * (0.35 + 0.65 * np.clip(r * 1.6, 0, 1)))))
    z += (_noise(gx * 11 + 3, gy * 11 + 3, seed + 31) - 0.5) * 0.07 * (z > 0.02)
    z = np.clip(z, 0, None)
    px_h = w * 0.62                                    # how high a height of one stands
    dzx = np.gradient(z * px_h, axis=1)
    dzy = np.gradient(z * px_h, axis=0)
    light = (-(dzx) * 1.0 - dzy * 0.25 + 0.10) / np.sqrt(dzx ** 2 + dzy ** 2 + 0.55)
    H = int(px_h * max(p[1] for p in peaks) + depth) + 8
    c = Canvas(w + 4, H)
    base = H - 4
    zbuf = np.full((H, w + 4), -9.0)
    lum = np.zeros((H, w + 4))
    top = np.zeros((H, w + 4))
    for j in range(m):                                 # from the back to the front
        yy = base - depth + depth * j / m - z[j] * px_h
        for i in range(n):
            if z[j, i] < 0.012 + 0.03 * ((hsh(i // 4, j // 4, seed) % 100) / 100):
                continue
            x, y1 = 2 + i // 2, int(yy[i])
            y2 = int(base - depth + depth * j / m - z[min(m - 1, j + 1), i] * px_h) + 2
            for y in range(max(0, y1), min(H - 1, max(y1, y2)) + 1):
                zbuf[y, x] = j
                lum[y, x] = light[j, i]
                top[y, x] = z[j, i]
    for y in range(H):
        for x in range(w + 4):
            if zbuf[y, x] < 0:
                continue
            v = 2.5 + lum[y, x] * 4.4 + top[y, x] * 0.7 - (1 - min(1, top[y, x] * 5)) * 0.8
            v += 0.35 if (x + y) % 2 and hsh(x // 2, y // 3, seed) % 3 == 0 else 0
            k = max(0, min(7, int(v)))
            col = tones[k]
            if snow and top[y, x] > 1 - snow + 0.10 * math.sin(x * 0.9 + seed) and lum[y, x] > -0.55:
                col = (246, 248, 252) if lum[y, x] > 0.1 else (206, 212, 234)
            # grass creeps up its foot
            if top[y, x] < 0.04 and hsh(x // 2, y, seed + 5) % 5 < 3:
                col = (112, 138, 74) if lum[y, x] > 0 else (88, 112, 66)
            c.put(x, y, col)
    # only its upper edge is outlined; the foot melts into the ground
    solid = c.a[:, :, 3] > 0
    for x in range(1, w + 3):
        ys = np.nonzero(solid[:, x])[0]
        if len(ys) and ys[0] > 0 and base - ys[0] > 14:
            c.put(x, ys[0], (60, 46, 80) if tones is PURPLE else (50, 48, 56))
    return c, (w // 2 + 2, base - depth // 4)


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
    sheet.add("massif0", *massif(11, 150, [(-0.12, 1.0, 0.86), (0.52, 0.62, 0.5), (-0.66, 0.5, 0.42)], PURPLE, 0.16))
    sheet.add("massif1", *massif(27, 130, [(0.16, 1.0, 0.82), (-0.5, 0.66, 0.52)], PURPLE, 0.0))
    sheet.add("massif2", *massif(43, 112, [(0.0, 0.95, 0.95), (0.6, 0.45, 0.4)], PURPLE, 0.2))
    sheet.add("massif3", *massif(61, 84, [(-0.1, 0.9, 0.9)], PURPLE, 0.0))
    sheet.add("massif4", *massif(75, 64, [(0.08, 0.8, 0.92)], PURPLE, 0.0))
    for v in range(4):
        sheet.add(f"wheat{v}", *crop(v, 0))
        sheet.add(f"greens{v}", *crop(v, 1))
        sheet.add(f"boulders{v}", *boulders(v))
        sheet.add(f"fern{v}", *fern(v))
        sheet.add(f"tallgrass{v}", *reeds(v))
