"""
Grace & Dread art: mountains (mountains.png). A mountain is a tree of ridges:
from each summit some run down and out, fork, and fork again. The land
falls away evenly to both sides of every ridge, so what lies between two of
them are clean facets that meet in a gully. Lit from the upper left, one
side of each ridge is pale and the other deep violet; spurs run out into
the grass. 16 art pixels make one tile.

Copyright (c) 2026 Techniix
SPDX-License-Identifier: MIT
"""
import math
import random
import numpy as np
from pixel import Canvas, hsh
from scenery import _noise

LILAC = [(52, 40, 82), (68, 52, 104), (88, 68, 128), (112, 88, 154), (138, 112, 180), (166, 138, 202), (194, 166, 220), (220, 196, 236), (242, 228, 248)]


def ridges(rnd, x, y, h, ang, length, level, out):
    """one ridge from (x, y) at height h, running down towards ang, and its forks"""
    steps = max(3, int(5 - level + length * 3))
    px, py, ph = x, y, h
    a = ang
    side = 1 if rnd.random() < 0.5 else -1
    for k in range(1, steps + 1):
        t = k / steps
        a = ang + (0.30 if (k & 1) == (side > 0) else -0.30) * rnd.uniform(0.3, 1.2)
        nx = px + math.cos(a) * length / steps
        ny = py + math.sin(a) * length / steps
        nh = h * (1 - t) ** (1.38 - 0.1 * level) * rnd.uniform(0.90, 1.06)
        if k == steps:
            nh = 0
        out.append((px, py, ph, nx, ny, nh, level))
        if level < 2 and 0 < k < steps:
            for s in ((side,) if level else (side, -side) if rnd.random() < 0.55 else (side,)):
                ridges(rnd, nx, ny, nh * 0.985, a + s * rnd.uniform(0.75, 1.15), length * (1 - t * 0.8) * rnd.uniform(0.42, 0.62), level + 1, out)
            side = -side
        px, py, ph = nx, ny, nh


def mountain(seed, w, summits, high=0.56, snow=0.0, tones=LILAC):
    """w art pixels wide; summits (x, y, height 0-1, reach); y towards the viewer"""
    rnd = random.Random(seed)
    segs = []
    for (sx, sy, sh, reach) in summits:
        for a in (-0.15, 0.62, 1.35, 2.15, 2.9, 3.6, 5.6, 4.6):     # all round; the front ones matter
            ridges(rnd, sx, sy, sh, a + rnd.uniform(-0.2, 0.2), reach * rnd.uniform(0.85, 1.12) * (0.8 if math.sin(a) < -0.3 else 1.0), 0, segs)
    n, m = w * 2, int(w * 1.1)
    gx, gy = np.meshgrid(np.linspace(-1, 1, n), np.linspace(-0.62, 0.92, m))
    wx = gx + (_noise(gx * 9 + 20, gy * 9 + 20, seed) - 0.5) * 0.045
    wy = gy + (_noise(gx * 9 + 50, gy * 9 + 50, seed + 1) - 0.5) * 0.045
    z = np.full((m, n), -1.0)
    near = np.full((m, n), 9.0)
    for (x0, y0, h0, x1, y1, h1, lev) in segs:
        ex, ey = x1 - x0, y1 - y0
        ll = ex * ex + ey * ey + 1e-9
        t = np.clip(((wx - x0) * ex + (wy - y0) * ey) / ll, 0, 1)
        d = np.hypot(wx - x0 - ex * t, wy - y0 - ey * t)
        hh0 = h0 + (h1 - h0) * t
        hh = hh0 - d * (2.35 + 0.5 * lev) * (0.55 + 0.75 * hh0)
        near = np.where(hh > z, d, near)
        z = np.maximum(z, hh)
    for (sx, sy, sh, reach) in summits:                # the body the ridges stand on
        q = np.clip(1 - np.hypot(wx - sx, (wy - sy) * 1.05) / (reach * 0.80), 0, 1)
        z = np.maximum(z, sh * 0.80 * q ** 1.55)
    z += (_noise(gx * 14 + 3, gy * 14 + 3, seed + 31) - 0.5) * 0.030 * (z > 0.03)
    up = w * high                                      # art pixels that a height of one stands
    unit = n / 2.0                                     # samples to a ground unit
    zx = np.gradient(z, axis=1) * unit * (high * 2)
    zy = np.gradient(z, axis=0) * (m / 1.54) * (high * 2)
    norm = np.sqrt(zx ** 2 + zy ** 2 + 1)
    light = (0.95 * zx - 0.16 * zy + 0.30) / norm      # a slope that rises to the right faces the light
    depth = int(w * 0.40)
    H = int(up * max(s[2] for s in summits)) + depth + 10
    base = H - 5
    c = Canvas(w + 4, H)
    lum = np.zeros((H, w + 4))
    top = np.full((H, w + 4), -1.0)
    edge = np.full((H, w + 4), 9.0)
    row = np.full((H, w + 4), -1)
    for j in range(m):                                 # from the back to the front
        yb = base - depth + depth * j / m
        yy = yb - z[j] * up
        zn = z[min(m - 1, j + 1)]
        for i in range(n):
            if z[j, i] <= 0.004:
                continue
            x = 2 + i // 2
            y1 = int(yy[i])
            y2 = int(yb + depth / m - max(0.0, zn[i]) * up) + 1
            for y in range(max(0, y1), min(H - 1, max(y1, y2)) + 1):
                row[y, x], lum[y, x], top[y, x], edge[y, x] = j, light[j, i], z[j, i], near[j, i]
    for y in range(H):
        for x in range(w + 4):
            if row[y, x] < 0:
                continue
            l, t = lum[y, x], top[y, x]
            v = 3.5 + l * 4.5 + (t - 0.35) * 1.0
            if edge[y, x] < 0.022:                     # the ridge itself: a bright rim, or a dark one
                v += 0.9 if l > 0.05 else -0.5
            v += (hsh((x + (y if l > 0 else -y) // 2) // 3, y // 4, seed) % 5 - 2) * 0.20
            q = v - math.floor(v)
            k = int(math.floor(v)) + (1 if q > 0.5 and (x + y) % 2 and q < 0.62 else 1 if q >= 0.62 else 0)
            col = tones[max(0, min(len(tones) - 1, k))]
            if snow and t > 1 - snow * (1 + 0.45 * math.sin(x * 0.8 + seed) + 0.3 * math.sin(x * 0.31)):
                col = (250, 250, 254) if l > 0.12 else (204, 204, 232) if l > -0.3 else (160, 158, 204)
            if t < 0.05:                               # grass between its spurs
                g = hsh(x // 2, y // 2, seed + 5) % 10
                if g < (9 if t < 0.018 else 5 if t < 0.032 else 2):
                    col = (126, 156, 62) if l > -0.05 else (92, 122, 58)
            c.put(x, y, col)
    solid = c.a[:, :, 3] > 0
    for x in range(1, w + 3):                          # its skyline, drawn thin
        ys = np.nonzero(solid[:, x])[0]
        if len(ys) and base - ys[0] > 12:
            c.put(x, ys[0], (74, 56, 104))
    return c, (w // 2 + 2, base - depth // 3)


# summits: where, how high, how far its ridges reach
SHAPES = [
    (210, [(-0.10, -0.05, 1.0, 0.86), (0.50, -0.12, 0.66, 0.52), (-0.60, -0.02, 0.50, 0.42)], 0.46, 0.10),
    (196, [(0.16, -0.05, 1.0, 0.82), (-0.42, -0.14, 0.72, 0.56)], 0.48, 0.0),
    (224, [(-0.36, -0.10, 0.86, 0.62), (0.26, -0.02, 1.0, 0.72), (0.70, 0.06, 0.44, 0.32)], 0.42, 0.08),
    (150, [(0.0, -0.05, 1.0, 0.92)], 0.52, 0.0),
    (158, [(-0.16, -0.05, 1.0, 0.80), (0.52, 0.02, 0.56, 0.46)], 0.48, 0.0),
    (140, [(0.12, -0.05, 0.95, 0.86), (-0.55, 0.05, 0.45, 0.42)], 0.48, 0.0),
    (96, [(-0.05, -0.05, 0.95, 0.90)], 0.46, 0.0),
    (104, [(0.2, -0.05, 0.9, 0.76), (-0.45, 0.02, 0.6, 0.52)], 0.42, 0.0),
    (64, [(0.0, 0.0, 0.8, 0.92)], 0.42, 0.0),
    (72, [(-0.3, 0.0, 0.7, 0.66), (0.4, 0.05, 0.55, 0.56)], 0.40, 0.0),
]


def draw(sheet):
    for k, (w, summits, high, snow) in enumerate(SHAPES):
        sheet.add(f"range{k}", *mountain(101 + k * 17, w, summits, high, snow))
