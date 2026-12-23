"""
Firmament art: the pantheon (pantheon.png): the gods' portraits, their
wards, the rifts, relics and the marks of the world's events, and the
homes of the peoples who do not build as the Folk do.

Wards stand on a tile and a half; GOD() pixels take the colour of the god
they belong to, and on rifts the colour of what comes through.

Copyright (c) 2026 Techniix
SPDX-License-Identifier: MIT
"""
import math

from pixel import Canvas, ramp, shade, rgb, hsh, mixc, OUTLINE, TEAM, GOD, WINDOW
from buildings import (stone_px, plank_px, thatch_px, box, gable, door, window, flag, STONE, WOOD, TIMBER, THATCH,
                       TILE_RED, PLASTER)

W, H, CX, YB = 30, 40, 14, 37


def lit(nx, ny):
    v = nx * -0.6 + ny * -0.8
    return 3 if v > 0.55 else 2 if v > 0.05 else 1 if v > -0.45 else 0


def ball(c, cx, cy, rx, ry, base, alpha=255):
    t = ramp(base, 4) if not (isinstance(base, tuple) and (base[0], base[2]) == (1, 1)) else [GOD(120), GOD(170), GOD(215), GOD(255)]
    pts = []
    c.ellipse(cx, cy, rx, ry, lambda nx, ny, x, y: pts.append((x, y, t[lit(nx, ny)])))
    for x, y, col in pts:
        c.put(x, y, col, alpha)


def glowing(c, pts, a=254):
    for x, y, v in pts:
        c.put(x, y, GOD(v), a)


def plinth(c, w=7, h=4, base=STONE):
    for k in range(h):
        half = w - (k * 2) // h
        for x in range(CX - half, CX + half + 1):
            c.put(x, YB - k, stone_px(x, YB - k, base, x < CX + 1))
    # its god's colour, set in the front
    c.put(CX, YB - 1, GOD(230), 254)


def flame(c, cx, yb, h, w):
    for i in range(h):
        f = i / max(1, h - 1)
        half = w * math.sin(math.pi * min(1, 0.25 + f * 0.8)) * (1 - f * 0.4)
        for x in range(int(round(cx - half)), int(round(cx + half)) + 1):
            hot = abs(x - cx) < half * 0.5 and f < 0.7
            c.put(x, yb - i, (255, 240, 170) if hot else (255, 170, 50) if f < 0.6 else (235, 90, 30), 254)


# --------------------------------------------------------------- wards

def w_tide_pool():
    c = Canvas(W, H)
    for y in range(YB - 7, YB + 2):
        for x in range(1, 28):
            nx, ny = (x + 0.5 - 14.5) / 13, (y + 0.5 - (YB - 3)) / 4.6
            d = nx * nx + ny * ny
            if d <= 1:
                rim = d > 0.62
                wt = ramp(0x3aa0d0, 4)
                c.put(x, y, stone_px(x, y, STONE, ny < 0) if rim else wt[3 if (x + y * 3) % 7 == 0 else 2 if ny < 0 else 1], 255)
    for x, h in ((9, 6), (15, 10), (20, 5)):
        for k in range(h):
            c.put(x, YB - 5 - k, (200, 240, 255), 254)
        c.put(x - 1, YB - 5 - h + 1, (150, 215, 245), 254)
        c.put(x + 1, YB - 5 - h + 1, (150, 215, 245), 254)
    glowing(c, [(14, YB, 255), (13, YB, 200), (15, YB, 200)])
    return c


def w_maelstrom():
    c = Canvas(W, H)
    wt = ramp(0x2a78b8, 4)
    for y in range(YB - 11, YB + 2):
        for x in range(0, 29):
            nx, ny = (x + 0.5 - 14.5) / 14, (y + 0.5 - (YB - 4.5)) / 6.4
            d = math.hypot(nx, ny)
            if d <= 1:
                a = math.atan2(ny, nx) * 3 + d * 11
                i = 3 if math.sin(a) > 0.75 else 2 if math.sin(a) > 0 else 1
                col = wt[i] if d > 0.25 else (14, 26, 50)
                if math.sin(a) > 0.93 and d > 0.3:
                    col = (225, 245, 255)
                c.put(x, y, col)
    # three teeth of rock hold it
    for x0 in (2, 14, 25):
        h = 9 if x0 == 14 else 7
        by = YB + (1 if x0 == 14 else -3)
        for k in range(h):
            half = (h - k) * 0.35
            for x in range(int(x0 - half), int(x0 + half) + 1):
                c.put(x, by - k, stone_px(x, by - k, 0x6a7078, x <= x0))
    glowing(c, [(14, YB - 1, 255), (14, YB - 2, 220), (2, YB - 4, 220), (25, YB - 4, 220)])
    return c


def w_coral():
    c = Canvas(W, H)
    cols = (0xe0686a, 0xe8954a, 0xc860a0)
    for i, x0 in enumerate((4, 9, 14, 19, 24)):
        t = ramp(cols[i % 3], 4)
        h = 12 + (hsh(i, 3) % 8)
        for k in range(h):
            x = x0 + round(math.sin(k * 0.45 + i) * 1.4)
            w = 2 if k < h * 0.6 else 1
            for dx in range(-w, w + 1):
                c.put(x + dx, YB - k, t[2 if dx < 0 else 1 if dx < w else 0])
            if k > 4 and k % 4 == i % 4:
                for b in range(1, 5):
                    s = 1 if (k // 4 + i) % 2 else -1
                    c.put(x + s * (w + b), YB - k - b, t[2])
                    c.put(x + s * (w + b), YB - k - b + 1, t[1])
        c.put(x, YB - h, t[3])
        c.put(x - 1, YB - h, (255, 235, 220))
    for x in range(1, 28):
        c.put(x, YB, ramp(0xd8c088, 3)[1 if x % 3 else 0])
        c.put(x, YB + 1, ramp(0xd8c088, 3)[0])
    glowing(c, [(7, YB - 1, 230), (14, YB - 1, 255), (21, YB - 1, 230)])
    return c


def w_spire():
    c = Canvas(W, H)
    plinth(c, 6, 4)
    m = ramp(0x8a86a8, 4)
    for k in range(24):
        half = 3 - k * 2.4 / 24
        for x in range(int(round(CX - half)), int(round(CX + half)) + 1):
            c.put(x, YB - 4 - k, m[3 if x < CX - half * 0.3 else 2 if x <= CX else 1])
        if k in (6, 12, 18):
            for x in range(int(CX - half - 2), int(CX + half + 3)):
                c.put(x, YB - 4 - k, ramp(0xc8a050, 3)[2 if x < CX else 1])
    ball(c, CX + 0.5, YB - 30, 3.2, 3.2, GOD(230), 254)
    glowing(c, [(CX - 6, YB - 27, 255), (CX - 5, YB - 28, 255), (CX - 5, YB - 29, 230), (CX - 4, YB - 30, 230),
                (CX + 5, YB - 32, 255), (CX + 6, YB - 31, 255), (CX + 6, YB - 30, 230), (CX + 7, YB - 29, 230)])
    return c


def w_wind_gate():
    c = Canvas(W, H)
    t = ramp(0xb8c4cc, 4)
    for side in (4, 22):
        for k in range(24):
            for dx in range(4):
                c.put(side + dx, YB - k, stone_px(side + dx, YB - k, 0xb8c4cc, dx < 2))
    for x in range(1, 29):
        up = 2 if x in (1, 2, 27, 28) else 0
        for k in range(3):
            c.put(x, YB - 24 - k - up, t[3 - k])
    for x in range(5, 25):
        c.put(x, YB - 19, t[1])
    # wind, drawn as it passes
    for j, y in enumerate((YB - 15, YB - 10, YB - 5)):
        for x in range(9, 21):
            yy = y + round(math.sin(x * 0.7 + j * 2) * 1.5)
            c.put(x, yy, (235, 248, 255) if j != 1 else GOD(240), 254)
    c.put(14, YB - 25, GOD(255), 254)
    c.put(15, YB - 25, GOD(255), 254)
    return c


def w_conduit():
    c = Canvas(W, H)
    plinth(c, 8, 4, 0x8a8278)
    cu = ramp(0xc87840, 4)
    for ring in range(6):
        y = YB - 6 - ring * 3
        for x in range(CX - 5, CX + 6):
            nx = (x - CX) / 5.5
            c.put(x, y, cu[3 if nx < -0.4 else 2 if nx < 0.3 else 1])
            c.put(x, y + 1, cu[1 if nx < 0.3 else 0])
        for x in range(CX - 2, CX + 3):
            c.put(x, y - 1, ramp(0x4a4650, 3)[1])
    ball(c, CX + 0.5, YB - 26, 4, 3.4, 0xd8d8e4)
    glowing(c, [(CX - 2, YB - 27, 255), (CX, YB - 26, 255), (CX + 2, YB - 27, 230)])
    return c


def w_stones():
    c = Canvas(W, H)
    for x0, w, h, by in ((3, 5, 17, YB - 3), (21, 5, 15, YB - 3), (8, 6, 22, YB), (16, 6, 19, YB + 1)):
        for k in range(h):
            cut = 1 if k > h - 3 else 0
            for dx in range(cut, w - cut):
                c.put(x0 + dx, by - k, stone_px(x0 + dx, by - k, 0x8e8a80, dx < w // 2))
        for k in (5, 9, 13):
            if k < h - 3:
                c.put(x0 + w // 2, by - k, GOD(250), 254)
                c.put(x0 + w // 2 - (k % 2), by - k - 1, GOD(200), 254)
    g = ramp(0x6e9a3a, 3)
    for x in range(1, 28):
        if hsh(x, 5) % 3:
            c.put(x, YB + 1, g[1 + (x % 2)])
    return c


def w_bulwark():
    c = Canvas(W, H)
    for y in range(YB - 20, YB + 1):
        half = 12 if y > YB - 15 else 10
        for x in range(CX - half, CX + half + 1):
            c.put(x, y, stone_px(x, y, 0x9a9080, x < CX + 3))
    for x in range(CX - 12, CX + 13):
        if ((x - CX + 12) // 4) % 2 == 0:
            for k in range(3):
                c.put(x, YB - 21 - k, ramp(0x9a9080, 4)[3 - k])
    ir = ramp(0x5a606a, 4)
    for y in (YB - 4, YB - 15):
        for x in range(CX - 12, CX + 13):
            c.put(x, y, ir[2 if x % 4 else 3])
    # a shield with the god's colour
    for y in range(9):
        half = 4 if y < 5 else 8 - y
        for x in range(CX - half, CX + half + 1):
            edge = abs(x - CX) == half or y == 0
            c.put(x, YB - 14 + y, ir[3] if edge else GOD(235 if x < CX else 180), 255 if edge else 254)
    return c


def w_drum():
    c = Canvas(W, H)
    wd = ramp(0x8a4a2a, 4)
    for y in range(YB - 14, YB + 1):
        for x in range(CX - 10, CX + 11):
            nx = (x - CX) / 10.5
            if y == YB and abs(nx) > 0.8:
                continue
            c.put(x, y, wd[3 if nx < -0.5 else 2 if nx < 0.2 else 1 if nx < 0.7 else 0])
            if (x - CX) % 5 == (y - YB) // 3 % 5:
                c.put(x, y, (222, 200, 160))
    c.ellipse(CX + 0.5, YB - 14.5, 10.5, 3.6, lambda nx, ny, x, y: ramp(0xe8d8b0, 4)[2 if nx * nx + ny * ny < 0.75 else 1])
    c.ellipse(CX + 0.5, YB - 14.5, 4, 1.6, lambda nx, ny, x, y: None)
    glowing(c, [(CX + dx, YB - 15 + dy, 235) for dx in range(-3, 4) for dy in (0, 1) if abs(dx) + dy < 4])
    for s in (-1, 1):
        for k in range(9):
            c.put(CX + s * (4 + k), YB - 18 - k, ramp(0xb08850, 3)[1 + (s < 0)])
        ball(c, CX + s * 4 + 0.5, YB - 17.5, 1.8, 1.8, 0xd8c8a0)
    return c


def w_thorns():
    c = Canvas(W, H)
    v = ramp(0x4e7a30, 4)
    for i in range(6):
        x0 = 3 + i * 5
        h = 13 + hsh(i, 8) % 10
        for k in range(h):
            x = x0 + round(math.sin(k * 0.4 + i * 1.7) * 3)
            c.put(x, YB - k, v[2])
            c.put(x + 1, YB - k, v[1])
            if k % 3 == i % 3 and k > 2:
                s = 1 if k % 2 else -1
                c.put(x + (2 if s > 0 else -1), YB - k - 1, (214, 190, 150))
                c.put(x + (3 if s > 0 else -2), YB - k - 2, (236, 220, 190))
        if i % 2:
            glowing(c, [(x, YB - h, 255), (x + 1, YB - h, 230), (x, YB - h - 1, 230), (x + 1, YB - h + 1, 200)])
    for x in range(1, 28):
        if hsh(x, 2) % 4:
            c.put(x, YB + 1, v[hsh(x, 3) % 3])
    return c


def w_elder():
    c = Canvas(W, H)
    bark = ramp(0x7a5a3a, 4)
    for k in range(16):
        half = 3.2 - k * 0.09 + (2.5 if k < 2 else 1 if k < 4 else 0)
        for x in range(int(CX - half), int(CX + half) + 1):
            c.put(x, YB - k, bark[2 if x < CX - 1 else 1 if x < CX + 2 else 0])
    for cx, cy, rx, ry in ((8, 14, 7, 6), (21, 13, 7, 6), (14, 8, 9, 7), (14, 16, 8, 5)):
        t = ramp(0x5c9a48, 4)
        c.ellipse(cx, cy, rx, ry, lambda nx, ny, x, y: t[max(0, lit(nx, ny) - (hsh(x, y) % 4 == 0))])
    # a kind face in the bark, fruit of the god's light
    c.put(CX - 1, YB - 9, (40, 26, 16))
    c.put(CX + 2, YB - 9, (40, 26, 16))
    c.hline(CX - 1, CX + 1, YB - 6, (40, 26, 16))
    glowing(c, [(7, 15, 255), (20, 11, 255), (13, 6, 255), (24, 15, 230), (11, 18, 230), (17, 17, 230)])
    return c


def w_spores():
    c = Canvas(W, H)
    for x0, h, r, by in ((5, 8, 4, YB - 2), (23, 9, 4.5, YB - 2), (10, 13, 5.5, YB), (18, 7, 4, YB + 1)):
        st = ramp(0xe0d4bc, 4)
        for k in range(h):
            c.put(x0, by - k, st[2])
            c.put(x0 + 1, by - k, st[1])
            c.put(x0 - 1, by - k, st[3] if k < 2 else st[2])
        cap = ramp(0x8a5aa0, 4)
        c.ellipse(x0 + 0.5, by - h, r, r * 0.62, lambda nx, ny, x, y: cap[lit(nx, ny)] if ny < 0.45 else None)
        glowing(c, [(x0 - 2, by - h - 1, 240), (x0 + 1, by - h - 2, 255), (x0 + 2, by - h, 220)])
    for i in range(7):
        c.put(3 + (hsh(i, 1) % 24), YB - 16 - hsh(i, 2) % 10, GOD(200 + hsh(i, 3) % 50), 254)
    return c


def w_forge():
    c = Canvas(W, H)
    ir = ramp(0x4e4a50, 4)
    for s in (-1, 1):
        for k in range(12):
            c.put(CX + s * (4 + k // 3), YB - 11 + k, ir[2 if s < 0 else 1])
            c.put(CX + s * (4 + k // 3) + 1, YB - 11 + k, ir[1 if s < 0 else 0])
    c.vline(CX, YB - 11, YB, ir[1])
    for y in range(YB - 18, YB - 10):
        half = 9 - (y - (YB - 18)) * 0.7
        for x in range(int(CX - half), int(CX + half) + 1):
            c.put(x, y, ir[3 if x < CX - 4 else 2 if x < CX + 3 else 1])
    for x in range(CX - 9, CX + 10):
        c.put(x, YB - 18, ramp(0xd08038, 3)[2 if x < CX else 1])
    flame(c, CX, YB - 19, 14, 7)
    glowing(c, [(CX - 3, YB - 15, 255), (CX, YB - 14, 255), (CX + 3, YB - 15, 255)])
    return c


def w_sentinel():
    c = Canvas(W, H)
    m = ramp(0x7a808c, 4)

    def block(x0, y0, x1, y1):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                f = (x - x0) / max(1, x1 - x0)
                c.put(x, y, m[3 if y == y0 else 2 if f < 0.45 else 1 if f < 0.85 else 0])

    block(CX - 5, YB - 9, CX - 1, YB)
    block(CX + 1, YB - 9, CX + 5, YB)
    block(CX - 7, YB - 22, CX + 7, YB - 9)
    block(CX - 11, YB - 21, CX - 8, YB - 8)
    block(CX + 8, YB - 21, CX + 11, YB - 8)
    block(CX - 4, YB - 29, CX + 4, YB - 23)
    block(CX + 9, YB - 34, CX + 10, YB - 6)       # its great hammer
    block(CX + 5, YB - 36, CX + 14, YB - 31)
    c.hline(CX - 2, CX - 1, YB - 27, (255, 190, 70))
    c.hline(CX + 1, CX + 2, YB - 27, (255, 190, 70))
    for x in (CX - 2, CX - 1, CX + 1, CX + 2):
        c.put(x, YB - 27, (255, 200, 90), 254)
    glowing(c, [(CX + dx, YB - 16 + dy, 255 if abs(dx) + abs(dy) < 2 else 200) for dx in range(-2, 3) for dy in range(-2, 3) if abs(dx) + abs(dy) < 3])
    return c


def w_bellows():
    c = Canvas(W, H)
    plinth(c, 11, 3, 0x7a7068)
    le = ramp(0xa0603a, 4)
    for y in range(YB - 20, YB - 2):
        k = (y - (YB - 20)) / 17
        half = 4 + 7 * k
        fold = y % 4
        for x in range(int(CX - half), int(CX + half) + 1):
            nx = (x - CX) / half
            i = 3 if nx < -0.5 else 2 if nx < 0.3 else 1
            c.put(x, y, le[max(0, i - (2 if fold == 3 else 0))])
    for x in range(CX - 11, CX + 12):
        c.put(x, YB - 3, ramp(WOOD, 3)[2 if x < CX else 1])
        c.put(x, YB - 21 + abs(x - CX) // 9, ramp(WOOD, 3)[1]) if abs(x - CX) < 7 else None
    for k in range(7):
        c.put(CX - 1, YB - 22 - k, ramp(0x5a606a, 3)[2])
        c.put(CX, YB - 22 - k, ramp(0x5a606a, 3)[1])
        c.put(CX + 1, YB - 22 - k, ramp(0x5a606a, 3)[0])
    flame(c, CX, YB - 29, 6, 2.4)
    glowing(c, [(CX - 3, YB - 11, 255), (CX, YB - 11, 255), (CX + 3, YB - 11, 255)])
    return c


def w_lantern():
    c = Canvas(W, H)
    ir = ramp(0x4a4254, 4)
    plinth(c, 5, 3, 0x6a6472)
    c.vline(CX, YB - 32, YB - 3, ir[2])
    c.vline(CX + 1, YB - 32, YB - 3, ir[1])
    for k in range(7):
        c.put(CX + k, YB - 32 - (1 if 1 < k < 5 else 0), ir[2])
    x0 = CX + 3
    c.hline(x0, x0 + 6, YB - 29, ir[3])
    c.hline(x0, x0 + 6, YB - 18, ir[1])
    for y in range(YB - 28, YB - 18):
        for x in range(x0, x0 + 7):
            if x in (x0, x0 + 6):
                c.put(x, y, ir[2 if x == x0 else 0])
            else:
                d = math.hypot((x - x0 - 3) / 3, (y - (YB - 23)) / 5)
                c.put(x, y, GOD(255 if d < 0.5 else 210 if d < 0.9 else 130), 254)
    c.put(x0 + 3, YB - 30, ir[2])
    # wisps
    for x, y in ((6, 20), (4, 14), (8, 9)):
        glowing(c, [(x, y, 240), (x + 1, y - 1, 200), (x, y + 1, 180)])
    return c


def w_veil():
    c = Canvas(W, H)
    tm = ramp(0x4a3a4a, 4)
    for x0 in (3, 25):
        for k in range(28):
            c.put(x0, YB - k, tm[2])
            c.put(x0 + 1, YB - k, tm[1])
        c.put(x0, YB - 28, tm[3])
    c.hline(2, 27, YB - 27, tm[2])
    for x in range(5, 25):
        sag = 2 + round(2 * math.sin((x - 5) / 19 * math.pi))
        length = 21 + round(2.5 * math.sin(x * 0.9))
        for k in range(length):
            v = 90 + int(70 * (0.5 + 0.5 * math.sin(x * 0.8 + k * 0.12)))
            if k > length - 5 and hsh(x, k) % 3 == 0:
                continue
            c.put(x, YB - 26 + sag + k - 2, GOD(v), 254 if v > 130 else 255)
    for x, y in ((11, 22), (18, 22)):
        c.put(x, y, (250, 240, 255), 254)
        c.put(x + 1, y, (250, 240, 255), 254)
    return c


def w_well():
    c = Canvas(W, H)
    for y in range(YB - 9, YB + 2):
        for x in range(2, 27):
            c.put(x, y, stone_px(x, y, 0x5c5666, x < 14)) if ((x + 0.5 - 14.5) / 12.5) ** 2 + ((y - YB + 1) / 3.0) ** 2 <= 1 or 2 < x < 26 and y < YB else None
    c.ellipse(14.5, YB - 9, 12.5, 4.2, lambda nx, ny, x, y: ramp(0x7a7486, 4)[2] if nx * nx + ny * ny > 0.62 else (10, 6, 18))
    for i in range(5):
        a = i * 1.26 + 0.4
        x0, y0 = 14 + math.cos(a) * 6, YB - 9 + math.sin(a) * 2
        for k in range(9 + i % 3 * 3):
            x = x0 + math.sin(k * 0.6 + i * 2) * 2
            c.put(x, y0 - k, GOD(230 - k * 9), 254)
    glowing(c, [(12, YB - 9, 255), (17, YB - 9, 255)])
    return c


def w_mirror():
    c = Canvas(W, H)
    go = ramp(0xd8a838, 4)
    plinth(c, 6, 4, 0xc8bca0)
    for k in range(9):
        c.put(CX, YB - 4 - k, go[2])
        c.put(CX + 1, YB - 4 - k, go[1])
    for y in range(4, 28):
        for x in range(2, 28):
            d = math.hypot(x + 0.5 - 14.5, y + 0.5 - 15.5)
            if d <= 10.5:
                if d > 8.6:
                    c.put(x, y, go[3 if x + y < 26 else 1])
                else:
                    s = (x - y) % 11
                    c.put(x, y, (255, 255, 250) if s in (0, 1) else (206, 232, 246) if x + y < 30 else (150, 196, 226), 254)
    for a in range(8):
        x, y = 14.5 + math.cos(a * math.pi / 4) * 12.3, 15.5 + math.sin(a * math.pi / 4) * 12.3
        c.put(x, y, go[3])
    glowing(c, [(14, 15, 255), (15, 15, 255), (14, 16, 230), (15, 16, 230)])
    return c


def w_flame():
    c = Canvas(W, H)
    plinth(c, 7, 3, 0xd0c4a4)
    st = ramp(0xe0d4b4, 4)
    for k in range(9):
        half = 2 + (k > 6) * 3
        for x in range(CX - half, CX + half + 1):
            c.put(x, YB - 3 - k, st[3 if x < CX - 1 else 2 if x < CX + 1 else 1])
    for i in range(19):
        f = i / 18
        half = 6.5 * math.sin(math.pi * min(1, 0.2 + f * 0.85)) * (1 - f * 0.3)
        for x in range(int(round(CX - half)), int(round(CX + half)) + 1):
            d = abs(x - CX) / max(half, 0.5)
            c.put(x, YB - 13 - i, (255, 255, 240) if d < 0.35 and f < 0.75 else GOD(255) if d < 0.75 else (255, 214, 110), 254)
    return c


def w_halo():
    c = Canvas(W, H)
    m = ramp(0xe8e2d0, 4)
    plinth(c, 6, 4, 0xd8d0b8)
    # a robed statue, hands open
    for k in range(15):
        half = 4.5 - k * 0.16
        for x in range(int(CX - half), int(CX + half) + 1):
            c.put(x, YB - 4 - k, m[3 if x < CX - 1 else 2 if x < CX + 2 else 1] if (x + k // 3) % 4 else m[1])
    for s in (-1, 1):
        for k in range(6):
            c.put(CX + s * (4 + k), YB - 15 - k // 3, m[2 if s < 0 else 1])
            c.put(CX + s * (4 + k), YB - 14 - k // 3, m[1])
    ball(c, CX + 0.5, YB - 21, 2.8, 3, 0xe8e2d0)
    for a in range(40):
        x, y = CX + 0.5 + math.cos(a * math.pi / 20) * 8, YB - 27 + math.sin(a * math.pi / 20) * 3
        c.put(x, y, GOD(255 if y > YB - 28 else 200), 254)
    return c


def w_dice():
    c = Canvas(W, H)

    def die(x0, by, s, pips, base):
        t = ramp(base, 4)
        for y in range(s):
            for x in range(s):
                c.put(x0 + x, by - y, t[2])
        for k in range(s // 2):
            for x in range(s):
                c.put(x0 + x + k + 1, by - s - k, t[3])
            for y in range(s):
                c.put(x0 + s + k, by - y - k - 1, t[1])
        for px, py in pips:
            x, y = x0 + 1 + px * (s - 4) // 2, by - 1 - py * (s - 4) // 2
            for dx in range(2):
                for dy in range(2):
                    c.put(x + dx, y - dy, (30, 20, 30))
        for px in (1, 3):
            c.put(x0 + 2 + px * s // 4 + 1, by - s - 1, GOD(240), 254)

    die(2, YB, 13, [(0, 0), (2, 0), (1, 1), (0, 2), (2, 2)], 0xf0e8dc)
    die(15, YB - 1, 9, [(0, 0), (2, 2)], 0xe85a78)
    die(8, YB - 19, 8, [(1, 1)], 0xf0c848)
    return c


def w_pool():
    c = Canvas(W, H)
    for y in range(YB - 8, YB + 2):
        for x in range(0, 29):
            nx, ny = (x + 0.5 - 14.5) / 14, (y + 0.5 - (YB - 3)) / 5
            d = nx * nx + ny * ny
            if d <= 1:
                c.put(x, y, ramp(0xe0c8d8, 4)[3 if ny < -0.4 else 2 if (x // 3) % 2 else 1] if d > 0.6 else
                      ramp(0x48b0c0, 4)[3 if (x * 2 + y * 5) % 11 == 0 else 2 if ny < 0 else 1])
    for x, y in ((9, YB - 3), (15, YB - 5), (19, YB - 2), (13, YB - 1)):
        c.put(x, y, (255, 216, 90), 254)
        c.put(x + 1, y, (255, 236, 150), 254)
    # a jumping star
    for (dx, dy) in ((0, 0), (1, 0), (-1, 0), (0, 1), (0, -1), (2, 0), (-2, 0), (0, 2), (0, -2), (1, 1), (-1, -1), (1, -1), (-1, 1)):
        c.put(14 + dx, YB - 18 + dy, GOD(255 if abs(dx) + abs(dy) < 2 else 200), 254)
    for k in range(4):
        c.put(14 + k * 2 - 3, YB - 12 + (k % 2) * 2, GOD(180), 254)
    return c


def w_piper():
    c = Canvas(W, H)
    plinth(c, 6, 3)
    r = ramp(0xc84878, 4)
    y2 = ramp(0xe8c040, 4)
    for k in range(4, 12):                       # legs, one crossed over
        c.put(CX - 2, YB - k + 1, r[2])
        c.put(CX - 1, YB - k + 1, r[1])
        c.put(CX + 2 - (k > 7), YB - k + 1, y2[2])
        c.put(CX + 3 - (k > 7), YB - k + 1, y2[1])
    for k in range(11):
        half = 3.4 - abs(k - 3) * 0.12
        for x in range(int(CX - half), int(CX + half) + 1):
            c.put(x, YB - 11 - k, (r if (x + k // 4) % 4 < 2 else y2)[2 if x < CX + 1 else 1])
    ball(c, CX + 0.5, YB - 24, 3, 3, 0xe8c0a0)
    for k in range(6):                            # the cap, with a bell
        c.hline(CX - 3 + k // 2, CX + 3 - k // 3, YB - 26 - k, r[2] if k % 2 else y2[2])
    c.put(CX + 4, YB - 30, (255, 230, 120), 254)
    c.put(CX - 1, YB - 24, (40, 26, 30))
    c.put(CX + 1, YB - 24, (40, 26, 30))
    for k in range(9):                            # the pipe
        c.put(CX + 1 + k, YB - 22 + k // 3, ramp(0xb08040, 3)[2 if k % 3 else 0])
    for x, y in ((24, 14), (27, 9), (22, 6)):     # notes
        glowing(c, [(x, y, 255), (x - 1, y, 230), (x, y - 1, 230), (x, y - 2, 230), (x, y - 3, 230), (x + 1, y - 3, 200)])
    return c


WARDS = ("tide_pool", "maelstrom", "coral", "spire", "wind_gate", "conduit", "stones", "bulwark", "drum", "thorns",
         "elder", "spores", "forge", "sentinel", "bellows", "lantern", "veil", "well", "mirror", "flame", "halo", "dice",
         "pool", "piper")


# --------------------------------------------------------------- rifts

def rift(frame):
    """a crack hanging in the air, its edge in the colour of what is beyond"""
    c = Canvas(44, 60)
    pts = []
    for i in range(13):
        y = 4 + i * 4
        x = 22 + [0, 2, -2, 1, 4, 0, -4, -1, 3, 1, -2, 1, 0][i] + math.sin(i * 1.3 + frame * 1.57) * 1.2
        half = [0.4, 1.6, 3, 4.4, 6, 7, 7.4, 6.6, 5.4, 4, 2.8, 1.4, 0.4][i] * (1 + 0.1 * math.sin(frame * 1.57 + i))
        pts.append((x, y, half))
    for i in range(12):
        (x0, y0, h0), (x1, y1, h1) = pts[i], pts[i + 1]
        for k in range(4):
            f = k / 4
            y, x, h = int(y0 + k), x0 + (x1 - x0) * f, h0 + (h1 - h0) * f
            for xx in range(int(round(x - h - 2)), int(round(x + h + 2)) + 1):
                d = abs(xx + 0.5 - x)
                if d <= h * 0.62:
                    st = hsh(xx * 3 + frame, y, frame // 2) % 61
                    c.put(xx, y, (255, 255, 255) if st == 0 else (28, 10, 40) if (xx + y) % 5 else (52, 20, 74), 254)
                elif d <= h:
                    c.put(xx, y, GOD(255), 254)
                elif d <= h + 1.6:
                    c.put(xx, y, GOD(150), 254)
    # splinters
    for i in range(9):
        a = i * 2.4 + frame * 0.5
        r = 11 + (hsh(i, 4) % 7)
        x, y = 22 + math.cos(a) * r, 30 + math.sin(a) * r * 1.4
        glowing(c, [(x, y, 255), (x + 1, y, 180)])
    return c


# ------------------------------------------------------------- portraits

SKIN = {"tide": 0x8ac4c8, "storm": 0xb8b4d4, "stone": 0xa89680, "wild": 0xd8b088, "forge": 0x8a4a34, "shade": 0x8a7ca8,
        "dawn": 0xf0cc98, "dice": 0xf4d0c0}


def portrait(god):
    S = 48
    c = Canvas(S, S)
    aura = {"tide": 0x2a6aa8, "storm": 0x3a3468, "stone": 0x6a5238, "wild": 0x3a6a34, "forge": 0x7a2a14, "shade": 0x2a1a3a,
            "dawn": 0xe8a04a, "dice": 0x8a3a6a, "all": 0x2a2a4a}[god]
    a = ramp(aura, 5)
    for y in range(S):
        for x in range(S):
            d = math.hypot(x - 23.5, y - 20) / 34
            i = 4 if d < 0.35 else 3 if d < 0.55 else 2 if d < 0.75 else 1 if d < 0.95 else 0
            if god == "dawn" and int(math.degrees(math.atan2(y - 24, x - 23.5)) + 360) % 24 < 11:
                i = min(4, i + 1)
            if (x + y) % 2 and d % 0.2 > 0.17:
                i = max(0, i - 1)
            c.put(x, y, a[i])
    if god == "all":
        cols = (0x2878c8, 0x6e5abe, 0x8c6946, 0x46963c, 0xd75f1e, 0x5a326e, 0xebb932, 0xc8468c)
        for i, col in enumerate(cols):
            an = i * math.pi / 4 - math.pi / 2
            ball(c, 24 + math.cos(an) * 14, 24 + math.sin(an) * 14, 5, 5, col)
        ball(c, 24, 24, 6, 6, 0xf4f0e0)
        for k in range(8):
            an = k * math.pi / 4 - math.pi / 2
            c.line(24, 24, round(24 + math.cos(an) * 8), round(24 + math.sin(an) * 8), (255, 250, 220))
        return c
    sk = ramp(SKIN[god], 4)
    robe = ramp({"tide": 0x1e5a8a, "storm": 0x4a4a78, "stone": 0x7a6a54, "wild": 0x4a7a3a, "forge": 0x3a3a42, "shade": 0x3a2650,
                 "dawn": 0xf0e4c8, "dice": 0xc84878}[god], 4)
    broad = {"stone": 19, "forge": 18, "storm": 16}.get(god, 13)
    # hair behind
    hair = ramp({"tide": 0x2a8ab0, "storm": 0xe8ecf8, "stone": 0x6a6258, "wild": 0x8a3a1a, "forge": 0x2a1a14, "shade": 0x1a1224,
                 "dawn": 0xf8d060, "dice": 0xe8b030}[god], 4)
    if god in ("tide", "wild", "dawn", "shade"):
        for y in range(8, 44):
            half = 12 + (y - 8) * (0.12 if god != "wild" else 0.2)
            for x in range(int(24 - half), int(24 + half) + 1):
                wob = round(1.6 * math.sin(y * 0.55 + (x > 24) * 1.5))
                i = 2 if x < 24 else 1
                if (x + y // 3) % 5 == 0:
                    i -= 1
                c.put(x + wob, y, hair[max(0, i)])
    # shoulders
    for y in range(35, 48):
        half = min(23, broad - 5 + (y - 35) * 2.0)
        for x in range(int(24 - half), int(24 + half) + 1):
            f = (x - 24) / half
            i = 3 if f < -0.55 else 2 if f < 0.2 else 1
            if god in ("tide", "dawn", "shade", "dice") and (x * 2 + y) % 9 == 0:
                i = max(0, i - 1)
            c.put(x, y, robe[i])
    # neck and head
    nw = 6 if god in ("stone", "forge") else 4
    for y in range(29, 38):
        for x in range(24 - nw, 24 + nw):
            c.put(x, y, sk[1 if y < 34 else 2])
    hw, hh = (11, 11.5) if god in ("stone", "forge") else (9.4, 11.5)
    c.ellipse(24, 21, hw, hh, lambda nx, ny, x, y: sk[3 if lit(nx, ny) == 3 else 2 if nx < 0.45 else 1])
    if god in ("stone", "forge"):
        c.rect(15, 24, 32, 29, sk[2])
        c.vline(33, 22, 27, sk[1])
    # eyes and brow
    eye = {"tide": (210, 255, 255), "storm": (255, 255, 160), "stone": (255, 210, 120), "wild": (90, 160, 60), "forge": (255, 170, 50),
           "shade": (220, 160, 255), "dawn": (120, 80, 30), "dice": (60, 130, 90)}[god]
    em = 254 if god in ("tide", "storm", "stone", "forge", "shade") else 255
    for ex in (19, 27):
        c.hline(ex - 1, ex + 2, 19, sk[0])
        c.put(ex - 1, 20, (250, 250, 245))
        c.put(ex + 2, 20, (250, 250, 245))
        for dx in range(2):
            c.put(ex + dx, 20, eye, em)
            c.put(ex + dx, 21, eye if em == 254 else shade(eye, 0.7), em)
    c.vline(24, 21, 24, sk[1])
    c.put(25, 25, sk[0])
    c.put(23, 25, sk[1])
    mouth = shade(rgb(SKIN[god]), 0.5)
    c.hline(21, 26, 28, mouth)
    if god == "tide":
        # a fringe like a wave, a crown of coral and pearls
        for x in range(13, 36):
            top = 9 + round(2.5 * math.sin((x - 13) * 0.5))
            for y in range(top, 14 + round(2 * math.sin(x * 0.7))):
                c.put(x, y, hair[3 if y == top else 2 if x < 26 else 1])
        co = ramp(0xe8786a, 3)
        for x, h in ((16, 4), (20, 6), (24, 8), (28, 6), (32, 4)):
            c.vline(x, 10 - h, 9, co[1])
            c.put(x - 1, 10 - h + 1, co[2])
            c.put(x + 1, 10 - h + 2, co[0])
        for x in range(15, 34, 3):
            c.put(x, 10, (255, 250, 245))
        c.put(20, 29, mouth)
        for x, y in ((14, 24), (15, 26), (33, 24), (32, 26)):
            c.put(x, y, (190, 240, 240))
    elif god == "storm":
        # hair and beard of cloud, a bolt for a circlet
        for cx, cy, r in ((14, 12, 6), (20, 8, 6), (28, 8, 6), (34, 12, 6), (12, 18, 4), (36, 18, 4),
                          (18, 31, 5), (24, 34, 6), (30, 31, 5), (24, 39, 5)):
            c.ellipse(cx, cy, r, r * 0.8, lambda nx, ny, x, y: hair[lit(nx, ny)])
        c.hline(21, 27, 28, mouth)
        for x, y in ((25, 9), (24, 10), (23, 11), (24, 12), (25, 12), (24, 13), (23, 14), (22, 15)):
            c.put(x, y, (255, 240, 110), 254)
            c.put(x + 1, y, (255, 250, 200), 254)
        for ex in (18, 26):
            c.line(ex, 17, ex + 4, 18 if ex < 24 else 17, hair[2])
    elif god == "stone":
        # a face cut from the hill: cracks, moss, a beard in blocks
        for x0, y0, x1, y1 in ((16, 13, 20, 17), (31, 14, 29, 18), (32, 22, 30, 26)):
            c.line(x0, y0, x1, y1, sk[0])
        for y in range(28, 42):
            for x in range(16, 33):
                if abs(x - 24) < 9 - (y - 28) * 0.35:
                    c.put(x, y, stone_px(x, y, 0x7e766a, x < 25))
        c.hline(21, 27, 28, (60, 50, 40))
        g = ramp(0x6e9a3a, 3)
        for x in range(12, 37):
            top = 9 + hsh(x, 1) % 3
            for y in range(top, 12 + hsh(x, 2) % 3):
                c.put(x, y, g[hsh(x, y) % 3])
        for x, y in ((15, 8), (33, 8), (22, 7)):
            c.put(x, y, (250, 240, 150))
        c.hline(17, 21, 18, sk[0])
        c.hline(26, 31, 18, sk[0])
    elif god == "wild":
        # antlers, leaves, freckles
        an = ramp(0xc8a878, 3)
        for s in (-1, 1):
            c.line(24 + s * 6, 11, 24 + s * 11, 3, an[1])
            c.line(24 + s * 7, 11, 24 + s * 12, 3, an[2])
            c.line(24 + s * 10, 5, 24 + s * 16, 2, an[1])
            c.line(24 + s * 9, 8, 24 + s * 16, 8, an[1])
        for x in range(14, 35):
            for y in range(10, 14 + (x % 3)):
                c.put(x, y, hair[2 if x < 25 else 1])
        lf = ramp(0x5ca048, 3)
        for x in range(13, 36, 3):
            c.put(x, 11, lf[2])
            c.put(x + 1, 10, lf[1])
            c.put(x + 1, 11, lf[0])
        for x, y in ((18, 24), (20, 25), (29, 24), (27, 25), (31, 23)):
            c.put(x, y, sk[1])
        c.put(20, 27, mouth)
        c.put(27, 27, mouth)
    elif god == "forge":
        # bald, a beard of embers, iron collar
        for y in range(27, 43):
            for x in range(14, 35):
                if abs(x - 24) < 10 - max(0, y - 34) * 1.1 and not (y < 30 and 20 < x < 28):
                    h2 = hsh(x // 2, y // 2) % 5
                    c.put(x, y, (255, 170, 50) if h2 == 0 else (200, 70, 24) if h2 < 3 else (90, 30, 20), 254 if h2 == 0 else 255)
        c.hline(21, 27, 28, (40, 16, 10))
        ir = ramp(0x6a6e78, 4)
        for x in range(8, 41):
            for y in range(42, 46):
                c.put(x, y, ir[3 if y == 42 else 2 if x < 24 else 1])
        for x in range(10, 40, 5):
            c.put(x, 44, (255, 190, 90), 254)
        c.line(17, 17, 21, 18, (50, 22, 16))
        c.line(31, 17, 27, 18, (50, 22, 16))
        c.line(18, 13, 22, 11, sk[3])
        c.line(30, 12, 33, 17, (120, 60, 40))
    elif god == "shade":
        # a hood, only the lower face lit, a crescent
        for y in range(4, 44):
            for x in range(6, 43):
                d = math.hypot((x - 24) / 17, (y - 23) / 20)
                e = math.hypot((x - 24) / 9.6, (y - 23) / 12)
                if d <= 1 and e > 1:
                    c.put(x, y, robe[2 if x < 20 and e > 1.3 else 1 if x < 28 else 0])
        for y in range(10, 18):
            for x in range(15, 34):
                if c.get(x, y) and math.hypot((x - 24) / 9.6, (y - 23) / 12) <= 1:
                    c.put(x, y, shade(rgb(SKIN[god]), 0.35 + (y - 10) * 0.05))
        for k in range(-4, 5):
            c.put(24 + k, 7 + (abs(k) ** 2) // 6 - 1, (240, 230, 255), 254)
            if abs(k) < 3:
                c.put(24 + k, 7, (240, 230, 255), 254)
        c.put(20, 27, mouth)
    elif god == "dawn":
        # rays for a crown, a calm smile
        go = ramp(0xf0b828, 3)
        for k in range(9):
            an2 = math.pi + k * math.pi / 8
            x0, y0 = 24 + math.cos(an2) * 11, 16 + math.sin(an2) * 9
            x1, y1 = 24 + math.cos(an2) * (17 + (k % 2) * 3), 16 + math.sin(an2) * (13 + (k % 2) * 3)
            c.line(round(x0), round(y0), round(x1), round(y1), (255, 246, 190))
            c.line(round(x0) + 1, round(y0), round(x1), round(y1), go[1])
        for x in range(14, 35):
            half = abs(x - 24)
            for y in range(9 + half // 4, 14 + half // 3):
                c.put(x, y, hair[3 if x < 22 else 2])
        c.hline(14, 34, 14, go[2])
        c.put(24, 14, (255, 90, 70))
        c.put(20, 27, mouth)
        c.put(27, 27, mouth)
        c.put(17, 25, (246, 170, 130))
        c.put(30, 25, (246, 170, 130))
    elif god == "dice":
        # a grin, a two-coloured cap with bells, one eyebrow up
        for y in range(5, 15):
            for x in range(13, 36):
                if (x - 24) ** 2 / 130 + (y - 15) ** 2 / 95 <= 1:
                    c.put(x, y, ramp(0xc84878 if x < 24 else 0xe8c040, 4)[2 if (x < 20 or 24 <= x < 29) else 1])
        for s, col in ((-1, 0xc84878), (1, 0xe8c040)):
            for k in range(10):
                c.rect(24 + s * (9 + k) - 1, 9 - k // 3 + k * k // 14, 24 + s * (9 + k) + 1, 12 - k // 3 + k * k // 14, ramp(col, 4)[1 + (k % 3 == 0)])
            ball(c, 24 + s * 20, 16, 2, 2, 0xf8e070)
        c.hline(14, 34, 14, (250, 244, 230))
        c.hline(14, 34, 15, (214, 200, 180))
        c.line(18, 18, 21, 17, (90, 60, 20))
        c.line(27, 16, 30, 17, (90, 60, 20))
        c.hline(19, 28, 27, mouth)
        c.hline(20, 27, 28, (255, 255, 250))
        c.hline(21, 26, 29, mouth)
        c.put(18, 26, mouth)
        c.put(29, 26, mouth)
        for x in range(13, 36, 4):
            c.put(x, 38, (250, 240, 130))
            c.put(x + 1, 39, (250, 240, 130))
    return c


# --------------------------------------------------- relics, event marks

def relic(i):
    c = Canvas(20, 20)
    go, ir = ramp(0xe0b040, 4), ramp(0x6a6e7a, 4)
    if i == 0:      # lantern
        c.rect(6, 7, 13, 15, ir[1])
        c.rect(7, 8, 12, 14, (255, 220, 120))
        for y in range(8, 15):
            c.put(9, y, (255, 250, 220), 254)
            c.put(10, y, (255, 250, 220), 254)
        c.hline(5, 14, 6, ir[2])
        c.hline(5, 14, 16, ir[0])
        c.hline(8, 11, 4, ir[2])
        c.put(7, 5, ir[2])
        c.put(12, 5, ir[2])
    elif i == 1:    # anvil
        c.rect(3, 6, 16, 9, ir[2])
        c.hline(3, 16, 6, ir[3])
        c.rect(7, 10, 12, 13, ir[1])
        c.rect(5, 14, 14, 16, ir[1])
        c.put(1, 7, ir[2])
        c.put(2, 7, ir[2])
        c.put(10, 4, (255, 200, 90), 254)
    elif i == 2:    # chalice
        for y in range(4, 10):
            half = 5 - (y - 4) // 3
            c.hline(10 - half, 9 + half, y, go[2 if y > 4 else 3])
        c.vline(9, 10, 14, go[2])
        c.vline(10, 10, 14, go[1])
        c.hline(6, 13, 15, go[1])
        c.hline(6, 13, 4, (120, 200, 240))
    elif i == 3:    # mask
        c.ellipse(10, 10, 6.5, 7.5, lambda nx, ny, x, y: ramp(0xf0ece0, 4)[lit(nx, ny)])
        for x in (7, 12):
            c.hline(x - 1, x + 1, 8, (30, 20, 30))
        c.hline(7, 12, 13, (200, 50, 60))
        c.put(6, 12, (200, 50, 60))
        c.put(13, 12, (200, 50, 60))
    elif i == 4:    # crown
        for x in range(4, 16):
            top = 6 if (x - 4) % 4 in (0, 3) else 9
            for y in range(top, 15):
                c.put(x, y, go[3 if x < 8 else 2 if x < 12 else 1])
        for x in (6, 10, 14):
            c.put(x, 12, (210, 50, 70))
    elif i == 5:    # cracked bell
        for y in range(4, 15):
            half = 2 + (y - 4) * 0.42 + (1.4 if y > 12 else 0)
            for x in range(int(10 - half), int(10 + half)):
                c.put(x, y, go[3 if x < 8 else 2 if x < 11 else 1])
        c.line(12, 9, 10, 14, (60, 40, 20))
        c.rect(9, 15, 10, 16, ir[1])
    elif i == 6:    # compass
        c.ellipse(10, 10, 7.5, 7.5, lambda nx, ny, x, y: go[2] if nx * nx + ny * ny > 0.66 else (244, 240, 226))
        c.line(10, 10, 13, 5, (200, 40, 40))
        c.line(9, 10, 6, 14, (60, 70, 90))
    else:           # feather
        for k in range(14):
            x = 4 + k * 0.8
            h = 1 + 3 * math.sin(k / 13 * math.pi)
            for d in range(int(-h), int(h) + 1):
                c.put(x + d * 0.6, 16 - k + d * 0.5, (255, 220, 120) if d == 0 else (250, 140, 40) if abs(d) < 2 else (220, 60, 30), 254)
        c.line(2, 18, 5, 15, (240, 220, 180))
    c.outline(OUTLINE)
    return c


def mark(i):
    """what floats over the place of an event: star, oracle, festival, leviathan, eclipse"""
    c = Canvas(24, 24)
    if i == 0:
        for a in range(5):
            an = -math.pi / 2 + a * 2 * math.pi / 5
            c.poly([(12, 12), (12 + math.cos(an) * 10, 12 + math.sin(an) * 10),
                    (12 + math.cos(an + 0.63) * 4.6, 12 + math.sin(an + 0.63) * 4.6)], lambda x, y: (255, 224, 110))
            c.poly([(12, 12), (12 + math.cos(an) * 10, 12 + math.sin(an) * 10),
                    (12 + math.cos(an - 0.63) * 4.6, 12 + math.sin(an - 0.63) * 4.6)], lambda x, y: (240, 170, 50))
    elif i == 1:
        c.ellipse(12, 12, 10, 6, lambda nx, ny, x, y: (246, 242, 250) if nx * nx + ny * ny < 0.8 else (150, 110, 190))
        c.ellipse(12, 12, 4, 4, lambda nx, ny, x, y: (120, 70, 190))
        c.ellipse(12, 12, 2, 2, lambda nx, ny, x, y: (24, 12, 40))
        c.put(10, 10, (255, 255, 255))
    elif i == 2:
        for k, col in enumerate(((220, 60, 70), (240, 190, 60), (70, 150, 220))):
            c.poly([(3 + k * 6, 5), (9 + k * 6, 5), (6 + k * 6, 14)], lambda x, y: col)
        c.hline(1, 22, 4, (110, 80, 50))
        for x, y, col in ((5, 18, (240, 190, 60)), (11, 20, (220, 60, 70)), (17, 17, (70, 150, 220)), (20, 21, (240, 190, 60))):
            c.put(x, y, col)
            c.put(x + 1, y, col)
    elif i == 3:
        t = ramp(0x3a8a78, 4)
        for x0, h in ((5, 6), (12, 11), (19, 6)):
            c.ellipse(x0, 18, 3.6, h, lambda nx, ny, x, y: t[lit(nx, ny)] if y < 18 and nx * nx + ny * ny > 0.25 else None)
        c.hline(1, 22, 18, (120, 190, 220))
        c.hline(3, 20, 19, (80, 150, 200))
        c.put(13, 9, (255, 220, 90))
    else:
        c.ellipse(12, 12, 10, 10, lambda nx, ny, x, y: (255, 220, 130) if nx * nx + ny * ny > 0.8 else (18, 10, 28))
        for k in range(8):
            an = k * math.pi / 4
            c.put(12 + math.cos(an) * 11, 12 + math.sin(an) * 11, (255, 240, 190))
    c.outline(OUTLINE)
    return c


# ------------------------------------- the homes of the other peoples

def hut_sylvan():
    """a hollow in a living tree"""
    c = Canvas(28, 42)
    cx, yb = 13, 39
    b = ramp(0x7a5c3c, 4)
    for k in range(15):
        half = 6.5 + (3 if k < 1 else 1.5 if k < 3 else 0) - k * 0.1
        for x in range(int(cx - half), int(cx + half) + 1):
            c.put(x, yb - k, b[2 if x < cx - 1 else 1 if x < cx + 4 else 0] if (x * 3 + k) % 7 else b[0])
    door(c, cx - 2, yb, 5, 7, 0x3a2416)
    window(c, cx + 4, yb - 9, 2, 2)
    t = ramp(0x4e8a3e, 4)
    for x0, y0, rx, ry in ((7, 19, 7, 6), (20, 18, 7, 6), (13, 13, 10, 8)):
        c.ellipse(x0, y0, rx, ry, lambda nx, ny, x, y: t[max(0, lit(nx, ny) - (hsh(x, y) % 4 == 0))])
    for x, y in ((6, 17), (19, 14), (12, 9)):
        c.put(x, y, (250, 214, 120), 254)
    flag(c, cx, 1, 6)
    c.outline(OUTLINE)
    return c, (cx, yb)


def house_sylvan():
    """a long house of living wood under a roof of leaves"""
    c = Canvas(36, 34)
    x, yb, fw, wh = 5, 31, 22, 8
    box(c, x, yb, fw, wh, 5, lambda px, py, lt: plank_px(px, py, 0x8a6a44, lt, True), lambda px, py, lt: plank_px(px, py, 0x8a6a44, False, True))
    t = ramp(0x568a40, 4)
    for y in range(yb - 21, yb - 6):
        k = (y - (yb - 21)) / 14
        half = 5 + 12 * math.sqrt(k)
        for xx in range(int(x + 13 - half), int(x + 13 + half) + 1):
            f = (xx - x - 13) / half
            i = 3 if f < -0.4 and k < 0.6 else 2 if f < 0.3 else 1
            if (xx + (y // 2) * 3) % 5 == 0:
                i -= 1
            c.put(xx, y, t[max(0, i)])
    door(c, x + 9, yb, 4, 6)
    window(c, x + 3, yb - 5, 3, 2)
    window(c, x + 16, yb - 5, 3, 2)
    for px, py in ((x + 6, yb - 16), (x + 16, yb - 13), (x + 20, yb - 9)):
        c.put(px, py, (240, 120, 150))
        c.put(px + 1, py, (250, 170, 190))
    c.outline(OUTLINE)
    return c, (x + 13, yb)


def hut_stout():
    """a round door in a mound of stone"""
    c = Canvas(28, 30)
    cx, yb = 13, 26
    c.ellipse(cx + 0.5, yb, 12, 13, lambda nx, ny, x, y: stone_px(x, y, 0x9a948a, nx * -0.6 - ny * 0.8 > 0.1) if y <= yb else None)
    g = ramp(0x6e9a3a, 3)
    for x in range(cx - 10, cx + 11):
        top = yb - 13 * math.sqrt(max(0, 1 - ((x - cx) / 12) ** 2))
        for k in range(3 + hsh(x, 1) % 2):
            c.put(x, top + k, g[2 - k if k < 3 else 0])
    c.ellipse(cx - 2, yb - 4.5, 4.6, 5, lambda nx, ny, x, y: ramp(0x6a4428, 3)[0 if nx * nx + ny * ny > 0.7 else 1] if y <= yb else None)
    c.put(cx, yb - 4, (230, 190, 80))
    window(c, cx + 6, yb - 7, 2, 2)
    c.vline(cx + 7, 7, 13, ramp(STONE, 3)[2])
    c.vline(cx + 8, 7, 14, ramp(STONE, 3)[0])
    c.outline(OUTLINE)
    return c, (cx, yb)


def house_stout():
    """squared stone, a low roof of slate"""
    c = Canvas(36, 32)
    x, yb, fw, wh, d = 4, 30, 18, 11, 10
    f = lambda px, py, lt: stone_px(px, py, 0xa89e90, lt)
    box(c, x, yb, fw, wh, d, f, lambda px, py, lt: stone_px(px, py, 0xa89e90, False))
    gable(c, x, yb - wh, fw, 5, d, 0x5a6470, f, lambda px, py, lt: ramp(0x5a6470, 4)[2 if (px + (py // 2) * 2) % 4 else 1])
    door(c, x + 7, yb, 4, 6)
    window(c, x + 2, yb - 7, 3, 2)
    window(c, x + 13, yb - 7, 3, 2)
    window(c, x + fw + 4, yb - 9, 2, 2)
    for k in range(9):
        c.put(x + fw + 5, yb - wh - 5 - k, ramp(STONE, 3)[2])
        c.put(x + fw + 6, yb - wh - 5 - k, ramp(STONE, 3)[1])
    c.put(x + fw + 5, yb - wh - 14, (255, 160, 60), 254)
    c.hline(x + 1, x + fw - 2, yb - wh, (200, 170, 80))
    c.outline(OUTLINE)
    return c, (x + fw // 2 + 2, yb)


def hut_grim():
    """hides over bones"""
    c = Canvas(28, 34)
    cx, yb = 13, 31
    h = ramp(0x9a6a48, 4)
    for y in range(yb - 21, yb + 1):
        k = (y - (yb - 21)) / 21
        half = 1 + 10.5 * k
        for x in range(int(cx - half), int(cx + half) + 1):
            f = (x - cx) / max(half, 1)
            patch = hsh((x + y // 5) // 6, y // 7) % 3
            c.put(x, y, shade(h[2 if f < 0.1 else 1], 0.88 + patch * 0.12) if (x - cx) % 7 != round(k * 3) else h[0])
    bone = ramp(0xe8dcc0, 3)
    for s in (-1, 1):
        for k in range(7):
            c.put(cx + s * (k // 2 + 1), yb - 21 - k, bone[2 if s < 0 else 1])
    c.poly([(cx - 4, yb + 1), (cx, yb - 11), (cx + 4, yb + 1)], lambda x, y: (40, 20, 16))
    c.put(cx, yb - 3, (255, 150, 60), 254)
    c.put(cx - 1, yb - 2, (255, 110, 40), 254)
    c.rect(cx + 6, yb - 10, cx + 9, yb - 7, bone[2])
    c.put(cx + 7, yb - 9, (30, 20, 20))
    c.put(cx + 9, yb - 9, (30, 20, 20))
    c.outline(OUTLINE)
    return c, (cx, yb)


def house_grim():
    """dark timber, spikes, a red roof"""
    c = Canvas(36, 36)
    x, yb, fw, wh, d = 4, 33, 17, 9, 9
    f = lambda px, py, lt: plank_px(px, py, 0x5e4434, lt, True)
    box(c, x, yb, fw, wh, d, f, lambda px, py, lt: plank_px(px, py, 0x5e4434, False, True))
    gable(c, x, yb - wh, fw, 11, d, 0x8a3428, f, lambda px, py, lt: ramp(0x8a3428, 4)[2 if (py % 3) else 1] if (px + py) % 5 else ramp(0x8a3428, 4)[0])
    door(c, x + 6, yb, 5, 6, 0x2a1810, False)
    window(c, x + 2, yb - 5, 2, 2)
    window(c, x + 13, yb - 5, 2, 2)
    b = ramp(0xe8dcc0, 3)
    for px, py in ((x + 8, yb - wh - 14), (x + 8 + d, yb - wh - 18), (x - 2, yb - wh), (x + fw + 1, yb - wh)):
        for k in range(4):
            c.put(px, py - k, b[2 if k else 1])
    for k in range(3):
        c.vline(x + fw + 3 + k * 3, yb - 5 - k, yb - 1 - k, ramp(TIMBER, 3)[1])
        c.put(x + fw + 3 + k * 3, yb - 6 - k, b[2])
    c.outline(OUTLINE)
    return c, (x + fw // 2 + 2, yb)


def hall_of(kind):
    if kind == "sylvan":
        c = Canvas(48, 54)
        cx, yb = 22, 51
        b = ramp(0x7a5c3c, 4)
        for k in range(26):
            half = 11 + (5 if k < 1 else 3 if k < 3 else 1 if k < 5 else 0) - k * 0.12
            for x in range(int(cx - half), int(cx + half) + 1):
                c.put(x, yb - k, b[2 if x < cx - 3 else 1 if x < cx + 6 else 0] if (x * 2 + k // 2) % 7 else b[0])
        door(c, cx - 3, yb, 7, 9, 0x3a2416)
        for wx, wy in ((cx - 9, 14), (cx + 6, 13), (cx - 1, 20)):
            window(c, wx, yb - wy, 3, 3)
        t = ramp(0x4a8440, 4)
        for x0, y0, rx, ry in ((11, 23, 11, 8), (34, 22, 11, 8), (22, 13, 16, 11)):
            c.ellipse(x0, y0, rx, ry, lambda nx, ny, x, y: t[max(0, lit(nx, ny) - (hsh(x, y) % 4 == 0))])
        for x, y in ((9, 21), (33, 18), (22, 9), (15, 12), (28, 24)):
            c.put(x, y, (250, 214, 120), 254)
            c.put(x + 1, y, (255, 236, 170), 254)
        flag(c, cx, 1, 5)
        for bx in (cx - 6, cx + 6):
            for yy in range(6):
                c.put(bx, yb - 10 + yy, TEAM(210))
                c.put(bx + 1, yb - 10 + yy, TEAM(160))
        c.outline(OUTLINE)
        return c, (cx, yb)
    c = Canvas(50, 46)
    x, yb, fw, wh, d = 4, 43, 26, 14, 14
    if kind == "stout":
        f = lambda px, py, lt: stone_px(px, py, 0xb0a698, lt)
        roof, rh = 0x5a6470, 7
    else:
        f = lambda px, py, lt: plank_px(px, py, 0x5e4434, lt, True) if py < yb - 3 else stone_px(px, py, 0x6a625a, lt)
        roof, rh = 0x8a3428, 14
    box(c, x, yb, fw, wh, d, f, lambda px, py, lt: f(px, py, False))
    gable(c, x, yb - wh, fw, rh, d, roof, f, lambda px, py, lt: ramp(roof, 4)[2 if (py % 3) else 1] if (px + (py // 3) * 2) % 4 else ramp(roof, 4)[1])
    if kind == "stout":
        for sx in (x, x + fw - 5):                 # corner turrets
            for y in range(yb - wh - 7, yb + 1):
                for i in range(5):
                    c.put(sx + i, y, stone_px(sx + i, y, 0xb0a698, i < 2))
            for i in range(0, 5, 2):
                c.put(sx + i, yb - wh - 8, ramp(0xb0a698, 4)[3])
        c.hline(x + 5, x + fw - 6, yb - wh + 1, (210, 176, 84))
    else:
        b = ramp(0xe8dcc0, 3)
        for px, py in ((x - 1, yb - wh), (x + fw, yb - wh), (x + fw + d - 1, yb - wh - d // 2)):
            for k in range(7):
                c.put(px + (k * k // 14) * (-1 if px < x + 4 else 1), py - k, b[2 if k % 3 else 1])
        c.rect(x + fw // 2 - 2, yb - wh - 5, x + fw // 2 + 2, yb - wh - 2, b[2])
        c.put(x + fw // 2 - 1, yb - wh - 4, (30, 16, 16))
        c.put(x + fw // 2 + 1, yb - wh - 4, (30, 16, 16))
    door(c, x + fw // 2 - 3, yb, 6, 9, 0x4a3020)
    for wx in (x + 6 if kind == "stout" else x + 3, x + fw - 9 if kind == "stout" else x + fw - 6):
        window(c, wx, yb - 9, 3, 3)
    window(c, x + fw + 4, yb - 11, 2, 3)
    for bx in (x + fw // 2 - 6, x + fw // 2 + 5):
        for yy in range(6):
            c.put(bx, yb - 11 + yy, TEAM(210))
            c.put(bx + 1, yb - 11 + yy, TEAM(160))
    flag(c, x + fw // 2 + (0 if kind == "stout" else 3), yb - wh - rh - 9, 9)
    c.outline(OUTLINE)
    return c, (x + fw // 2 + 3, yb)


def draw(sheet):
    for n in WARDS:
        c = globals()["w_" + n]()
        c.outline(OUTLINE)
        sheet.add("ward_" + n, c, (CX, YB))
    for f in range(4):
        sheet.add(f"rift{f}", rift(f), (22, 54))
    for i, g in enumerate(("tide", "storm", "stone", "wild", "forge", "shade", "dawn", "dice", "all")):
        sheet.add(f"god{i + 1}", portrait(g), (0, 0), trim=False)
    for i in range(8):
        sheet.add(f"relic{i}", relic(i), (0, 0), trim=False)
    for i in range(5):
        sheet.add(f"mark{i}", mark(i), (12, 22), trim=False)
    sheet.add("hut_sylvan", *hut_sylvan())
    sheet.add("house_sylvan", *house_sylvan())
    sheet.add("hall_sylvan", *hall_of("sylvan"))
    sheet.add("hut_stout", *hut_stout())
    sheet.add("house_stout", *house_stout())
    sheet.add("hall_stout", *hall_of("stout"))
    sheet.add("hut_grim", *hut_grim())
    sheet.add("house_grim", *house_grim())
    sheet.add("hall_grim", *hall_of("grim"))
