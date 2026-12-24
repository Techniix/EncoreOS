"""
Grace & Dread art tools: a small pixel-art drawing kit.

Sprites are numpy RGBA arrays drawn shape by shape, then outlined and
shaded the way the concept pictures are: flat colour ramps lit from the
upper left, a dark warm outline, highlights on top edges.

Special colours the game recolours when it draws (render.c):
  TEAM(v)   R=255, B=255, G=v      -> the kingdom's colour at brightness v
  GOD(v)    R=1,   B=1,   G=v      -> the patron god's colour, glowing
  WINDOW    R=2,   G=2,   B=2      -> dark glass by day, lamplight by night
  alpha 254                        -> the pixel gives off its own light

Copyright (c) 2026 Techniix
SPDX-License-Identifier: MIT
"""
import numpy as np
from PIL import Image

OUTLINE = (40, 31, 22)


def rgb(h):
    return ((h >> 16) & 255, (h >> 8) & 255, h & 255)


def TEAM(v=200):
    return (255, max(20, min(248, int(v))), 255)


def GOD(v=220):
    return (1, max(4, min(255, int(v))), 1)


WINDOW = (2, 2, 2)


def mixc(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3))


def shade(c, f):
    """f > 1 lighter, < 1 darker (keeps hue, warms shadows a little)"""
    if c in (WINDOW,) or (c[0] == 255 and c[2] == 255) or (c[0] == 1 and c[2] == 1):
        if c[0] == 255:
            return (255, max(0, min(255, int(c[1] * f))), 255)
        if c[0] == 1:
            return (1, max(0, min(255, int(c[1] * f))), 1)
        return c
    if f < 1:
        warm = (60, 40, 70)
        out = mixc(c, warm, (1 - f) * 0.35)
        return tuple(max(0, min(255, int(out[i] * f))) for i in range(3))
    return tuple(max(0, min(255, int(c[i] + (255 - c[i]) * (f - 1) * 0.8))) for i in range(3))


def ramp(base, n=4):
    """a ramp of n tones from dark to light around a base colour"""
    if base == "team":                                 # the kingdom's colour
        return {3: [TEAM(130), TEAM(200), TEAM(238)], 4: [TEAM(104), TEAM(156), TEAM(208), TEAM(240)], 5: [TEAM(96), TEAM(134), TEAM(176), TEAM(212), TEAM(242)]}[n]
    b = rgb(base) if isinstance(base, int) else base
    fs = {3: [0.62, 1.0, 1.28], 4: [0.55, 0.78, 1.0, 1.25], 5: [0.5, 0.7, 0.86, 1.0, 1.25]}[n]
    return [shade(b, f) for f in fs]


class Canvas:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.a = np.zeros((h, w, 4), np.uint8)

    def put(self, x, y, c, alpha=255):
        x, y = int(x), int(y)
        if 0 <= x < self.w and 0 <= y < self.h:
            if isinstance(c, int):
                c = rgb(c)
            self.a[y, x, :3] = c[:3]
            self.a[y, x, 3] = alpha

    def get(self, x, y):
        if 0 <= x < self.w and 0 <= y < self.h and self.a[y, x, 3]:
            return tuple(int(v) for v in self.a[y, x, :3])
        return None

    def solid(self, x, y):
        x, y = int(x), int(y)
        return 0 <= x < self.w and 0 <= y < self.h and self.a[y, x, 3] > 0

    def rect(self, x0, y0, x1, y1, c):
        for y in range(int(y0), int(y1) + 1):
            for x in range(int(x0), int(x1) + 1):
                self.put(x, y, c)

    def hline(self, x0, x1, y, c):
        for x in range(int(min(x0, x1)), int(max(x0, x1)) + 1):
            self.put(x, y, c)

    def vline(self, x, y0, y1, c):
        for y in range(int(min(y0, y1)), int(max(y0, y1)) + 1):
            self.put(x, y, c)

    def line(self, x0, y0, x1, y1, c):
        n = max(abs(x1 - x0), abs(y1 - y0), 1)
        for i in range(n + 1):
            self.put(round(x0 + (x1 - x0) * i / n), round(y0 + (y1 - y0) * i / n), c)

    def ellipse(self, cx, cy, rx, ry, colour_fn):
        """colour_fn(nx, ny, x, y) -> colour or None; nx, ny in -1..1"""
        for y in range(int(cy - ry - 1), int(cy + ry + 2)):
            for x in range(int(cx - rx - 1), int(cx + rx + 2)):
                nx, ny = (x + 0.5 - cx) / max(rx, 0.5), (y + 0.5 - cy) / max(ry, 0.5)
                if nx * nx + ny * ny <= 1.0:
                    c = colour_fn(nx, ny, x, y)
                    if c is not None:
                        self.put(x, y, c)

    def poly(self, pts, colour_fn):
        xs = [p[0] for p in pts]
        ys = [p[1] for p in pts]
        for y in range(int(min(ys)), int(max(ys)) + 1):
            for x in range(int(min(xs)), int(max(xs)) + 1):
                if inside(pts, x + 0.5, y + 0.5):
                    c = colour_fn(x, y)
                    if c is not None:
                        self.put(x, y, c)

    def outline(self, colour=OUTLINE, only_outside=True):
        """a one-pixel dark line round the shape"""
        solid = self.a[:, :, 3] > 0
        pad = np.pad(solid, 1)
        near = pad[:-2, 1:-1] | pad[2:, 1:-1] | pad[1:-1, :-2] | pad[1:-1, 2:]
        edge = near & ~solid
        self.a[edge, :3] = colour
        self.a[edge, 3] = 255

    def inner_line(self, colour_fn):
        """darken the pixels of the shape that touch its border on the
        lower right (a second, softer edge inside the outline)"""
        solid = self.a[:, :, 3] > 0
        h, w = solid.shape
        out = self.a.copy()
        for y in range(h):
            for x in range(w):
                if not solid[y, x]:
                    continue
                if (y + 1 >= h or not solid[y + 1, x]) or (x + 1 >= w or not solid[y, x + 1]):
                    c = colour_fn(tuple(int(v) for v in self.a[y, x, :3]))
                    if c is not None:
                        out[y, x, :3] = c
        self.a = out

    def blit(self, other, ox, oy):
        for y in range(other.h):
            for x in range(other.w):
                if other.a[y, x, 3]:
                    tx, ty = ox + x, oy + y
                    if 0 <= tx < self.w and 0 <= ty < self.h:
                        self.a[ty, tx] = other.a[y, x]

    def flip(self):
        c = Canvas(self.w, self.h)
        c.a = self.a[:, ::-1].copy()
        return c

    def bbox(self):
        ys, xs = np.nonzero(self.a[:, :, 3])
        if len(xs) == 0:
            return (0, 0, 1, 1)
        return (int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1)


def inside(pts, x, y):
    n, c = len(pts), False
    j = n - 1
    for i in range(n):
        xi, yi = pts[i]
        xj, yj = pts[j]
        if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi + 1e-9) + xi:
            c = not c
        j = i
    return c


def hsh(*v):
    h = 2166136261
    for x in v:
        h = ((h ^ (int(x) & 0xffffffff)) * 16777619) & 0xffffffff
    h ^= h >> 13
    h = (h * 0x5bd1e995) & 0xffffffff
    return h ^ (h >> 15)


class Sheet:
    """packs sprites into one PNG and records them for sheets.txt"""

    def __init__(self, name, width=512):
        self.name, self.width = name, width
        self.items = []

    def add(self, name, canvas, foot=None, trim=True):
        x0, y0, x1, y1 = canvas.bbox() if trim else (0, 0, canvas.w, canvas.h)
        fx, fy = foot if foot else (canvas.w // 2, canvas.h - 1)
        sub = canvas.a[y0:y1, x0:x1]
        self.items.append((name, sub, fx - x0, fy - y0))

    def write(self, out_png, lines):
        x = y = rowh = 0
        placed = []
        for name, sub, fx, fy in self.items:
            h, w = sub.shape[:2]
            if x + w + 1 > self.width:
                x, y, rowh = 0, y + rowh + 1, 0
            placed.append((name, sub, x, y, fx, fy))
            x += w + 1
            rowh = max(rowh, h)
        height = max(1, y + rowh + 1)
        img = np.zeros((height, self.width, 4), np.uint8)
        for name, sub, px, py, fx, fy in placed:
            h, w = sub.shape[:2]
            img[py:py + h, px:px + w] = sub
            lines.append(f"{name} {self.name} {px} {py} {w} {h} {fx} {fy}")
        Image.fromarray(img, "RGBA").save(out_png)
