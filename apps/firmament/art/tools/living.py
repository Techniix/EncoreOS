"""
Firmament art: the lively world (living.png). Homes of the Orcs, Ogres,
Skyborn and Merfolk; mills, barns, taverns, smokehouses, healers' houses
and monuments; what grows in the newer countries; their animals; fishing
boats. 16 art pixels make one tile, light from the upper left.

Copyright (c) 2026 Techniix
SPDX-License-Identifier: MIT
"""
import math
import random
from pixel import Canvas, ramp, shade, rgb, hsh, OUTLINE, TEAM, GOD, WINDOW
import buildings as B
import nature as N
import creatures as C


def lit(nx, ny, n=4):
    v = -(nx * 0.6 + ny * 0.75) * 0.55 + 0.45
    return max(0, min(n - 1, int(v * n)))


# ------------------------------------------------------------------ homes

def tusk(c, x, y, h, lean, base=0xe8dcc0):
    t = ramp(base, 4)
    for k in range(h):
        f = k / h
        xx = x + lean * f * f * h * 0.6
        c.put(xx, y - k, t[3 if f > 0.5 else 2])
        if f < 0.6:
            c.put(xx + 1, y - k, t[1])


def home_orc(size):
    """hides stretched over ribs, tusks at the door, red paint"""
    rx, h = ((10, 15), (14, 17), (20, 23))[size]
    c = Canvas(rx * 2 + 20, h + 26)
    cx, yb = c.w // 2 - 1, c.h - 3
    hide = ramp(0x9a6a44, 4)
    for y in range(yb - h, yb + 1):
        f = (yb - y) / h
        half = rx * math.sqrt(max(0, 1 - f ** 2.2))
        for x in range(int(cx - half), int(cx + half) + 1):
            nx = (x - cx) / max(1, half)
            i = lit(nx, 0.35 - f)
            seam = (int((nx + 1) * 3.5 + 0.2) != int((nx + 1) * 3.5 + 0.2 - 1 / max(1, half) * 3.5))
            c.put(x, y, shade(hide[i], 0.7) if seam else shade(hide[i], 0.92) if hsh(x // 2, y // 2) % 7 == 0 else hide[i])
    # a painted band
    for x in range(cx - rx, cx + rx + 1):
        y = yb - h // 2 + (x - cx) ** 2 // (rx * 4)
        if c.solid(x, y) and (x // 2) % 3 != 2:
            c.put(x, y, TEAM(210 if x < cx else 160))
            c.put(x, y + 1, TEAM(170 if x < cx else 130))
    # ribs crossing over the top
    for s in (-1, 1):
        for k in range(8 + size * 2):
            c.put(cx + s * (k - 3) * 0.7, yb - h - k + 4, (222, 208, 176) if s < 0 else (170, 150, 120))
    dw, dh = 3 + size, 7 + size * 2
    for y in range(yb - dh, yb + 1):
        w2 = dw // 2 + (y - yb + dh) // 5
        c.hline(cx - w2, cx + w2, y, (38, 22, 16))
    tusk(c, cx - dw // 2 - 3, yb, 8 + size * 3, 0.5)
    tusk(c, cx + dw // 2 + 2, yb, 8 + size * 3, -0.5)
    if size == 2:
        for s in (-1, 1):                              # skulls on poles
            c.vline(cx + s * 14, yb - 14, yb, (96, 64, 40))
            c.rect(cx + s * 14 - 1, yb - 17, cx + s * 14 + 1, yb - 14, (232, 224, 204))
            c.put(cx + s * 14 - 1, yb - 15, (30, 20, 20))
            c.put(cx + s * 14 + 1, yb - 15, (30, 20, 20))
        B.flag(c, cx, yb - h - 17, 10)
    c.outline(OUTLINE)
    return c, (cx, yb)


def boulder(c, cx, cy, rx, ry, base, seed):
    t = ramp(base, 5)
    c.ellipse(cx, cy, rx, ry, lambda nx, ny, x, y: t[max(0, min(4, lit(nx, ny, 5) + (hsh(x // 2, y // 2, seed) % 9 == 0) - (hsh(x, y, seed) % 11 == 0)))])


def home_ogre(size):
    """boulders put on top of each other, and grass on those"""
    s = (1.0, 1.25, 1.7)[size]
    c = Canvas(int(40 * s) + 8, int(34 * s) + 12)
    cx, yb = c.w // 2, c.h - 3
    boulder(c, cx - 10 * s, yb - 6 * s, 6.5 * s, 6.5 * s, 0x8c8880, 1)
    boulder(c, cx + 10 * s, yb - 6 * s, 6.5 * s, 6.5 * s, 0x7e7a76, 2)
    boulder(c, cx, yb - 9 * s, 8 * s, 8 * s, 0x86827a, 3)
    # the lintel, and its turf
    boulder(c, cx, yb - 15 * s, 14 * s, 5 * s, 0x94908a, 4)
    g = ramp(0x6a8a3e, 4)
    c.ellipse(cx, yb - 18 * s, 13 * s, 3.6 * s, lambda nx, ny, x, y: g[lit(nx, ny)])
    for x in range(int(cx - 12 * s), int(cx + 12 * s)):
        if hsh(x, 5) % 3 == 0:
            c.vline(x, int(yb - 15.5 * s), int(yb - 15.5 * s) + hsh(x, 6) % 3, g[1])
    dw, dh = int(5 * s), int(11 * s)
    for y in range(yb - dh, yb + 1):
        for x in range(cx - dw // 2, cx + dw // 2 + 1):
            c.put(x, y, (32, 26, 24) if y > yb - dh or abs(x - cx) < dw // 2 else (60, 54, 50))
    c.put(cx + 1, yb - 3, (255, 170, 70), 254)
    c.put(cx, yb - 2, (255, 210, 110), 254)
    for x in range(cx - 3, cx + 4):                    # a cloth over the door
        c.put(x, yb - dh - 1, TEAM(210 if x < cx else 160))
        if x % 2:
            c.put(x, yb - dh, TEAM(150))
    if size == 2:
        B.flag(c, cx + 2, int(yb - 21 * s) - 9, 10)
        for k in range(3):                             # a great cauldron of supper
            c.hline(cx - 21, cx - 14, yb - 2 - k, (52, 50, 56))
        c.hline(cx - 21, cx - 14, yb - 5, (190, 120, 60))
    c.outline(OUTLINE)
    return c, (cx, yb)


def home_sky(size):
    """a nest on a tall pole, sails to turn it into the wind"""
    r, h = ((8, 18), (10, 22), (14, 30))[size]
    c = Canvas(r * 2 + 26, h + r + 24)
    cx, yb = c.w // 2, c.h - 3
    wood = ramp(0xb09a7a, 4)
    for s in (-1, 0, 1) if size else (0,):
        for k in range(h):
            x = cx + s * (r - 3) * (1 - k / h * 0.6)
            c.put(x, yb - k, wood[2])
            c.put(x + 1, yb - k, wood[0])
    if size:
        for k in range(4, h - 4, 6):
            c.line(cx - (r - 4) + k // 5, yb - k, cx + (r - 4) - k // 5, yb - k - 3, wood[1])
    y0 = yb - h
    t = ramp(0xc8b48e, 4)
    for y in range(y0 - 5, y0 + 5):                    # the basket
        half = r * math.sqrt(max(0, 1 - ((y - y0 + 5) / 10) ** 2)) + 0.5
        for x in range(int(cx - half), int(cx + half) + 1):
            i = 3 if x < cx - half * 0.4 else 2 if x < cx + half * 0.3 else 1
            c.put(x, y, shade(t[i], 0.75) if (x + y) % 4 == 0 or (x - y) % 5 == 0 else t[i])
    roof = ramp(0xe8f0f8, 4)                           # the canopy
    for k in range(r + 3):
        half = (k * (r + 2)) / (r + 3)
        for x in range(int(cx - half), int(cx + half) + 1):
            stripe = ((x - cx) * 6 // max(1, int(half) + 1)) % 2
            c.put(x, y0 - 6 - r - 2 + k + 1, TEAM(220 if x < cx else 160) if stripe else roof[3 if x < cx else 1])
    c.rect(cx - 2, y0 - 5, cx + 1, y0 - 1, (70, 60, 70))
    c.put(cx, y0 - 3, WINDOW)
    for s in (-1, 1):                                  # sails
        for k in range(6 + size * 2):
            for j in range(4 + size - k // 3):
                c.put(cx + s * (r + 1 + k), y0 - 4 - k // 2 + j, (244, 248, 255) if j else (190, 205, 225))
    for k in range(h - 2):                             # a rope ladder
        if k % 3 == 0 and not size:
            c.put(cx - 1, yb - k, wood[3])
            c.put(cx + 2, yb - k, wood[3])
    if size == 2:
        B.flag(c, cx, y0 - r - 18, 9)
    c.outline(OUTLINE)
    return c, (cx, yb)


def home_mer(size):
    """a great shell with a light in it, on a stand of coral"""
    s = (1.0, 1.3, 1.8)[size]
    c = Canvas(int(28 * s) + 10, int(27 * s) + 12)
    cx, yb = c.w // 2, c.h - 3
    co = ramp(0xe87a86, 4)
    for x0, h, seed in ((-11, 8, 1), (10, 10, 2), (-7, 5, 3), (13, 6, 4)):
        for k in range(int(h * s)):
            x = cx + x0 * s + math.sin(k * 0.8 + seed) * 1.4
            c.put(x, yb - k, co[2])
            c.put(x + 1, yb - k, co[1])
            if k % 4 == 3:
                c.put(x + (2 if seed % 2 else -1), yb - k - 1, co[3])
    sh = ramp(0xf4dcc0, 5)
    top = 23 * s
    for y in range(int(yb - top), yb + 1):             # a whorled cone, leaning back
        f = (yb - y) / top
        half = 9.5 * s * max(0.0, 1 - f) ** 0.8 + 0.6
        mid = cx + f * f * 5 * s
        for x in range(int(mid - half), int(mid + half) + 1):
            nx = (x - mid) / max(1, half)
            band = ((yb - y) + (x - mid) * 0.45) / (4.4 * s)
            i = max(0, min(4, int((0.75 - nx * 0.75) * 4)))
            fr = band - math.floor(band)
            col = sh[i]
            if fr < 0.22:
                col = shade(sh[i], 0.7)
            elif int(band) % 2 == 0 and hsh(x // 2, y // 2) % 3 == 0:
                col = (222, 130, 116) if nx < 0.2 else (178, 92, 92)
            c.put(x, y, col)
    # the mouth of it, warm inside
    c.ellipse(cx - 2 * s, yb - 5 * s, 4.2 * s, 5 * s, lambda nx, ny, x, y: (255, 206, 190) if nx * nx + ny * ny > 0.62 else (126, 56, 76) if ny < 0.1 else (90, 36, 60))
    c.put(cx - 2 * s, yb - 4 * s, (255, 244, 200), 254)
    c.put(cx - 2 * s + 1, yb - 4 * s, (255, 230, 170), 254)
    c.put(cx + 5 * s * 1.0, yb - top - 1, (255, 255, 255))
    for x in range(int(cx + 1 * s), int(cx + 8 * s)):  # a garland in the kingdom's colour
        y = yb - 11 * s + ((x - cx - 4 * s) ** 2) * 0.12 / s
        if c.solid(x, y):
            c.put(x, y, TEAM(210 if x % 2 else 160))
    if size == 2:
        B.flag(c, int(cx + 6 * s), int(yb - top) - 9, 9)
    c.outline(OUTLINE)
    return c, (cx, yb)


# ------------------------------------------------------- public buildings

def mill(frame):
    c = Canvas(44, 48)
    cx, yb = 21, 45
    for y in range(yb - 24, yb + 1):
        half = 5 + (y - (yb - 24)) * 3.4 / 24
        for x in range(int(cx - half), int(cx + half) + 1):
            nx = (x - cx) / half
            c.put(x, y, B.stone_px(x, y, 0xe4dcc8 if y < yb - 5 else 0xa09888, nx < 0.15))
    t = ramp(0x9a4a34, 4)
    for k in range(9):
        half = 1 + k * 0.8
        for x in range(int(cx - half), int(cx + half) + 1):
            c.put(x, yb - 33 + k, t[3 if x < cx - half * 0.3 else 2 if x < cx + half * 0.4 else 1])
    B.door(c, cx - 2, yb, 4, 6)
    B.window(c, cx - 1, yb - 14, 2, 2)
    hx, hy = cx, yb - 24
    for a in range(4):                                 # the sails
        an = a * math.pi / 2 + frame * math.pi / 8 + 0.2
        ux, uy = math.cos(an), math.sin(an)
        for k in range(1, 15):
            x, y = hx + ux * k, hy + uy * k
            if k > 3:
                for j in range(1, 5):
                    c.put(x - uy * j, y + ux * j, (246, 240, 224) if (k + j) % 4 else (206, 192, 164))
            c.put(x, y, (104, 70, 42))
    c.put(hx, hy, (60, 40, 26))
    c.put(hx + 1, hy, (60, 40, 26))
    for k in range(3):                                 # sacks
        c.rect(cx + 9 + k * 2 - (k == 2) * 3, yb - 2 - (k == 2) * 3, cx + 11 + k * 2 - (k == 2) * 3, yb - (k == 2) * 3, (214, 190, 140) if k % 2 else (190, 164, 116))
    c.outline(OUTLINE)
    return c, (cx, yb)


def barn():
    c = Canvas(48, 36)
    x, yb, fw, wh, depth = 5, 33, 18, 10, 16
    red = 0xa8483a
    wall = lambda px, py, l: B.plank_px(px, py, red, l, True)
    B.box(c, x, yb, fw, wh, depth, wall, lambda px, py, l: B.plank_px(px, py, red, False, True))
    B.gable(c, x, yb - wh, fw, 9, depth, 0x8a7a60, wall, lambda px, py, l: B.plank_px(px, py, 0x8a7a60, l))
    white = (236, 226, 206)
    c.rect(x + 5, yb - 8, x + 12, yb, (72, 40, 30))
    for k in range(9):
        c.put(x + 5 + k * 7 // 8, yb - 8 + k, white)
        c.put(x + 12 - k * 7 // 8, yb - 8 + k, white)
    c.hline(x + 4, x + 13, yb - 9, white)
    c.vline(x + 4, yb - 9, yb, white)
    c.vline(x + 13, yb - 9, yb, white)
    c.rect(x + 7, yb - 15, x + 10, yb - 13, (224, 186, 84))
    hay = ramp(0xd8b04a, 4)
    c.ellipse(x + fw + depth - 2, yb - 3, 5, 4, lambda nx, ny, px, py: hay[lit(nx, ny)] if hsh(px, py) % 4 else hay[1])
    c.outline(OUTLINE)
    return c, (x + fw // 2 + 6, yb)


def tavern():
    c = Canvas(50, 44)
    x, yb, fw, wh, depth = 5, 41, 20, 15, 14
    pl = 0xe6cf9c
    beam = lambda px, py, l: B.plank_px(px, py, B.TIMBER, l) if (px - x) % 9 == 0 or py in (yb - wh + 1, yb - 7) else ramp(pl, 4)[2 if l else 1]
    B.box(c, x, yb, fw, wh, depth, lambda px, py, l: B.stone_px(px, py, B.STONE, l) if py > yb - 6 else beam(px, py, l),
          lambda px, py, l: B.stone_px(px, py, B.STONE, False) if py > yb - 5 else beam(px, py, False))
    B.gable(c, x, yb - wh, fw, 10, depth, 0x4a6a8a, beam,
            lambda px, py, l: ramp(0x4a6a8a, 4)[2 if py % 3 else 1] if (px + (py // 3) * 2) % 4 else ramp(0x4a6a8a, 4)[1])
    B.door(c, x + 8, yb, 4, 7, 0x7a4a28)
    for wx in (x + 3, x + 15):
        B.window(c, wx, yb - 5, 2, 3)
        B.window(c, wx, yb - 12, 3, 3)
    B.window(c, x + fw + 5, yb - 9, 3, 3)
    c.hline(x + 13, x + 18, yb - 8, (90, 60, 36))      # the sign: a mug
    c.rect(x + 15, yb - 7, x + 17, yb - 5, (240, 190, 70))
    c.hline(x + 15, x + 17, yb - 7, (255, 250, 236))
    for bx in (x + fw + 2, x + fw + 6):                # barrels
        c.rect(bx, yb - 3, bx + 2, yb, (140, 92, 52))
        c.hline(bx, bx + 2, yb - 2, (92, 90, 92))
    ch = ramp(B.STONE, 3)
    c.rect(x + fw + 5, yb - wh - 13, x + fw + 7, yb - wh - 6, ch[1])
    c.outline(OUTLINE)
    return c, (x + fw // 2 + 4, yb)


def fishery():
    c = Canvas(48, 30)
    x, yb, fw, wh, depth = 14, 27, 13, 8, 10
    wall = lambda px, py, l: B.plank_px(px, py, 0x7a8a90, l, True)
    B.box(c, x, yb, fw, wh, depth, wall, lambda px, py, l: B.plank_px(px, py, 0x7a8a90, False, True))
    B.gable(c, x, yb - wh, fw, 7, depth, 0x5a4a40, wall, lambda px, py, l: B.plank_px(px, py, 0x5a4a40, l))
    B.door(c, x + 4, yb, 4, 6)
    for k in range(2):                                 # racks of drying fish
        rx = 2 + k * 0
        c.vline(rx, yb - 9, yb, (110, 78, 48))
        c.vline(rx + 10, yb - 9, yb, (110, 78, 48))
        c.hline(rx, rx + 10, yb - 9 + k * 4, (134, 98, 62))
        for f in range(3):
            fx = rx + 2 + f * 3
            c.vline(fx, yb - 8 + k * 4, yb - 6 + k * 4, (170, 196, 214) if (f + k) % 2 else (226, 170, 130))
            c.put(fx + 1, yb - 6 + k * 4, (120, 150, 176))
    c.rect(x + fw + 6, yb - 3, x + fw + 10, yb - 1, (130, 92, 56))
    c.hline(x + fw + 6, x + fw + 10, yb - 4, (180, 206, 220))
    c.outline(OUTLINE)
    return c, (x + 6, yb)


def healer():
    c = Canvas(40, 36)
    x, yb, fw, wh, depth = 5, 33, 14, 9, 10
    wall = lambda px, py, l: ramp(0xf0ead8, 4)[2 if l else 1] if (px - x) % 13 else B.plank_px(px, py, B.TIMBER, l, True)
    B.box(c, x, yb, fw, wh, depth, wall, lambda px, py, l: ramp(0xf0ead8, 4)[1 if px % 6 else 0])
    B.gable(c, x, yb - wh, fw, 9, depth, 0x5a8a5a, wall, lambda px, py, l: B.thatch_px(px, py, 0x5a8a5a, l))
    B.door(c, x + 2, yb, 3, 6, 0x4a7a5a)
    B.window(c, x + 8, yb - 6, 3, 3)
    c.ellipse(x + 7, yb - wh - 3, 2.6, 2.6, lambda nx, ny, px, py: (96, 176, 96))   # a leaf in a ring
    c.put(x + 7, yb - wh - 4, (230, 250, 220))
    c.put(x + 6, yb - wh - 3, (230, 250, 220))
    for k in range(5):                                 # beds of herbs
        px = x + fw + 1 + k * 2
        c.vline(px, yb - 2 - k % 2, yb, (70, 130, 60))
        c.put(px, yb - 3 - k % 2, ((180, 110, 200), (240, 220, 90), (240, 130, 150))[k % 3])
    c.outline(OUTLINE)
    return c, (x + fw // 2 + 2, yb)


def monument():
    """someone with a hand raised, on three steps; the town's colour round it"""
    c = Canvas(26, 38)
    cx, yb = 12, 35
    st = 0xb8b2a6
    for k, half in enumerate((10, 8, 6)):
        for y in range(yb - k * 2 - 1, yb - k * 2 + 1):
            for x in range(cx - half, cx + half + 1):
                c.put(x, y, B.stone_px(x, y, st, x < cx + 2))
    c.rect(cx - 3, yb - 13, cx + 3, yb - 6, ramp(st, 4)[2])
    c.vline(cx + 3, yb - 13, yb - 6, ramp(st, 4)[1])
    for x in range(cx - 3, cx + 4):
        c.put(x, yb - 10, TEAM(200 if x < cx + 1 else 150))
    b = ramp(0x7aa890, 4)                              # green with age
    for y in range(yb - 24, yb - 13):
        half = 2 + (y > yb - 17)
        for x in range(cx - half, cx + half + 1):
            c.put(x, y, b[3 if x < cx - half + 1 else 2 if x < cx + half else 1])
    c.rect(cx - 1, yb - 28, cx + 1, yb - 25, b[2])
    c.put(cx - 1, yb - 28, b[3])
    c.line(cx + 2, yb - 22, cx + 6, yb - 28, b[2])
    c.put(cx + 7, yb - 29, (255, 236, 150), 254)
    c.vline(cx - 3, yb - 23, yb - 17, b[2])
    c.outline(OUTLINE)
    return c, (cx, yb)


def wonder(done):
    """a great work: terraces, a colonnade, a dome with a god's light; the
    scaffold shows it half up"""
    c = Canvas(50, 60)
    cx, yb = 24, 56
    st, gold = 0xe6dcc8, ramp(0xe8b83c, 4)
    for k, (half, h) in enumerate(((20, 4), (17, 4))):
        y1 = yb - k * 4
        for y in range(y1 - h + 1, y1 + 1):
            for x in range(cx - half, cx + half + 1):
                c.put(x, y, B.stone_px(x, y, st, x < cx + 4))
    base = yb - 8
    for i in range(8):                                 # columns
        x = cx - 14 + i * 4
        for y in range(base - 13, base + 1):
            c.put(x, y, ramp(st, 4)[3])
            c.put(x + 1, y, ramp(st, 4)[1])
    for y in range(base - 13, base + 1):
        for x in range(cx - 14, cx + 16):
            if not c.solid(x, y):
                c.put(x, y, (66, 52, 60))
    c.rect(cx - 2, base - 9, cx + 2, base, (40, 28, 40))
    if not done:
        w = ramp(0x9a6a3c, 4)
        for x in (cx - 21, cx - 8, cx + 7, cx + 20):
            c.vline(x, yb - 36, yb, w[1])
        for y in (yb - 34, yb - 24, yb - 13):
            c.hline(cx - 22, cx + 21, y, w[2])
        for x0, y0 in ((cx - 21, yb - 24), (cx + 7, yb - 13)):
            c.line(x0, y0, x0 + 13, y0 - 10, w[3])
        for x in range(cx - 10, cx + 9):
            if hsh(x, 9) % 3:
                c.put(x, base - 14, ramp(st, 4)[2])
        c.rect(cx + 10, yb - 28, cx + 15, yb - 25, ramp(st, 4)[2])
        c.vline(cx + 12, yb - 34, yb - 29, (60, 50, 40))
    else:
        for y in range(base - 17, base - 13):
            for x in range(cx - 16, cx + 17):
                c.put(x, y, gold[2 if x < cx + 4 else 1] if y == base - 17 else B.stone_px(x, y, st, x < cx + 4))
        for x in range(cx - 12, cx + 13, 4):
            c.put(x, base - 15, GOD(230), 254)
        c.ellipse(cx, base - 17, 11, 13, lambda nx, ny, x, y: (gold[lit(nx, ny)] if (x - cx) % 5 else gold[max(0, lit(nx, ny) - 1)]) if ny < 0 else None)
        c.vline(cx, base - 36, base - 30, gold[3])
        for dx, dy, v in ((0, -38, 255), (-1, -37, 220), (1, -37, 220), (0, -36, 240), (0, -39, 200), (-2, -37, 150), (2, -37, 150)):
            c.put(cx + dx, base + dy, GOD(v), 254)
        for s in (-1, 1):
            c.vline(cx + s * 18, yb - 22, yb - 8, ramp(st, 4)[2])
            c.put(cx + s * 18, yb - 23, GOD(255), 254)
            c.put(cx + s * 18, yb - 24, GOD(200), 254)
            for y in range(yb - 20, yb - 13):
                c.put(cx + s * 18 + 1, y, TEAM(200))
                c.put(cx + s * 18 + 2, y, TEAM(160))
    c.outline(OUTLINE)
    return c, (cx, yb)


# ------------------------------------------------------------- what grows

def mushroom(seed, tall=True):
    rnd = random.Random(seed)
    c = Canvas(34, 38)
    cx, yb = 16, 35
    caps = (0xb8505a, 0x8a5aa0, 0x4a8a9a, 0xc8844a)
    cap = caps[seed % 4]
    for x0, h, r in (((0, 20, 10), (-9, 9, 5), (9, 7, 4)) if tall else ((0, 7, 4.4), (5, 4, 3)))[:3 if seed % 2 else 2]:
        h += rnd.randint(-2, 2)
        st = ramp(0xe4dac4, 4)
        w = 2 if r > 6 else 1
        for k in range(h):
            for x in range(-w, w + 1):
                c.put(cx + x0 + x, yb - k, st[3 if x < 0 else 2 if x == 0 else 0])
        t = ramp(cap, 5)
        y0 = yb - h
        c.ellipse(cx + x0, y0, r, r * 0.72, lambda nx, ny, x, y: t[lit(nx, ny, 5)] if ny < 0.3 else (st[1] if (x % 2) else st[0]) if ny < 0.62 else None)
        for _ in range(int(r)):
            a, d = rnd.uniform(math.pi, 2 * math.pi), rnd.uniform(0.2, 0.8)
            px, py = cx + x0 + math.cos(a) * d * r, y0 + math.sin(a) * d * r * 0.6
            c.put(px, py, (250, 240, 220))
            if r > 6:
                c.put(px + 1, py, (226, 210, 190))
        if tall and r > 6:
            for x in range(-int(r) + 2, int(r) - 1, 3):
                c.put(cx + x, y0 + 3, (160, 250, 220), 254)
    c.outline(OUTLINE)
    return c, (cx, yb)


def crystal(seed, big=True):
    rnd = random.Random(seed)
    c = Canvas(30, 36)
    cx, yb = 14, 33
    cols = ((0x7ad0f0, 0xd0a0f8), (0xb090f0, 0x80e0e8), (0x80e8d0, 0xa0b0ff))[seed % 3]
    parts = [(0, rnd.randint(17, 24), 3, 0.05), (-5, rnd.randint(9, 14), 2, -0.35), (5, rnd.randint(8, 13), 2, 0.4), (-2, 7, 2, -0.7), (3, 6, 1, 0.8)]
    for k, (x0, h, w, lean) in enumerate(parts if big else parts[3:]):
        t = ramp(cols[k % 2], 4)
        for j in range(h):
            half = w if j < h - w * 2 else (h - j) / 2
            x = cx + x0 + lean * j
            for xx in range(int(x - half), int(x + half) + 1):
                f = xx - x
                c.put(xx, yb - j, t[3] if f < -half * 0.3 else t[2] if f < half * 0.4 else t[0], 254 if f < -half * 0.3 and (j + k) % 5 == 0 else 255)
        c.put(cx + x0 + lean * (h - 1), yb - h, (255, 255, 255), 254)
    c.outline((50, 40, 80))
    return c, (cx, yb)


def mesa(seed):
    """a stump of red rock in bands"""
    rnd = random.Random(seed)
    w, h = rnd.randint(8, 14), rnd.randint(10, 20)
    c = Canvas(w * 2 + 10, h + 8)
    cx, yb = c.w // 2, c.h - 3
    bands = (0xc86a40, 0xa84e30, 0xe0a070, 0xb85a38, 0xd8885a)
    for k in range(h):
        half = w - k * w * 0.35 / h + math.sin(k * 0.9 + seed) * 0.8
        t = ramp(bands[(k // 3 + seed) % 5], 4)
        for x in range(int(cx - half), int(cx + half) + 1):
            nx = (x - cx) / half
            c.put(x, yb - k, t[3 if nx < -0.6 else 2 if nx < 0.25 else 1 if nx < 0.7 else 0])
    c.outline((60, 26, 18))
    return c, (cx, yb)


def reef(seed):
    c = Canvas(18, 14)
    rnd = random.Random(seed)
    for _ in range(4):
        x, col = rnd.randint(3, 14), (0xf08898, 0xf0b060, 0xb080d8, 0x70d8b0)[rnd.randint(0, 3)]
        t = ramp(col, 3)
        for k in range(rnd.randint(3, 8)):
            c.put(x + math.sin(k * 0.9 + x) * 1.2, 11 - k, t[2 if k % 2 else 1])
            if k == 4:
                c.put(x + 1.6, 11 - k, t[2])
    return c, (9, 12)


def lily(seed):
    c = Canvas(12, 7)
    g = ramp(0x5a9a4a, 3)
    c.ellipse(5, 4, 3.6, 2, lambda nx, ny, x, y: g[2 if nx < 0 else 1] if not (nx > 0.2 and abs(ny) < 0.3) else None)
    if seed % 2:
        c.put(5, 2, (250, 200, 226))
        c.put(4, 3, (240, 150, 196))
        c.put(6, 3, (240, 150, 196))
    return c, (5, 5)


def spruce(seed):
    """darker and taller than the pine; snow left on some"""
    c, foot = N.pine(seed, 0x2e5a4a, snow=seed % 3 == 0)
    return c, foot


# ----------------------------------------------------------------- animals

def lizard(f):
    c = Canvas(18, 9)
    t = ramp(0xc88a3a, 3)
    for x in range(1, 15):
        y = 5 + (1 if (x + f * 2) % 6 < 2 and x < 7 else 0)
        c.put(x, y, t[2 if x % 3 else 0])
        if 6 < x < 12:
            c.put(x, y - 1, t[2])
            c.put(x, y + 1, t[0])
    c.rect(13, 3, 15, 5, t[1])
    c.put(15, 3, (20, 20, 20))
    c.put(7 + f, 7, t[0])
    c.put(11 - f, 7, t[0])
    c.outline(OUTLINE)
    return c, (9, 8)


def turtle(f):
    c = Canvas(18, 12)
    s = ramp(0x6a8a4a, 4)
    c.ellipse(8, 6, 5.5, 4, lambda nx, ny, x, y: (s[0] if (x + y * 2) % 5 == 0 else s[lit(nx, ny)]) if ny < 0.45 else None)
    sk = (196, 176, 110)
    c.rect(14, 5 - f, 16, 7 - f, sk)
    c.put(16, 5 - f, (20, 20, 20))
    for x in (4 + f, 11 - f):
        c.rect(x, 8, x + 1, 9, sk)
    c.outline(OUTLINE)
    return c, (8, 10)


def snail(f):
    c = Canvas(20, 16)
    b = ramp(0xd8b888, 3)
    for x in range(2 - f, 17 + f):
        c.put(x, 13, b[1])
        c.put(x, 12, b[2])
    c.rect(14 + f, 8, 16 + f, 12, b[2])
    c.vline(15 + f, 5, 7, b[1])
    c.vline(17 + f, 6, 7, b[1])
    sh = ramp(0xa8608a, 4)
    c.ellipse(8, 8, 5.6, 5.4, lambda nx, ny, x, y: sh[0] if abs(math.hypot(nx, ny) * 2.6 + math.atan2(ny, nx) / 6.283) % 1 < 0.3 else sh[lit(nx, ny)])
    c.outline(OUTLINE)
    return c, (9, 14)


def squirrel(f):
    c = Canvas(14, 13)
    t = ramp(0xb8622a, 3)
    c.ellipse(8, 8, 2.4, 2.4, lambda nx, ny, x, y: t[1 if nx > 0 else 2])
    c.rect(9, 4 + f, 11, 6 + f, t[2])
    c.put(11, 4 + f, (20, 20, 20))
    c.put(9, 3 + f, t[1])
    for k in range(7):
        c.put(5 - (k > 2) + (k > 5), 9 - k, t[2])
        c.put(4 - (k > 2) + (k > 5), 9 - k, t[1])
    c.put(7, 11, t[0])
    c.put(10, 11, t[0])
    c.outline(OUTLINE)
    return c, (8, 12)


# ------------------------------------------------------------------- boats

def skiff(frame, fishing):
    """a small boat, one aboard; the net over the side when it fishes"""
    c = Canvas(30, 28)
    yb = 24
    w = ramp(0x8a5a34, 4)
    for y in range(4):
        x0, x1 = 4 + y, 24 - y
        for x in range(x0, x1 + 1):
            c.put(x, yb - 3 + y, w[3 if y == 0 else 2 if x < 14 else 1])
    c.put(3, yb - 4, w[3])
    c.put(25, yb - 4, w[3])
    sk = (232, 192, 150)
    bx = 9
    c.rect(bx, yb - 9, bx + 3, yb - 4, TEAM(200))
    c.vline(bx + 3, yb - 9, yb - 4, TEAM(150))
    c.rect(bx, yb - 13, bx + 3, yb - 10, sk)
    c.hline(bx - 1, bx + 4, yb - 13, (216, 184, 80))
    c.hline(bx, bx + 3, yb - 14, (232, 200, 96))
    c.put(bx + 3, yb - 11, (30, 24, 24))
    if fishing:
        for k in range(11):                            # a rod, and its line
            c.put(bx + 4 + k, yb - 8 - k * (6 + frame) // 11, (120, 88, 50))
        c.vline(bx + 14, yb - 13 - frame, yb + 1, (226, 230, 236))
        c.put(bx + 14, yb + 1, (230, 70, 50))
    else:
        c.vline(17, yb - 19, yb - 4, w[1])             # a little sail
        for k in range(12):
            for x in range(18, 18 + (12 - k) * 7 // 12 + 1 - frame):
                c.put(x, yb - 7 - k, (244, 236, 214) if (k // 3) % 2 else TEAM(210))
    c.outline(OUTLINE)
    return c, (14, yb)


def draw(sheet):
    for name, fn in (("orc", home_orc), ("ogre", home_ogre), ("sky", home_sky), ("mer", home_mer)):
        for i, k in enumerate(("hut", "house", "hall")):
            sheet.add(f"{k}_{name}", *fn(i))
    for f in range(4):
        sheet.add(f"mill{f}", *mill(f))
    sheet.add("barn", *barn())
    sheet.add("tavern", *tavern())
    sheet.add("fishery", *fishery())
    sheet.add("healer", *healer())
    sheet.add("monument", *monument())
    sheet.add("scaffold", *wonder(False))
    sheet.add("wonder", *wonder(True))
    leaves = (0xd8702a, 0xc8442c, 0xe0a030, 0xb85a28, 0xd88a34, 0xc83a34)
    for v in range(6):
        sheet.add(f"tree_boreal{v}", *spruce(40 + v))
        sheet.add(f"tree_autumn{v}", *N.broadleaf(60 + v, leaves[v], big=v % 3 == 0))
        sheet.add(f"tree_blossom{v}", *N.broadleaf(80 + v, (0xf0a0c0, 0xf4c0d4, 0xe88ab0, 0xf8dce4, 0xf0a0c0, 0xc8d070)[v], big=v % 3 == 1))
        sheet.add(f"tree_badlands{v}", *(mesa(v) if v < 4 else N.dead(v)))
        sheet.add(f"tree_fungal{v}", *mushroom(v))
        sheet.add(f"tree_crystal{v}", *crystal(v))
        sheet.add(f"tree_coral{v}", *N.palm(100 + v))
    for v in range(4):
        sheet.add(f"toadstool{v}", *mushroom(v, False))
        sheet.add(f"shard{v}", *crystal(v, False))
        sheet.add(f"reef{v}", *reef(v))
        sheet.add(f"lily{v}", *lily(v))
    quad = C.quadruped
    for f in range(2):
        sheet.add(f"creature_horse{f}", *quad(f, 0x9a5a34, (15, 7), (5, 5, 0x9a5a34), leg_len=6, tail=5, ears=0x4a2a1a))
        sheet.add(f"creature_goat{f}", *quad(f, 0xd8d0c0, (10, 6), (4, 4, 0xd8d0c0), leg_len=4, tail=1, horns=0x7a6a50))
        sheet.add(f"creature_elk{f}", *quad(f, 0x7a5238, (16, 9), (5, 5, 0x6a4630), leg_len=6, tail=1, horns=0xd0b890))
        sheet.add(f"creature_lizard{f}", *lizard(f))
        sheet.add(f"creature_turtle{f}", *turtle(f))
        sheet.add(f"creature_snail{f}", *snail(f))
        sheet.add(f"creature_squirrel{f}", *squirrel(f))
        sheet.add(f"skiff{f}", *skiff(f, False))
        sheet.add(f"skiff_fish{f}", *skiff(f, True))
