"""
Grace & Dread art: the towns of the eight peoples (towns.png). Homes in three
sizes and several designs each, halls and keeps, walls and gates, and what
stands on squares and shores. Roofs wear the kingdom's colour (TEAM).
16 art pixels make one tile, light from the upper left.

Copyright (c) 2026 Techniix
SPDX-License-Identifier: MIT
"""
import math
from pixel import Canvas, ramp, shade, rgb, hsh, OUTLINE, TEAM, GOD, WINDOW
import buildings as B

YB = 60


def tone(t, i):
    return t[max(0, min(len(t) - 1, i))]


# -------------------------------------------------------------- materials

class Mat:
    """what a people builds with"""
    def __init__(self, wall, roof, trim, base=None, wood=0x5a3a22, curve=0.0, rows=3, stoneish=False, leaf=False, patch=False, plank=False):
        self.wall, self.roof, self.trim, self.base, self.wood = wall, roof, trim, base, wood
        self.curve, self.rows, self.stoneish, self.leaf, self.patch, self.plank = curve, rows, stoneish, leaf, patch, plank

    def wall_px(self, x, y, i):
        """i: 0 dark .. 3 light"""
        t = ramp(self.wall, 4)
        if self.stoneish:
            course = y // 4
            if y % 4 == 3 or (x + course * 3) % 7 == 0:
                i -= 1
            elif hsh(x // 3, course) % 7 == 0:
                i += 1
        elif self.plank:
            if x % 4 == 3:
                i -= 1
            elif hsh(x // 4, y // 5) % 6 == 0:
                i += 1
        elif hsh(x, y) % 23 == 0:
            i -= 1
        return tone(t, i)

    def roof_px(self, x, y, v):
        """v: brightness 90..240; the kingdom's colour, in rows of tiles"""
        row = y % self.rows
        if row == self.rows - 1:
            v -= 34
        elif (x + (y // self.rows) * 2) % 4 == 0:
            v -= 14
        if hsh(x // 2, y // self.rows, 9) % 9 == 0:
            v += 12
        if self.patch and hsh(x // 5, y // 5, 4) % 6 == 0:
            return tone(ramp(0x8a6a48, 4), 2 if row else 1)
        if self.leaf and hsh(x, y, 3) % 11 == 0:
            return (122, 170, 84)
        return TEAM(max(60, min(245, v)))


FOLK = Mat(0xf0e4cc, None, 0x7a5030, 0xa8a094)
GRIM = Mat(0x8a6a4a, None, 0x4a3624, None, 0x32241a, patch=True, plank=True)


# ----------------------------------------------------------------- pieces

def wallbox(c, m, x0, x1, yb, h, timber=True):
    for y in range(yb - h + 1, yb + 1):
        for x in range(x0, x1 + 1):
            f = (x - x0) / max(1, x1 - x0)
            i = 3 if f < 0.25 else 2 if f < 0.72 else 1
            if y <= yb - h + 2:
                i -= 2                                 # in the eaves' shade
            if m.base and y > yb - 3:
                c.put(x, y, tone(ramp(m.base, 4), i - (1 if (x + y) % 5 == 0 else 0)))
            else:
                c.put(x, y, m.wall_px(x, y, i))
    if timber and not m.stoneish and not m.plank:
        t = ramp(m.trim, 3)
        c.vline(x0, yb - h + 1, yb, t[2])
        c.vline(x1, yb - h + 1, yb, t[0])
        if h > 11:
            c.hline(x0, x1, yb - h // 2, t[1])


def ridge(c, m, x0, x1, ye, h, inset):
    """a roof whose slope faces us: eave from x0 to x1 at ye"""
    for k in range(h + 1):
        f = k / h
        g = f + m.curve * f * (1 - f) * 1.4            # a swept roof
        a, b = x0 + inset * g, x1 - inset * g
        y = ye - k
        for x in range(int(round(a)), int(round(b)) + 1):
            s = (x - a) / max(1, b - a)
            v = 226 - int(s * 46) - (34 if k == 0 else 0) + (18 if k == h else 0)
            if s > 0.93:
                v -= 30
            c.put(x, y, m.roof_px(x, y, v))
    for x in range(int(round(x0 + inset)), int(round(x1 - inset)) + 1):
        c.put(x, ye - h - 1, TEAM(245 if x % 3 else 215))


def gable(c, m, cx, ye, half, h, win=True):
    """a gable end towards us, thick bargeboards in the roof's colour"""
    for k in range(h + 1):
        f = k / h
        w = half * (1 - f) * (1 - m.curve * f * 0.5)
        for x in range(int(round(cx - w)), int(round(cx + w)) + 1):
            c.put(x, ye - k, m.wall_px(x, ye - k, 3 if x < cx else 2))
        for j in range(3):
            c.put(round(cx - w) - 1 + j - 1, ye - k, TEAM(238 - j * 22))
            c.put(round(cx + w) + 1 - j + 1, ye - k, TEAM(120 + j * 18))
    c.put(cx, ye - h - 1, TEAM(245))
    c.put(cx + 1, ye - h - 1, TEAM(200))
    if win and half > 5:
        c.rect(cx - 1, ye - h // 2, cx, ye - h // 2 + 2, WINDOW)
        c.hline(cx - 2, cx + 1, ye - h // 2 + 3, tone(ramp(m.trim, 3), 1))


def pane(c, m, x, y, w=3, h=3):
    t = ramp(m.trim, 3)
    c.rect(x - 1, y - 1, x + w, y + h, t[1])
    c.rect(x, y, x + w - 1, y + h - 1, WINDOW)
    c.hline(x - 1, x + w, y + h, t[2])


def doorway(c, m, x, yb, w=4, h=7, round_top=False):
    t = ramp(m.trim, 3)
    c.rect(x - 1, yb - h, x + w, yb, t[1])
    if round_top:
        c.put(x - 1, yb - h, m.wall_px(x, yb, 2))
        c.put(x + w, yb - h, m.wall_px(x, yb, 2))
    d = ramp(m.wood, 3)
    c.rect(x, yb - h + 1, x + w - 1, yb, d[1])
    c.vline(x, yb - h + 1, yb, d[2])
    c.put(x + w - 2, yb - h // 2, (226, 190, 90))


def chimney(c, x, y0, y1, base=0xa09890):
    t = ramp(base, 4)
    for y in range(y0, y1 + 1):
        c.put(x, y, t[3])
        c.put(x + 1, y, t[2] if y % 3 else t[1])
        c.put(x + 2, y, t[1])
    c.hline(x - 1, x + 3, y0, t[2])


def turret(c, m, cx, yb, r, h, rh, cone=True, crenel=False):
    for y in range(yb - h, yb + 1):
        for x in range(cx - r, cx + r + 1):
            nx = (x - cx) / (r + 0.5)
            i = 3 if nx < -0.4 else 2 if nx < 0.25 else 1 if nx < 0.7 else 0
            base = 0xb8b0a4 if not m.stoneish else m.wall
            t = ramp(base, 4)
            if y % 4 == 3 or (x + (y // 4) * 3) % 6 == 0:
                i -= 1
            c.put(x, y, tone(t, i))
    if crenel:
        t = ramp(0xb8b0a4, 4)
        c.rect(cx - r - 1, yb - h - 1, cx + r + 1, yb - h, t[2])
        for x in range(cx - r - 1, cx + r + 2):
            if (x - cx + r + 1) % 4 < 2:
                c.put(x, yb - h - 2, t[3 if x < cx else 1])
                c.put(x, yb - h - 3, t[3 if x < cx else 1])
    if cone:
        for k in range(rh + 1):
            f = k / rh
            w = (r + 2) * (1 - f) * (1 - m.curve * f * 0.4)
            for x in range(int(round(cx - w)), int(round(cx + w)) + 1):
                s = (x - cx + w) / max(1, 2 * w)
                c.put(x, yb - h - 1 - k, m.roof_px(x, yb - h - k, 236 - int(s * 100) - (30 if k == 0 else 0)))
        c.put(cx, yb - h - rh - 2, (240, 206, 96))
    c.rect(cx - 1, yb - h + 4, cx, yb - h + 6, WINDOW)


def extras(c, m, x0, x1, yb, seed):
    """what stands about a house: pots, wood, herbs, a barrel"""
    k = seed % 4
    if m is GRIM:
        c.vline(x1 + 2, yb - 9, yb, (92, 64, 40))      # a pole with a lamp
        c.rect(x1 + 1, yb - 11, x1 + 3, yb - 9, (150, 240, 120))
        c.put(x1 + 2, yb - 10, (220, 255, 190), 254)
    elif k == 0:
        for j in range(4):                             # a flower bed
            c.put(x0 + 1 + j * 2, yb, (86, 140, 62))
            c.put(x0 + 1 + j * 2, yb - 1, ((236, 120, 130), (250, 220, 110), (240, 240, 250), (190, 130, 220))[(j + seed) % 4])
    elif k == 1:
        for j in range(3):                             # firewood
            c.rect(x1 + 1, yb - 1 - j * 2, x1 + 3, yb - j * 2, (146, 100, 58) if j % 2 else (122, 82, 48))
            c.put(x1 + 3, yb - j * 2, (220, 186, 130))
    elif k == 2:
        c.rect(x1 + 1, yb - 4, x1 + 3, yb, (150, 100, 58))
        c.hline(x1 + 1, x1 + 3, yb - 3, (92, 90, 92))


# ----------------------------------------------------- homes of four peoples

def hut_of(m, v):
    c = Canvas(48, 72)
    w = 15 if v == 0 else 18
    x0, x1 = 12, 12 + w
    if v == 0:
        wallbox(c, m, x0 + 1, x1 - 1, YB, 7)
        ridge(c, m, x0 - 2, x1 + 2, YB - 6, 10, 5)
        doorway(c, m, x0 + 6, YB, 3, 5)
    else:
        cx = (x0 + x1) // 2
        wallbox(c, m, x0 + 2, x1 - 2, YB, 7)
        gable(c, m, cx, YB - 6, 9, 12, False)
        doorway(c, m, cx - 1, YB, 3, 6)
    if v == 0:
        chimney(c, x1 - 4, YB - 20, YB - 14)
    extras(c, m, x0, x1, YB, v + 1)
    return c, ((x0 + x1) // 2, YB)


def house_of(m, v):
    c = Canvas(64, 80)
    if v == 0:                                         # long and low, one dormer
        x0, x1 = 12, 39
        chimney(c, x1 - 8, YB - 28, YB - 18)
        wallbox(c, m, x0, x1, YB, 10)
        ridge(c, m, x0 - 3, x1 + 3, YB - 9, 13, 5)
        gable(c, m, x0 + 8, YB - 11, 5, 8)
        doorway(c, m, x0 + 12, YB)
        pane(c, m, x0 + 4, YB - 6)
        pane(c, m, x0 + 20, YB - 6)
    elif v == 1:                                       # a gabled wing beside the main house
        x0, x1 = 12, 38
        chimney(c, x1 - 5, YB - 27, YB - 17)
        wallbox(c, m, x0 + 11, x1, YB - 1, 9)
        ridge(c, m, x0 + 9, x1 + 3, YB - 9, 12, 4)
        wallbox(c, m, x0, x0 + 13, YB, 11)
        gable(c, m, x0 + 6, YB - 10, 9, 14)
        doorway(c, m, x0 + 5, YB)
        pane(c, m, x0 + 18, YB - 7, 4, 3)
    else:                                              # tall and narrow, a lean-to at its side
        x0, x1 = 14, 31
        wallbox(c, m, x1 - 2, x1 + 9, YB, 7)
        ridge(c, m, x1 - 3, x1 + 11, YB - 6, 6, 3)
        chimney(c, x0 + 2, YB - 34, YB - 22)
        wallbox(c, m, x0, x1, YB, 16)
        gable(c, m, (x0 + x1) // 2, YB - 15, 11, 14)
        doorway(c, m, x0 + 3, YB)
        pane(c, m, x0 + 11, YB - 6)
        pane(c, m, x0 + 3, YB - 14)
        pane(c, m, x0 + 11, YB - 14)
        x1 += 9
    extras(c, m, x0, x1, YB, v * 3 + 1)
    return c, ((x0 + x1) // 2, YB)


def manor_of(m, v):
    c = Canvas(80, 90)
    if v == 0:                                         # two gabled ends, a hall between
        x0, x1 = 12, 50
        chimney(c, 26, YB - 38, YB - 28)
        chimney(c, 36, YB - 38, YB - 28)
        wallbox(c, m, x0 + 6, x1 - 6, YB - 1, 17)
        ridge(c, m, x0 + 5, x1 - 5, YB - 17, 13, 2)
        for cx in (x0 + 7, x1 - 7):
            wallbox(c, m, cx - 7, cx + 7, YB, 17)
            gable(c, m, cx, YB - 16, 10, 14)
            pane(c, m, cx - 2, YB - 14, 4, 3)
            pane(c, m, cx - 2, YB - 7, 4, 3)
        doorway(c, m, (x0 + x1) // 2 - 2, YB, 5, 8, True)
        pane(c, m, (x0 + x1) // 2 - 1, YB - 15)
    else:                                              # a long house with a turret on its corner
        x0, x1 = 12, 48
        chimney(c, x1 - 9, YB - 34, YB - 24)
        wallbox(c, m, x0 + 6, x1, YB, 15)
        ridge(c, m, x0 + 4, x1 + 3, YB - 14, 14, 5)
        gable(c, m, x1 - 11, YB - 15, 6, 9)
        turret(c, m, x0 + 5, YB, 6, 23, 15)
        doorway(c, m, x0 + 15, YB, 5, 8, True)
        for px in (x0 + 23, x0 + 30):
            pane(c, m, px, YB - 6)
            pane(c, m, px, YB - 12)
        pane(c, m, x0 + 15, YB - 13)
    extras(c, m, x0, x1, YB, v + 2)
    return c, ((x0 + x1) // 2, YB)


def flagpole(c, x, y, h=10):
    c.vline(x, y - h, y, (122, 90, 58))
    c.put(x, y - h - 1, (240, 206, 96))
    for k in range(6):
        for j in range(4 - k // 3):
            c.put(x + 1 + k, y - h + j + (k // 2) % 2, TEAM(240 if j < 2 else 180))


def hall_of(m):
    c = Canvas(84, 96)
    x0, x1 = 12, 56
    cx = (x0 + x1) // 2
    wallbox(c, m, x0, x1, YB, 13)
    ridge(c, m, x0 - 3, x1 + 3, YB - 12, 14, 6)
    wallbox(c, m, cx - 10, cx + 10, YB, 17)
    gable(c, m, cx, YB - 16, 13, 18)
    flagpole(c, cx, YB - 35)
    doorway(c, m, cx - 3, YB, 6, 10, True)
    t = ramp(0xb8b0a4, 4)
    for k in range(2):                                 # steps
        c.hline(cx - 6 - k, cx + 6 + k, YB - 1 + k, t[2 - k])
    for px in (x0 + 3, x0 + 8, x1 - 11, x1 - 6):
        pane(c, m, px, YB - 9, 3, 4)
    for bx in (cx - 8, cx + 7):                        # banners by the door
        for y in range(8):
            c.put(bx, YB - 13 + y, TEAM(230))
            c.put(bx + 1, YB - 13 + y, TEAM(180))
        c.put(bx, YB - 5, TEAM(200))
    c.ellipse(cx + 0.5, YB - 20, 3.4, 3.4, lambda nx, ny, x, y: (250, 226, 150) if nx * nx + ny * ny < 0.6 else (180, 140, 60))
    return c, (cx, YB)


def keep_of(m):
    """a great hall that has grown into a keep"""
    c = Canvas(104, 110)
    x0, x1 = 14, 76
    cx = (x0 + x1) // 2
    turret(c, m, cx - 13, YB - 10, 5, 38, 14)
    turret(c, m, cx + 13, YB - 10, 5, 38, 14)
    st = Mat(0xb8b0a4, None, m.trim, 0x948c82, m.wood, m.curve, m.rows, True, m.leaf, m.patch)
    wallbox(c, st, x0 + 5, x1 - 5, YB, 20, False)
    t = ramp(0xb8b0a4, 4)
    for x in range(x0 + 5, x1 - 4):
        if (x - x0) % 4 < 2:
            c.put(x, YB - 20, t[3])
            c.put(x, YB - 21, t[3])
    wallbox(c, m, cx - 11, cx + 11, YB, 27)
    gable(c, m, cx, YB - 26, 14, 17)
    flagpole(c, cx, YB - 44, 11)
    turret(c, m, x0 + 5, YB, 7, 30, 16)
    turret(c, m, x1 - 5, YB, 7, 30, 16)
    c.rect(cx - 5, YB - 12, cx + 5, YB, t[1])          # the gate, its portcullis half up
    for x in range(cx - 4, cx + 5):
        for y in range(YB - 11, YB + 1):
            if (x == cx - 4 or x == cx + 4) and y == YB - 11:
                continue
            c.put(x, y, (34, 26, 22) if y > YB - 7 or (x + cx) % 2 else (120, 116, 112))
    for bx in (cx - 9, cx + 8):
        for y in range(11):
            c.put(bx, YB - 19 + y, TEAM(235))
            c.put(bx + 1, YB - 19 + y, TEAM(185))
    pane(c, m, cx - 4, YB - 22, 3, 4)
    pane(c, m, cx + 2, YB - 22, 3, 4)
    for px in (x0 + 15, x1 - 17):
        c.rect(px, YB - 13, px + 1, YB - 9, WINDOW)
    return c, (cx, YB)


def crook(c, k):
    """lean a picture a little, as Grimlings build"""
    out = Canvas(c.w, c.h)
    for y in range(c.h):
        d = int(round(k * math.sin((YB - y) * 0.11) * 2.2))
        for x in range(c.w):
            if c.a[y, x, 3] and 0 <= x + d < c.w:
                out.a[y, x + d] = c.a[y, x]
    return out


# ------------------------------------------------------ orcs, ogres, others

def ribs(c, cx, yb, rx, h, seed):
    """hides over ribs, every other one dyed in the kingdom's colour"""
    hide = ramp(0xa87650, 4)
    for y in range(yb - h, yb + 1):
        f = (yb - y) / h
        half = rx * math.sqrt(max(0, 1 - f ** 2.2))
        for x in range(int(cx - half), int(cx + half) + 1):
            nx = (x - cx) / max(1, half)
            p = int((nx + 1) * 3.0)
            i = 3 if nx < -0.4 and f < 0.9 else 2 if nx < 0.3 else 1 if nx < 0.75 else 0
            edge = int((nx + 1) * 3.0 - 6.0 / max(2, 2 * half)) != p
            if p % 2 == (seed & 1):
                col = TEAM((90, 130, 180, 226)[i] - (40 if edge else 0))
            else:
                col = shade(hide[i], 0.7) if edge else hide[i]
            if f < 0.12 and hsh(x, y) % 3 == 0:
                col = hide[0]
            c.put(x, y, col)


def bone(c, x, y, h, lean, big=1):
    t = ramp(0xece0c4, 4)
    for k in range(h):
        f = k / h
        xx = x + lean * f * f * h * 0.6
        c.put(xx, y - k, t[3 if f > 0.4 else 2])
        if f < 0.65:
            c.put(xx + 1, y - k, t[1])
        if big > 1 and f < 0.4:
            c.put(xx + 2, y - k, t[0])


def stakes(c, x0, x1, yb):
    for x in range(x0, x1, 3):
        h = 5 + hsh(x, 3) % 3
        c.vline(x, yb - h, yb, (122, 84, 52))
        c.vline(x + 1, yb - h + 1, yb, (86, 58, 36))
        c.put(x, yb - h - 1, (200, 160, 110))


def orc(tier, v):
    c = Canvas(112, 96)
    cx, yb = 50, YB
    rx, h = ((10, 14), (14, 18), (17, 23), (21, 27), (27, 34))[tier]
    if tier in (1, 2) and v >= 1:                      # a second, smaller tent leaning on it
        s = -1 if v == 2 else 1
        ribs(c, cx + s * (rx - 1), yb - 1, rx * 2 // 3, h * 3 // 5, 1)
    if tier == 4:
        for s in (-1, 1):
            ribs(c, cx + s * 22, yb - 2, 13, 19, 1)
            bone(c, cx + s * 22, yb - 20, 9, -s)
    ribs(c, cx, yb, rx, h, v)
    for s in (-1, 1):                                  # poles crossing over the top
        for k in range(8 + tier * 2):
            c.put(cx + s * (k - 3) * 0.7, yb - h - k + 4, (226, 212, 180) if s < 0 else (172, 152, 122))
    dw, dh = 4 + tier, 7 + tier * 2
    for y in range(yb - dh, yb + 1):
        w2 = dw // 2 + (y - yb + dh) // 5
        c.hline(cx - w2, cx + w2, y, (38, 22, 16))
    bone(c, cx - dw // 2 - 4, yb, 9 + tier * 3, 0.5, 1 + (tier > 2))
    bone(c, cx + dw // 2 + 3, yb, 9 + tier * 3, -0.5, 1 + (tier > 2))
    if tier >= 1 and v == 1:                           # shields and a rack
        for k in range(2):
            c.ellipse(cx - rx + 4 + k * 5, yb - 4, 2.4, 2.4, lambda nx, ny, x, y: (120, 116, 112) if nx * nx + ny * ny > 0.5 else TEAM(210))
    if tier >= 2:
        stakes(c, cx - rx - 5, cx - rx + 1, yb)
        stakes(c, cx + rx + 1, cx + rx + 6, yb)
    if tier >= 3:
        for s in (-1, 1):                              # skulls on poles, fire bowls
            x = cx + s * (rx - 3)
            c.vline(x, yb - 15, yb, (96, 64, 40))
            c.rect(x - 2, yb - 20, x + 2, yb - 16, (236, 228, 208))
            c.put(x - 1, yb - 18, (30, 20, 20))
            c.put(x + 1, yb - 18, (30, 20, 20))
            for k in range(3):
                c.put(x + s * 5 - 1 + k, yb - 7, (255, 180, 60), 254)
            c.put(x + s * 5, yb - 8, (255, 230, 130), 254)
            c.rect(x + s * 5 - 2, yb - 6, x + s * 5 + 2, yb - 5, (70, 66, 70))
            c.vline(x + s * 5, yb - 4, yb, (70, 66, 70))
        flagpole(c, cx, yb - h - 4, 11)
    return c, (cx, yb)


def rock(c, cx, cy, rx, ry, base, seed):
    t = ramp(base, 5)

    def px(nx, ny, x, y):
        i = int((-(nx * 0.6 + ny * 0.75) * 0.55 + 0.45) * 5)
        i += (hsh(x // 2, y // 2, seed) % 9 == 0) - (hsh(x, y, seed) % 11 == 0)
        return tone(t, max(0, min(4, i)))
    c.ellipse(cx, cy, rx, ry, px)


def ogre(tier, v):
    s = (1.0, 1.2, 1.4, 1.75, 2.0)[tier]
    c = Canvas(int(56 * s) + 20, 100)
    cx, yb = c.w // 2, YB + 20
    if tier in (1, 2) and v >= 1:                      # a store of boulders at one side
        d = -1 if v == 2 else 1
        rock(c, cx + d * 13 * s, yb - 5 * s, 5 * s, 5 * s, 0x9a948a, 8)
        c.ellipse(cx + d * 13 * s, yb - 9 * s, 5 * s, 2 * s, lambda nx, ny, x, y: tone(ramp(0x6a8a3e, 4), 3 if nx < 0 else 2))
    if tier >= 3:
        for d in (-1, 1):                              # standing stones
            for k in range(int(20 * s)):
                w = 3 * s * (1 - k / (30 * s))
                for x in range(int(cx + d * 19 * s - w), int(cx + d * 19 * s + w) + 1):
                    c.put(x, yb - k, tone(ramp(0x8c8880, 4), (3 if x < cx + d * 19 * s - w * 0.3 else 1) - (hsh(x, k) % 8 == 0)))
            for k in range(3):                         # a sign of the kingdom, painted on
                c.hline(cx + d * 19 * s - 2, cx + d * 19 * s + 1, yb - 12 * s + k * 2, TEAM(220 - k * 30))
    rock(c, cx - 10 * s, yb - 6 * s, 6.5 * s, 6.5 * s, 0x94908a, 1)
    rock(c, cx + 10 * s, yb - 6 * s, 6.5 * s, 6.5 * s, 0x86827c, 2)
    rock(c, cx, yb - 9 * s, 8 * s, 8 * s, 0x8c8880, 3)
    # a roof of woven mats in the kingdom's colour, weighted with stones and turf
    for k in range(int(9 * s)):
        f = k / (9 * s)
        w = 15.5 * s * math.sqrt(1 - f * f * 0.85)
        y = int(yb - 12 * s - k)
        for x in range(int(cx - w), int(cx + w) + 1):
            nx = (x - cx) / w
            vv = 230 if nx < -0.4 else 200 if nx < 0.3 else 150
            if (x // 2 + y // 2) % 3 == 0:
                vv -= 26
            c.put(x, y, TEAM(vv - (40 if k == 0 else 0)))
    g = ramp(0x6a8a3e, 4)
    c.ellipse(cx - 2 * s, yb - 20 * s, 9 * s, 2.8 * s, lambda nx, ny, x, y: g[3 if nx + ny < -0.3 else 2 if nx < 0.4 else 1])
    for k in range(3 + tier):
        rock(c, cx - 11 * s + k * (22 * s) / (2 + tier), yb - 14 * s - (k % 2) * 2, 2.2, 1.8, 0xa09a90, k)
    dw, dh = int(5 * s), int(11 * s)
    for y in range(yb - dh, yb + 1):
        for x in range(cx - dw // 2, cx + dw // 2 + 1):
            c.put(x, y, (32, 26, 24) if y > yb - dh or abs(x - cx) < dw // 2 else (60, 54, 50))
    c.put(cx + 1, yb - 3, (255, 170, 70), 254)
    c.put(cx, yb - 2, (255, 210, 110), 254)
    if tier >= 3:
        flagpole(c, cx + 2, int(yb - 22 * s), 12)
        x = int(cx - 10 * s)                           # a cauldron of supper
        for k in range(4):
            c.hline(x - 4, x + 4, yb - 2 - k, (56, 54, 60))
        c.hline(x - 4, x + 4, yb - 6, (206, 134, 66))
        c.put(x, yb - 8, (240, 236, 230))
    elif v == 1 and tier:
        x = int(cx + 9 * s)                            # bones left over
        c.hline(x, x + 5, yb, (232, 224, 204))
        c.put(x + 5, yb - 1, (232, 224, 204))
    return c, (cx, yb)


def nest(c, cx, yb, r, h, legs, tall=1.0):
    wood = ramp(0xb89a74, 4)
    for s in (-1, 0, 1) if legs > 1 else (0,):
        for k in range(h):
            x = cx + s * (r - 3) * (1 - k / h * 0.6)
            c.put(x, yb - k, wood[2])
            c.put(x + 1, yb - k, wood[0])
    if legs > 1:
        for k in range(4, h - 4, 6):
            c.line(cx - (r - 4) + k // 5, yb - k, cx + (r - 4) - k // 5, yb - k - 3, wood[1])
    y0 = yb - h
    t = ramp(0xd8c49a, 4)
    for y in range(y0 - 5, y0 + 5):                    # the basket
        half = r * math.sqrt(max(0, 1 - ((y - y0 + 5) / 10) ** 2)) + 0.5
        for x in range(int(cx - half), int(cx + half) + 1):
            i = 3 if x < cx - half * 0.4 else 2 if x < cx + half * 0.3 else 1
            c.put(x, y, shade(t[i], 0.75) if (x + y) % 4 == 0 or (x - y) % 5 == 0 else t[i])
    rh = int((r + 4) * tall)                           # the canopy, all in the kingdom's colour
    for k in range(rh + 1):
        half = (k / rh) ** 0.8 * (r + 3)
        for x in range(int(cx - half), int(cx + half) + 1):
            seam = abs(((x - cx) * 5) % max(5, int(half * 2 + 1))) < 5 and k > 2
            v = 240 if x < cx - half * 0.3 else 205 if x < cx + half * 0.35 else 150
            c.put(x, y0 - 6 - rh + k, TEAM(v - (36 if seam else 0) - (30 if k == rh else 0)))
    for x in range(int(cx - r - 3), int(cx + r + 4), 3):   # its fringe
        c.put(x, y0 - 5, (250, 250, 255))
    c.rect(cx - 2, y0 - 5, cx + 1, y0 - 1, (70, 60, 70))
    c.put(cx, y0 - 3, WINDOW)
    return y0, rh


def sail(c, x, y, s, n):
    for k in range(n):
        for j in range(max(2, 5 - k // 3)):
            c.put(x + s * k, y - k // 2 + j, (246, 250, 255) if j else (194, 210, 230))


def sky(tier, v):
    c = Canvas(110, 110)
    cx, yb = 52, YB + 34
    r, h = ((8, 16), (10, 20), (12, 24), (14, 27), (17, 32))[tier]
    if tier in (1, 2) and v >= 1:                      # a second nest lower down, a bridge between
        s = -1 if v == 2 else 1
        nest(c, cx + s * (r + 2), yb, r - 4, h // 2 - 2, 1)
        c.line(cx + s * 4, yb - h, cx + s * (r + 2), yb - h // 2 - 2, (196, 168, 120))
    if tier >= 3:
        for s in (-1, 1):
            nest(c, cx + s * (r + 8), yb, 8 + (tier == 4), h * 3 // 5, 1)
            c.line(cx + s * 6, yb - h, cx + s * (r + 6), yb - h * 3 // 5 - 3, (196, 168, 120))
    y0, rh = nest(c, cx, yb, r, h, 2 if tier else 1, 1.0 + 0.2 * (tier >= 3))
    for s in (-1, 1):
        sail(c, cx + s * (r + 2), y0 - 4, s, 6 + tier * 2)
    if tier >= 3:
        flagpole(c, cx, y0 - rh - 5, 9)
    if tier == 4:                                      # a ring of brass that catches the wind
        for a in range(48):
            an = a * math.pi / 24
            c.put(cx + math.cos(an) * (r + 9), y0 - 10 + math.sin(an) * 5, (240, 206, 96) if a % 4 else (180, 140, 60))
    return c, (cx, yb)


def shell(c, cx, yb, s, lean, seed):
    """a whorled shell, its bands in the kingdom's colour"""
    sh = ramp(0xfae6cc, 5)
    top = 23 * s
    for y in range(int(yb - top), yb + 1):
        f = (yb - y) / top
        half = 9.5 * s * max(0.0, 1 - f) ** 0.8 + 0.6
        mid = cx + lean * f * f * 5 * s
        for x in range(int(mid - half), int(mid + half) + 1):
            nx = (x - mid) / max(1, half)
            band = ((yb - y) + (x - mid) * 0.45 * lean) / (4.4 * s)
            fr = band - math.floor(band)
            i = max(0, min(4, int((0.75 - nx * 0.75) * 4)))
            col = sh[i]
            if fr < 0.2:
                col = shade(sh[i], 0.68)
            elif int(band) % 2 == seed % 2:
                col = TEAM(238 - int((nx + 1) * 55))
            c.put(x, y, col)
    c.ellipse(cx - 2 * s * lean, yb - 4.6 * s, 4 * s, 4.8 * s,
              lambda nx, ny, x, y: (255, 214, 198) if nx * nx + ny * ny > 0.62 else (126, 56, 76) if ny < 0.1 else (90, 36, 60))
    c.put(cx - 2 * s * lean, yb - 4 * s, (255, 244, 200), 254)
    c.put(cx - 2 * s * lean + 1, yb - 4 * s, (255, 230, 170), 254)


def coral(c, x0, yb, h, seed):
    co = ramp((0xe87a86, 0xf0a060, 0xc87ad0)[seed % 3], 4)
    for k in range(h):
        x = x0 + math.sin(k * 0.8 + seed) * 1.4
        c.put(x, yb - k, co[2])
        c.put(x + 1, yb - k, co[1])
        if k % 4 == 3:
            c.put(x + (2 if seed % 2 else -1), yb - k - 1, co[3])
            c.put(x + (3 if seed % 2 else -2), yb - k - 2, co[3])


def mer(tier, v):
    s = (0.95, 1.2, 1.45, 1.7, 2.0)[tier]
    c = Canvas(int(44 * s) + 40, 100)
    cx, yb = c.w // 2, YB + 24
    coral(c, cx - 11 * s, yb, int(9 * s), v)
    coral(c, cx + 11 * s, yb, int(11 * s), v + 1)
    if tier in (1, 2) and v >= 1:
        d = -1 if v == 2 else 1
        shell(c, cx + d * int(12 * s), yb, s * 0.62, d, 1)
    if tier >= 3:
        for d in (-1, 1):
            shell(c, int(cx + d * 13 * s), yb - 1, s * 0.62, d, 1)
    shell(c, cx, yb, s, 1 if v != 2 else -1, v)
    if tier >= 3:
        flagpole(c, int(cx + 5 * s), int(yb - 23 * s), 9)
        for k in range(5):                             # pearls on the step
            c.put(cx - 6 + k * 3, yb, (255, 252, 246), 254 if tier == 4 else 255)
    if tier == 4:
        c.ellipse(cx + 5 * s, yb - 25 * s, 3, 3, lambda nx, ny, x, y: (255, 255, 250) if nx + ny < 0 else (210, 220, 236))
    return c, (cx, yb)


# ------------------------------------------------------ sylvans and stoutkin

def bell(c, cx, ye, half, h, seed=0):
    """a roof like a drooping flower: leaf-shaped tiles, tips turned out"""
    for k in range(h + 1):
        f = k / h
        w = half * ((1 - f) ** 1.7 * 0.62 + (1 - f) * 0.38) + 0.4
        y = ye - k
        for x in range(int(round(cx - w)), int(round(cx + w)) + 1):
            nx = (x - cx) / max(1, w)
            v = 238 if nx < -0.45 else 210 if nx < 0.3 else 168 if nx < 0.75 else 134
            u = (x + (y // 4 % 2) * 3) % 6
            if y % 4 == 3 and u in (2, 3):
                v -= 44
            elif y % 4 == 2 and u in (0, 5):
                v -= 26
            if k == 0:
                v -= 30
            c.put(x, y, TEAM(v))
    for sgn in (-1, 1):                                # the turned-out tips
        c.put(cx + sgn * (half + 1), ye - 1, TEAM(210 if sgn < 0 else 140))
        c.put(cx + sgn * (half + 2), ye - 2, TEAM(220 if sgn < 0 else 150))
    c.put(cx, ye - h - 1, (250, 226, 130))


def crown(c, cx, cy, rx, ry, seed):
    g = ramp(0x5a9a3e, 5)

    def leaf(nx, ny, x, y):
        i = int((-(nx * 0.55 + ny * 0.8) * 0.5 + 0.5) * 5)
        i += (hsh(x // 2, y // 2, seed) % 5 == 0) - (hsh(x // 3, y // 2, seed + 1) % 4 == 0)
        if nx * nx + ny * ny > 0.86 and hsh(x, y, seed) % 3 == 0:
            return None
        return tone(g, i)
    for (ox, oy, k) in ((-0.5, 0.15, 0.62), (0.5, 0.2, 0.6), (0, -0.3, 0.72)):
        c.ellipse(cx + ox * rx, cy + oy * ry, rx * k, ry * k, leaf)


def bark(c, x0, x1, y0, y1, flare=0):
    t = ramp(0x8a6444, 4)
    for y in range(y0, y1 + 1):
        w = flare * max(0, (y - y0) / max(1, y1 - y0) - 0.6) * 2.5
        for x in range(int(x0 - w), int(x1 + w) + 1):
            f = (x - x0 + w) / max(1, x1 - x0 + 2 * w)
            i = 3 if f < 0.25 else 2 if f < 0.65 else 1
            c.put(x, y, tone(t, i - ((x + (y // 5)) % 4 == 0)))


def round_house(c, cx, yb, r, h, rh, door=True):
    """a bulging wall of woven withies under a bell roof"""
    t = ramp(0xe0cc9c, 4)
    for y in range(yb - h, yb + 1):
        w = r - 1 + math.sin((yb - y) / h * math.pi) * 1.6
        for x in range(int(cx - w), int(cx + w) + 1):
            nx = (x - cx) / w
            i = 3 if nx < -0.4 else 2 if nx < 0.3 else 1
            if (x + y) % 5 == 0 or (x - y) % 5 == 0:
                i -= 1
            if y < yb - h + 2:
                i -= 1
            c.put(x, y, tone(t, i))
    if door:
        c.ellipse(cx - 0.5, yb - 3, 2.6, 4.6, lambda nx, ny, x, y: (74, 48, 30) if y <= yb else None)
        c.put(cx, yb - 3, (240, 206, 96))
    c.ellipse(cx + r * 0.62, yb - h * 0.55, 1.6, 1.6, lambda nx, ny, x, y: WINDOW)
    bell(c, cx, yb - h, r + 3, rh)


def sylvan(tier, v):
    c = Canvas(120, 120)
    cx, yb = 56, YB + 44
    vine = (92, 150, 66)
    if tier == 0:
        if v:
            crown(c, cx + 7, yb - 20, 8, 7, 3)
            bark(c, cx + 6, cx + 8, yb - 16, yb, 1)
        round_house(c, cx, yb, 7, 7, 13)
    elif tier == 1:
        if v == 0:
            round_house(c, cx, yb, 10, 10, 18)
        elif v == 1:                                   # built round a living tree
            bark(c, cx + 3, cx + 7, yb - 34, yb - 10)
            crown(c, cx + 5, yb - 36, 13, 9, 5)
            round_house(c, cx, yb, 10, 9, 14)
        else:                                          # a pair under one tree
            round_house(c, cx + 11, yb - 1, 7, 7, 12)
            round_house(c, cx - 4, yb, 9, 10, 17)
    elif tier == 2:
        if v == 0:                                     # up in the tree, a ladder down
            bark(c, cx - 4, cx + 4, yb - 36, yb, 4)
            crown(c, cx, yb - 46, 21, 13, 8)
            for k in range(3):
                c.hline(cx - 13 + k, cx + 13 - k, yb - 18 + k, tone(ramp(0x9a7048, 4), 3 - k))
            round_house(c, cx, yb - 19, 10, 9, 15)
            for y in range(yb - 16, yb + 1, 3):
                c.hline(cx + 7, cx + 10, y, (196, 156, 104))
            c.vline(cx + 7, yb - 16, yb, (150, 112, 70))
            c.vline(cx + 10, yb - 16, yb, (150, 112, 70))
        else:                                          # three bells, stepping down
            round_house(c, cx + 12, yb - 1, 7, 9, 14)
            round_house(c, cx - 12, yb - 1, 7, 9, 14)
            round_house(c, cx, yb, 11, 15, 22)
    else:                                              # the heart of a town: a great tree
        g = tier == 4
        bark(c, cx - 7 - g * 2, cx + 7 + g * 2, yb - 40, yb, 7)
        for sgn in (-1, 1):
            c.line(cx + sgn * 6, yb - 30, cx + sgn * 22, yb - 44, (122, 88, 58))
            c.line(cx + sgn * 6, yb - 29, cx + sgn * 22, yb - 43, (96, 68, 46))
        crown(c, cx, yb - 56, 33 + g * 6, 20 + g * 3, 12)
        for sgn in (-1, 1):
            if g or sgn < 0:
                c.hline(cx + sgn * 24 - 9, cx + sgn * 24 + 9, yb - 24, (170, 124, 78))
                c.hline(cx + sgn * 24 - 7, cx + sgn * 24 + 7, yb - 23, (124, 88, 56))
                c.line(cx + sgn * 22, yb - 23, cx + sgn * 9, yb - 12, (122, 88, 58))
                round_house(c, cx + sgn * 24, yb - 25, 7, 8, 13)
        if g:
            round_house(c, cx - 27, yb, 8, 9, 15)
            round_house(c, cx + 27, yb, 8, 9, 15)
        bell(c, cx, yb - 15, 14, 15)
        c.ellipse(cx, yb - 5, 5, 9, lambda nx, ny, x, y: None if y > yb else (255, 226, 150) if nx * nx + ny * ny > 0.7 else (70, 44, 30))
        for k in range(12):                            # lanterns in the branches
            c.put(cx - 26 + k * 5, yb - 42 + hsh(k, 2) % 9, (255, 240, 160), 254)
        for sgn in (-1, 1):                            # long banners from the boughs
            for y in range(13):
                c.put(cx + sgn * 13, yb - 34 + y, TEAM(235))
                c.put(cx + sgn * 13 + 1, yb - 34 + y, TEAM(180))
    for k in range(4):
        c.put(cx - 8 + k * 5, yb, vine)
    return c, (cx, yb)


def block(c, x0, x1, yb, h, courses=5):
    """walls of great dressed stones, leaning in a little"""
    t = ramp(0xb0a89e, 4)
    for y in range(yb - h + 1, yb + 1):
        a = (yb - y) * 0.09
        row = (yb - y) // courses
        for x in range(int(x0 + a), int(x1 - a) + 1):
            f = (x - x0) / max(1, x1 - x0)
            i = 3 if f < 0.2 else 2 if f < 0.72 else 1
            if (yb - y) % courses == courses - 1 or (x + row * 4) % 8 == 0:
                i -= 1
            elif hsh((x + row * 4) // 8, row) % 5 == 0:
                i += 1
            c.put(x, y, tone(t, i))


def steps_roof(c, x0, x1, ye, n, d=3, inset=4):
    """a stepped roof of slabs in the kingdom's colour, edged in brass"""
    for k in range(n):
        a, b = x0 + k * inset, x1 - k * inset
        for j in range(d):
            for x in range(a, b + 1):
                f = (x - a) / max(1, b - a)
                v = 226 - int(f * 60) - j * 22 + (14 if j == d - 1 else 0)
                c.put(x, ye - k * (d + 1) - (d - 1 - j), TEAM(v - (24 if (x - a) % 8 == 7 else 0)))
        for x in range(a, b + 1):
            c.put(x, ye - k * (d + 1) - d, (226, 180, 84) if (x - a) % 6 else (250, 226, 150))


def arch(c, cx, yb, w, h):
    st = ramp(0xccc4b8, 4)
    for y in range(yb - h - 1, yb + 1):
        for x in range(cx - w - 1, cx + w + 2):
            dy = yb - h + w - y
            r2 = (x - cx) ** 2 + max(0, dy) ** 2
            if r2 <= w * w:
                c.put(x, y, (44, 32, 28) if r2 < (w - 1) ** 2 else (92, 64, 40))
            elif r2 <= (w + 1.6) ** 2:
                c.put(x, y, st[3 if x < cx else 1])
    c.put(cx, yb - h // 2, (240, 200, 96))


def forge_light(c, x, y):
    c.rect(x, y, x + 1, y + 2, (255, 190, 90))
    c.a[y:y + 3, x:x + 2, 3] = 254


def stout(tier, v):
    c = Canvas(120, 100)
    cx, yb = 56, YB + 24
    if tier == 0:
        block(c, cx - 8 - v, cx + 8 + v, yb, 9)
        steps_roof(c, cx - 10 - v, cx + 10 + v, yb - 9, 2, 3, 4)
        arch(c, cx - 2, yb, 2, 6)
        forge_light(c, cx + 4, yb - 6)
        if v:
            chimney(c, cx + 5, yb - 22, yb - 16, 0x8a8078)
    elif tier == 1:
        if v == 0:
            chimney(c, cx + 7, yb - 30, yb - 18, 0x8a8078)
            block(c, cx - 13, cx + 13, yb, 12)
            steps_roof(c, cx - 15, cx + 15, yb - 12, 3, 3, 4)
            arch(c, cx - 5, yb, 3, 8)
            forge_light(c, cx + 4, yb - 8)
            forge_light(c, cx + 8, yb - 8)
        elif v == 1:                                   # dug into its own mound
            g = ramp(0x7a9a4a, 4)
            c.ellipse(cx + 2, yb - 4, 17, 14, lambda nx, ny, x, y: None if y > yb else tone(g, int((-(nx * .6 + ny * .7) * .5 + .5) * 4) - (hsh(x, y) % 9 == 0)))
            block(c, cx - 11, cx + 5, yb, 11)
            steps_roof(c, cx - 13, cx + 7, yb - 11, 2, 3, 4)
            arch(c, cx - 3, yb, 3, 8)
            forge_light(c, cx - 9, yb - 7)
            chimney(c, cx + 9, yb - 25, yb - 14, 0x8a8078)
        else:                                          # tower and workshop
            block(c, cx, cx + 14, yb, 9)
            steps_roof(c, cx - 1, cx + 16, yb - 9, 2, 3, 3)
            block(c, cx - 11, cx + 2, yb, 19)
            steps_roof(c, cx - 13, cx + 4, yb - 19, 2, 3, 3)
            arch(c, cx - 5, yb, 3, 8)
            forge_light(c, cx - 6, yb - 15)
            forge_light(c, cx + 8, yb - 6)
    elif tier == 2:
        if v == 0:
            chimney(c, cx - 12, yb - 38, yb - 24, 0x8a8078)
            chimney(c, cx + 10, yb - 38, yb - 24, 0x8a8078)
            block(c, cx - 19, cx + 19, yb, 12)
            steps_roof(c, cx - 21, cx + 21, yb - 12, 1, 3, 4)
            block(c, cx - 14, cx + 14, yb - 15, 9)
            steps_roof(c, cx - 16, cx + 16, yb - 24, 3, 3, 4)
            arch(c, cx, yb, 4, 10)
            for x in (cx - 14, cx - 9, cx + 8, cx + 13):
                forge_light(c, x, yb - 8)
            for x in (cx - 7, cx, cx + 7):
                forge_light(c, x, yb - 21)
        else:
            block(c, cx - 6, cx + 19, yb, 13)
            steps_roof(c, cx - 7, cx + 21, yb - 13, 3, 3, 4)
            block(c, cx - 20, cx - 5, yb, 25)
            steps_roof(c, cx - 22, cx - 3, yb - 25, 2, 3, 4)
            arch(c, cx + 6, yb, 4, 10)
            for y in (yb - 20, yb - 11):
                forge_light(c, cx - 15, y)
                forge_light(c, cx - 10, y)
            forge_light(c, cx + 14, yb - 8)
    else:
        g = tier == 4
        w = 24 + g * 7
        if g:
            for sgn in (-1, 1):
                block(c, cx + sgn * 17 - 6, cx + sgn * 17 + 6, yb - 20, 30)
                steps_roof(c, cx + sgn * 17 - 8, cx + sgn * 17 + 8, yb - 50, 2, 3, 3)
                forge_light(c, cx + sgn * 17 - 1, yb - 44)
        block(c, cx - w, cx + w, yb, 14 + g * 3)
        steps_roof(c, cx - w - 2, cx + w + 2, yb - 14 - g * 3, 1, 3, 4)
        y1 = yb - 18 - g * 3
        block(c, cx - w + 7, cx + w - 7, y1, 11)
        steps_roof(c, cx - w + 5, cx + w - 5, y1 - 11, 4 if not g else 5, 3, 4)
        for sgn in (-1, 1):                            # two smiths of stone beside the door
            for k in range(15):
                hw = 3 if k < 10 else 2
                for x in range(-hw, hw + 1):
                    c.put(cx + sgn * 13 + x, yb - k, tone(ramp(0xc4bcb0, 4), (3 if x < 0 else 1) - (k in (5, 10))))
            c.vline(cx + sgn * 17, yb - 12, yb, (190, 150, 74))
            c.rect(cx + sgn * 17 - 2, yb - 14, cx + sgn * 17 + 2, yb - 12, (226, 184, 92))
        arch(c, cx, yb, 6, 14)
        for x in range(cx - w + 11, cx + w - 10, 6):
            forge_light(c, x, y1 - 8)
        for sgn in (-1, 1):
            for y in range(9):
                c.put(cx + sgn * 9, yb - 20 - y + 6, TEAM(235))
                c.put(cx + sgn * 9 + 1, yb - 20 - y + 6, TEAM(180))
        flagpole(c, cx, y1 - 28 - g * 4, 9)
    return c, (cx, yb)


# ------------------------------------------------------------- grimlings

def clay_hut(c, cx, yb, r, h, rh, lean=0.0, door=True, band=True, flag=0):
    """a round house of clay under a cap of thatch laid in rings; a painted
    band and the flag show the kingdom"""
    clay = ramp(0xe2cda6, 5)
    ry = max(2, r * 0.30)
    for y in range(yb - h, yb + int(ry) + 1):
        for x in range(cx - r, cx + r + 1):
            nx = (x + 0.5 - cx) / (r + 0.5)
            foot = yb + ry * math.sqrt(max(0, 1 - nx * nx))
            if y > foot:
                continue
            v = 3.6 - (nx + 0.45) * 1.7
            if y < yb - h + 3:
                v -= 1.5                               # under the eaves
            if y > foot - 2:
                v -= 0.9
            if hsh(x // 2, y // 2, r) % 13 == 0:
                v -= 0.8
            if hsh(x, y // 5, 7) % 29 == 0:
                v -= 1.2                               # a crack
            c.put(x, y, clay[max(0, min(4, int(v)))])
            if band and yb - h + 3 <= y - ry * (math.sqrt(max(0, 1 - nx * nx)) - 1) * 0.6 - ry * 0.6 < yb - h + 6 and (x // 2 + y) % 3:
                c.put(x, y, TEAM(int(226 - (nx + 0.5) * 60)))
    if door:
        dx = cx + int(r * 0.25)
        dw, dh = max(2, r // 4 + 1), h - 1
        fy = yb + ry * 0.86
        for y in range(int(fy - dh), int(fy) + 1):
            for x in range(dx - dw - 1, dx + dw + 2):
                top = fy - dh + (x - dx) ** 2 / (dw + 0.5)
                if y < top:
                    continue
                edge = abs(x - dx) > dw or y < top + 1.3
                c.put(x, y, ((150, 106, 64) if x <= dx else (112, 76, 46)) if edge else (48, 34, 30))
        wx = cx - int(r * 0.55)
        c.rect(wx - 1, yb - h // 2 - 1, wx + 2, yb - h // 2 + 2, (128, 88, 54))
        c.rect(wx, yb - h // 2, wx + 1, yb - h // 2 + 1, WINDOW)
    t = ramp(0xc88f46, 6) if False else [shade(rgb(0xc8904a), f) for f in (0.50, 0.68, 0.84, 1.0, 1.16, 1.34)]
    ye, rings = yb - h + 2, max(3, rh // 5)
    for y in range(ye - rh, ye + int(ry) + 2):
        for x in range(cx - r - 4, cx + r + 5):
            f_mid = (ye - y) / rh
            # which ring this point lies on: each is an ellipse, seen from above its front
            best = None
            for q in range(rings):
                g0 = q / rings
                w = (r + 3.4) * (1 - g0) ** 0.72 + 0.8
                yy = ye - rh * g0
                nx = (x + 0.5 - cx - lean * (rh * g0)) / w
                if abs(nx) <= 1:
                    low = yy + max(1.4, w * 0.30) * math.sqrt(1 - nx * nx)
                    top = yy - rh / rings - 1.5
                    if top <= y <= low:
                        best = (q, nx, low - y)
            if best is None:
                continue
            q, nx, up = best
            v = 4.0 - (nx + 0.5) * 1.9 + q * 0.16
            if up < 1.2:
                v -= 1.9
            elif up < 2.2:
                v -= 0.7
            if (x + q * 2) % 4 == 0:
                v -= 0.7
            if hsh(x, y // 2, q) % 7 == 0:
                v += 0.7
            c.put(x, y, t[max(0, min(5, int(v)))])
    ax, ay = int(cx + lean * rh), ye - rh
    c.rect(ax - 1, ay - 3, ax + 1, ay + 1, (122, 84, 50))
    if flag:
        c.vline(ax, ay - 3 - flag, ay - 2, (112, 78, 48))
        c.vline(ax + 1, ay - 3 - flag, ay - 2, (84, 58, 36))
        for k in range(9):
            for j in range(5 - (k > 6)):
                y = ay - 3 - flag + j + int(math.sin(k * 0.8) * 1.2 + 0.5)
                if k == 8 and j == 2:
                    continue
                c.put(ax + 2 + k, y, TEAM(238 - j * 16 - (k % 4 == 3) * 26))


def fence(c, x0, x1, yb):
    for x in range(x0, x1, 5):
        c.rect(x, yb - 7, x + 1, yb, (140, 98, 58))
        c.vline(x + 1, yb - 7, yb, (102, 70, 42))
    c.hline(x0, x1 - 3, yb - 5, (156, 110, 66))
    c.hline(x0, x1 - 3, yb - 2, (126, 88, 52))


def pot(c, x, yb, col=0xb0683e):
    t = ramp(col, 4)
    c.ellipse(x, yb - 3, 3, 3.2, lambda nx, ny, px, py: t[3 if nx < -0.3 else 2 if nx < 0.4 else 1])
    c.hline(x - 1, x + 1, yb - 7, t[2])


def grim(tier, v):
    c = Canvas(130, 110)
    cx, yb = 60, YB + 34
    if tier == 0:
        clay_hut(c, cx, yb, 8 + v, 9, 11, 0.12 if v else -0.1, flag=0 if v else 6)
        if v:
            pot(c, cx - 13, yb + 2)
    elif tier == 1:
        if v == 0:
            clay_hut(c, cx, yb, 12, 13, 16, 0.05, flag=9)
        elif v == 1:                                   # a store built on at its side
            clay_hut(c, cx + 13, yb - 1, 7, 8, 9, 0.1, door=False)
            clay_hut(c, cx - 3, yb, 11, 13, 15, -0.05, flag=8)
        else:
            clay_hut(c, cx, yb, 11, 16, 17, 0.14, flag=7)
            pot(c, cx - 16, yb + 1)
            pot(c, cx - 14, yb + 4, 0x8a5a3a)
    elif tier == 2:
        if v == 0:                                     # three under one yard
            clay_hut(c, cx + 13, yb - 3, 8, 12, 12, 0.08, door=False)
            clay_hut(c, cx - 14, yb - 3, 7, 10, 11, -0.08, door=False)
            clay_hut(c, cx, yb, 12, 18, 18, 0, flag=9)
        else:                                          # two storeys, one cap upon the other
            clay_hut(c, cx + 1, yb - 17, 9, 11, 16, 0.08, door=False, flag=9)
            clay_hut(c, cx, yb, 15, 15, 11, 0)
            clay_hut(c, cx + 1, yb - 23, 8, 6, 15, 0.08, door=False, flag=9)
            fence(c, cx - 24, cx - 14, yb + 4)
    else:
        g = tier == 4
        if g:
            for s in (-1, 1):
                clay_hut(c, cx + s * 27, yb - 8, 9, 24, 16, s * 0.06, door=False, flag=7)
        for s in (-1, 1):
            clay_hut(c, cx + s * (18 + g * 2), yb - 1, 9, 13, 13, s * 0.08, door=False)
        clay_hut(c, cx, yb, 18 + g * 3, 20 + g * 4, 14, 0)
        clay_hut(c, cx, yb - 30 - g * 5, 10 + g * 2, 9, 17, 0.05, door=False, flag=11)
        for s in (-1, 1):                              # lamps of glowing fungus on poles
            x = cx + s * (24 + g * 6)
            c.rect(x, yb - 13, x + 1, yb + 5, (112, 78, 48))
            c.ellipse(x + 0.5, yb - 16, 3, 3, lambda nx, ny, px, py: (196, 255, 150) if nx * nx + ny * ny < 0.45 else (112, 214, 104))
            for yy in range(yb - 19, yb - 13):
                for xx in range(x - 3, x + 5):
                    if c.solid(xx, yy):
                        c.a[yy, xx, 3] = 254
    return c, (cx, yb + 2)


# ----------------------------------------------------------- walls and gates

def wall_piece(kind, stone):
    """kind: h (runs across), v (runs away from us), c (a corner)"""
    c = Canvas(24, 40)
    cx, yb = 11, 34
    t = ramp(0xb0aaa0, 4) if stone else ramp(0x9a6a40, 4)
    if kind == "h":
        for x in range(cx - 8, cx + 8):
            if stone:
                for y in range(yb - 10, yb + 1):
                    i = 2 - (y % 4 == 3 or (x + (y // 4) * 4) % 8 == 0) - (y > yb - 2)
                    c.put(x, y, tone(t, i))
                c.put(x, yb - 11, t[3])
                c.put(x, yb - 12, t[3])
                if (x - cx + 8) % 5 < 3:
                    c.rect(x, yb - 15, x, yb - 13, t[2])
                    c.put(x, yb - 15, t[3])
            else:
                k = (x - cx + 8) % 4
                h = 12 + hsh((x - cx + 8) // 4, 5) % 3
                c.vline(x, yb - h + (k in (0, 3)), yb, t[3 if k == 0 else 2 if k < 3 else 1])
                if k == 1:
                    c.put(x, yb - h - 1, t[3])
                c.put(x, yb - 6, t[0] if k != 3 else t[1])
    else:
        r = 4 if kind == "v" else 5
        top = yb - (12 if kind == "v" else 17)
        for y in range(top - 14 if kind == "v" else top, yb + 1):
            for x in range(cx - r, cx + r + 1):
                nx = (x - cx) / r
                if stone:
                    i = 2 if nx < 0.3 else 1
                    walk = kind == "v" and abs(x - cx) < r - 1
                    if walk:
                        i = 3 if (y % 4) else 2
                    elif kind == "v" and (y % 5) < 2:
                        i = 0
                    elif y % 4 == 3:
                        i -= 1
                    c.put(x, y, tone(t, i))
                else:
                    k = y % 5
                    c.put(x, y, tone(t, (3 if nx < -0.3 else 2 if nx < 0.4 else 1) - (k == 4) - (x == cx + r)))
        if kind == "c":
            for x in range(cx - r - 1, cx + r + 2):
                c.put(x, top - 1, t[2])
                if (x - cx + r + 1) % 4 < 2:
                    c.rect(x, top - 4, x, top - 2, t[3 if x < cx else 1])
            c.rect(cx - 1, top + 5, cx, top + 8, WINDOW)
    c.outline(OUTLINE)
    if kind == "h":
        # the next piece goes on where this one ends: no line between them
        c.a[:, :cx - 8, 3] = 0
        c.a[:, cx + 8:, 3] = 0
    return c, (cx, yb)


def gate(stone):
    c = Canvas(64, 56)
    cx, yb = 31, 50
    t = ramp(0xb0aaa0, 4) if stone else ramp(0x9a6a40, 4)
    m = Mat(0xb0aaa0 if stone else 0x9a6a40, None, 0x6a4a2c, stoneish=stone, plank=not stone)
    for y in range(yb - 21, yb - 12):                  # the arch over the road
        for x in range(cx - 11, cx + 12):
            c.put(x, y, tone(t, 2 - (y % 4 == 3) - (x > cx + 5)))
    for x in range(cx - 11, cx + 12):
        if (x - cx + 11) % 5 < 3:
            c.rect(x, yb - 24, x, yb - 22, t[3 if x < cx else 2])
    for k in range(4):
        for x in range(cx - 7 + k, cx + 8 - k):
            c.put(x, yb - 13 - (3 - k) + 0, (50, 40, 34) if k == 0 else tone(t, 1))
    for s in (-1, 1):                                  # two towers
        turret(c, m, cx + s * 13, yb, 5, 25, 11)
        for y in range(7):
            c.put(cx + s * 13, yb - 14 + y, TEAM(230))
            c.put(cx + s * 13 + 1, yb - 14 + y, TEAM(180))
    c.outline(OUTLINE)
    return c, (cx, yb)


# ----------------------------------------------- what stands on the square

def fountain(f):
    c = Canvas(48, 40)
    cx, yb = 23, 34
    st = ramp(0xc8c0b4, 4)
    c.ellipse(cx, yb - 5, 17, 7, lambda nx, ny, x, y: st[3 if ny < -0.3 else 2])
    c.ellipse(cx, yb - 4, 17, 6, lambda nx, ny, x, y: st[1] if ny > 0.2 else None)
    c.ellipse(cx, yb - 6, 14, 5, lambda nx, ny, x, y: (120, 200, 230) if (x + y * 2 + f * 3) % 7 == 0 else (70, 150, 200))
    c.rect(cx - 2, yb - 16, cx + 1, yb - 6, st[2])
    c.ellipse(cx - 0.5, yb - 16, 7, 2.6, lambda nx, ny, x, y: (110, 190, 226) if ny < 0.1 else st[1])
    c.rect(cx - 1, yb - 22, cx, yb - 16, st[3])
    for k in range(18):                                # the water, coming down
        a = (k * 5 + f * 4) % 20
        s = -1 if k % 2 else 1
        x, y = cx - 0.5 + s * (1 + a * 0.35), yb - 24 + a * a * 0.035
        c.put(x, y, (226, 246, 255), 254)
        c.put(cx - 0.5 + s * (6 + (a % 4)), yb - 14 + a * 0.45, (190, 230, 250))
    c.outline(OUTLINE)
    return c, (cx, yb)


def statue(kind):
    """0: a robed god with a light in the hand; 1: a rider; 2: a hero with a sword"""
    c = Canvas(36, 60)
    cx, yb = 17, 54
    st, gr = ramp(0xc8c0b4, 4), ramp(0xaab0b4, 4)
    for k, w in ((0, 9), (1, 9), (2, 9), (3, 7), (4, 7), (5, 7), (6, 7), (7, 8)):
        c.hline(cx - w, cx + w, yb - k, st[1 if k in (0, 3) else 3 if k in (2, 7) else 2])
    c.rect(cx - 3, yb - 6, cx + 2, yb - 4, GOD(210) if kind == 0 else (216, 176, 84))
    y = yb - 8
    if kind == 0:
        for k in range(22):
            w = 5 - k * 0.16
            for x in range(int(cx - w), int(cx + w) + 1):
                c.put(x, y - k, tone(gr, (3 if x < cx - 1 else 2 if x < cx + 2 else 1) - ((x + k // 3) % 4 == 0)))
        c.ellipse(cx, y - 25, 3, 3.4, lambda nx, ny, px, py: gr[3 if nx < 0 else 2])
        for k in range(9):
            c.put(cx + 4 + k * 0.6, y - 18 - k, gr[2])
            c.put(cx + 5 + k * 0.6, y - 18 - k, gr[1])
        c.ellipse(cx + 10, y - 29, 2.6, 2.6, lambda nx, ny, px, py: GOD(255 if nx * nx + ny * ny < 0.5 else 200))
    elif kind == 1:
        c.ellipse(cx - 1, y - 9, 8, 4, lambda nx, ny, px, py: gr[3 if ny < -0.2 else 2 if nx < 0.4 else 1])
        for x, l in ((cx - 7, 7), (cx - 4, 7), (cx + 3, 7), (cx + 6, 4)):
            c.vline(x, y - l, y, gr[1])
            c.vline(x + 1, y - l, y, gr[2])
        for k in range(8):
            c.rect(cx + 5 + k // 3, y - 11 - k, cx + 8 + k // 3, y - 11 - k, gr[2])
        c.rect(cx + 7, y - 20, cx + 12, y - 18, gr[3])
        for k in range(9):
            c.hline(cx - 3, cx + 1, y - 13 - k, gr[3 if k % 4 else 2])
        c.ellipse(cx - 1, y - 24, 2.6, 2.8, lambda nx, ny, px, py: gr[3])
        c.line(cx + 2, y - 18, cx + 7, y - 28, gr[3])
    else:
        for s in (-1, 1):
            c.rect(cx + s * 2 - 1, y - 9, cx + s * 2 + 1, y, gr[2 if s < 0 else 1])
        for k in range(10):
            c.hline(cx - 4, cx + 4, y - 10 - k, tone(gr, 2 + (k > 7)))
        c.ellipse(cx, y - 23, 3, 3.2, lambda nx, ny, px, py: gr[3 if nx < 0 else 2])
        c.line(cx - 4, y - 17, cx - 9, y - 22, gr[2])
        c.vline(cx - 9, y - 34, y - 20, (220, 226, 232))
        c.hline(cx - 11, cx - 7, y - 22, gr[1])
        c.ellipse(cx + 7, y - 13, 4, 5, lambda nx, ny, px, py: (216, 176, 84) if nx * nx + ny * ny < 0.25 else gr[2])
    c.outline(OUTLINE)
    return c, (cx, yb)


def garden(v):
    """hedges round flower beds, a bench or a pond"""
    c = Canvas(56, 40)
    cx, yb = 27, 36
    hedge = ramp(0x4a8a3c, 4)

    def bush(x0, x1, y):
        for x in range(x0, x1 + 1):
            for k in range(6):
                i = 3 if k == 5 else 2 if k > 2 else 1
                c.put(x, y - k, tone(hedge, i - (hsh(x, y - k, v) % 4 == 0)))
    for y in range(yb - 21, yb - 2):
        for x in range(cx - 17, cx + 18):
            c.put(x, y, (214, 192, 146) if (x - cx) ** 2 < 9 or hsh(x, y) % 9 else (190, 166, 122))
    bush(cx - 20, cx + 20, yb - 20)
    for y in range(yb - 19, yb - 1, 2):
        bush(cx - 20, cx - 17, y)
        bush(cx + 17, cx + 20, y)
    cols = ((236, 90, 100), (250, 214, 90), (244, 240, 250), (190, 120, 226), (250, 150, 180))
    for bx in (cx - 14, cx + 5):
        for y in range(yb - 16, yb - 5):
            for x in range(bx, bx + 10):
                h = hsh(x, y, v)
                c.put(x, y, cols[(h >> 3) % 5] if h % 3 == 0 else tone(hedge, 1 + h % 2))
    if v == 0:
        c.ellipse(cx, yb - 11, 5, 4, lambda nx, ny, x, y: (200, 194, 184) if nx * nx + ny * ny > 0.62 else (84, 164, 206) if (x + y) % 5 else (180, 226, 240))
    else:
        for k in range(16):                            # a clipped tree in the middle
            w = 5.5 * (1 - k / 17)
            for x in range(int(cx - w), int(cx + w) + 1):
                c.put(x, yb - 10 - k, tone(hedge, 3 if x < cx - w * 0.2 else 2 if x < cx + w * 0.5 else 1))
        c.vline(cx, yb - 10, yb - 8, (110, 76, 46))
    bush(cx - 20, cx - 5, yb)
    bush(cx + 5, cx + 20, yb)
    c.outline(OUTLINE)
    return c, (cx, yb)


def arena():
    c = Canvas(80, 64)
    cx, yb = 39, 58
    st = ramp(0xd0bc98, 5)

    def ring(nx, ny, x, y):
        r = math.sqrt(nx * nx + ny * ny)
        if r < 0.55:
            return (222, 194, 136) if hsh(x, y) % 7 else (198, 166, 110)
        k = int((r - 0.55) / 0.09)
        if ny > 0.1 and r > 0.86:
            return None
        i = 3 - k % 2 - (nx > 0.4)
        if hsh(x // 2, y // 2, 7) % 4 == 0 and k % 2:
            return ((206, 70, 60), (70, 110, 180), (230, 200, 120), TEAM(220))[hsh(x // 2, y // 2, 8) % 4]
        return tone(st, i)
    c.ellipse(cx, yb - 18, 32, 17, ring)
    for x in range(cx - 32, cx + 33):                  # the outer wall in front, with arches
        nx = (x - cx) / 32
        y1 = yb - 18 + 17 * math.sqrt(max(0, 1 - nx * nx))
        for y in range(int(y1) - 11, int(y1) + 1):
            k = (x - cx + 32) % 8
            arch = 2 <= k <= 5 and y > y1 - 7 and not (y < y1 - 6 + 1 and k in (2, 5))
            if nx * nx > 0.97:
                continue
            c.put(x, y, (64, 48, 40) if arch else tone(st, (3 if nx < -0.3 else 2 if nx < 0.4 else 1) - (y % 4 == 3)))
    c.rect(cx - 4, yb - 10, cx + 4, yb - 1, (52, 38, 32))
    for s in (-1, 1):
        flagpole(c, cx + s * 24, yb - 30, 10)
        for y in range(9):
            c.put(cx + s * 7, yb - 11 + y, TEAM(230))
            c.put(cx + s * 7 + 1, yb - 11 + y, TEAM(180))
    c.outline(OUTLINE)
    return c, (cx, yb)


# ------------------------------------------------------------- the harbour

def lighthouse(f):
    c = Canvas(40, 76)
    cx, yb = 18, 70
    r = 0
    for y in range(yb - 40, yb + 1):
        half = 4 + (y - yb + 40) * 3 / 40
        for x in range(int(cx - half), int(cx + half) + 1):
            nx = (x - cx) / half
            band = ((yb - y) // 9) % 2
            i = 3 if nx < -0.3 else 2 if nx < 0.35 else 1
            c.put(x, y, TEAM((110, 150, 200, 236)[i]) if band else tone(ramp(0xf0ece0, 4), i))
    c.rect(cx - 6, yb - 42, cx + 6, yb - 41, (110, 100, 96))
    lit = (255, 246, 190) if f else (255, 224, 130)
    c.rect(cx - 3, yb - 48, cx + 3, yb - 43, lit)
    c.a[yb - 48:yb - 42, cx - 3:cx + 4, 3] = 254
    for x in (cx - 3, cx, cx + 3):
        c.vline(x, yb - 48, yb - 43, (90, 80, 76))
    for k in range(6):
        c.hline(cx - 5 + k, cx + 5 - k, yb - 49 - k, TEAM(220 - k * 6))
    c.put(cx, yb - 55, (240, 206, 96))
    c.rect(cx - 2, yb - 6, cx + 1, yb, (92, 60, 38))
    c.rect(cx - 1, yb - 24, cx, yb - 22, WINDOW)
    for k in range(9):                                 # the rocks it stands on
        rock(c, cx - 11 + k * 3, yb + 1 - (k % 2), 2.6, 2, 0x8c867e, k)
    c.outline(OUTLINE)
    return c, (cx, yb)


def pier():
    """a landing stage with a crane, a shed and goods"""
    c = Canvas(64, 44)
    cx, yb = 31, 38
    pl = ramp(0xa87848, 4)
    for x in range(4, 60, 9):
        c.vline(x, yb - 3, yb + 2, (76, 52, 34))
        c.vline(x + 1, yb - 3, yb + 2, (100, 70, 44))
    for y in range(yb - 10, yb - 2):
        for x in range(2, 61):
            c.put(x, y, pl[1] if x % 4 == 3 else pl[3] if y == yb - 10 else pl[2] if hsh(x // 4, y) % 5 else pl[1])
    c.hline(2, 60, yb - 2, pl[0])
    m = Mat(0xb8a078, None, 0x6a4a2c, plank=True)
    wallbox(c, m, 34, 51, yb - 6, 9)
    ridge(c, m, 32, 54, yb - 14, 9, 4)
    doorway(c, m, 41, yb - 6, 4, 6)
    c.vline(12, yb - 28, yb - 8, (122, 86, 54))        # the crane
    c.vline(13, yb - 28, yb - 8, (92, 64, 40))
    c.line(12, yb - 27, 24, yb - 32, (140, 100, 62))
    c.vline(23, yb - 31, yb - 19, (210, 200, 170))
    c.rect(20, yb - 18, 26, yb - 13, (176, 126, 74))
    c.hline(20, 26, yb - 16, (120, 82, 48))
    for x, col in ((5, (150, 100, 58)), (28, (168, 118, 70))):
        c.rect(x, yb - 12, x + 4, yb - 8, col)
        c.hline(x, x + 4, yb - 10, (92, 90, 92))
    c.outline(OUTLINE)
    return c, (cx, yb)


def ship(f):
    """a trading ship of a large harbour: two masts"""
    c = Canvas(64, 60)
    yb = 54
    h = ramp(0x8a5a34, 4)
    c.poly([(3, yb - 12), (8, yb - 9), (48, yb - 9), (60, yb - 15), (54, yb), (12, yb)], lambda x, y: h[1] if (y + yb) % 4 == 3 else h[3] if y < yb - 8 else h[2] if y < yb - 3 else h[0])
    c.rect(3, yb - 17, 13, yb - 11, h[2])              # the stern castle
    c.hline(2, 14, yb - 18, TEAM(220))
    c.rect(6, yb - 15, 7, yb - 14, WINDOW)
    c.hline(10, 52, yb - 6, TEAM(200))
    for mx, top, w in ((22, 46, 9), (40, 40, 7)):
        c.vline(mx, yb - top, yb - 9, (110, 76, 46))
        for k in range(top - 20):
            b = math.sin(k / (top - 20) * math.pi) * (2 + f)
            for x in range(int(mx - w + b), int(mx + w + b) + 1):
                stripe = ((x - mx + 30) // 4) % 2
                c.put(x, yb - top + 4 + k, TEAM(225 - (x > mx) * 40) if stripe else (246, 240, 224) if x < mx + 3 else (214, 204, 184))
        c.hline(mx - w, mx + w, yb - top + 3, (110, 76, 46))
        c.hline(mx + 1, mx + 5, yb - top - 1, TEAM(230))
        c.hline(mx + 1, mx + 4, yb - top, TEAM(190))
    c.line(55, yb - 14, 62, yb - 19, (110, 76, 46))
    c.outline(OUTLINE)
    return c, (31, yb)


# ------------------------------------------------------------------ burnt

def char(c, seed):
    """what a fire leaves of a building: its frame"""
    out = Canvas(c.w, c.h)
    ys = [y for y in range(c.h) if c.a[y, :, 3].any()]
    y0, y1 = ys[0], ys[-1]
    for y in range(y0, y1 + 1):
        f = (y1 - y) / max(1, y1 - y0)
        for x in range(c.w):
            if not c.a[y, x, 3]:
                continue
            post = (x + seed) % 7 < 2 and hsh(x // 7, 3, seed) % 100 > f * 90 - 8
            beam = (y1 - y) % 9 == 6 and f < 0.55 and hsh(x // 5, y, seed) % 4
            wall = f < 0.12 + 0.3 * (hsh(x // 4, seed) % 100) / 100
            if post or beam or wall:
                k = hsh(x, y, seed)
                col = (52, 44, 44) if k % 3 else (34, 28, 30)
                if x > 0 and not c.a[y, x - 1, 3]:
                    col = (88, 78, 74)
                out.put(x, y, col)
                if f < 0.4 and k % 23 == 0:
                    out.put(x, y, (255, 120, 40), 254)
    for x in range(c.w):
        if c.a[y1, x, 3] or c.a[max(0, y1 - 2), x, 3]:
            out.put(x, y1, (70, 62, 60) if hsh(x, 1) % 2 else (46, 40, 40))
    out.outline((22, 18, 20))
    return out


def draw(sheet):
    kinds = (("hut", 2), ("house", 3), ("manor", 2), ("hall", 1), ("keep", 1))
    for name, m in (("folk", FOLK),):
        for tier, (k, n) in enumerate(kinds):
            for v in range(n):
                c, foot = (hut_of, house_of, manor_of)[tier](m, v) if tier < 3 else (hall_of(m) if tier == 3 else keep_of(m))
                c.outline(OUTLINE)
                sheet.add(f"{k}_{name}_{v}", c, foot)
    for name, fn in (("grim", grim), ("sylvan", sylvan), ("stout", stout), ("orc", orc), ("ogre", ogre), ("sky", sky), ("mer", mer)):
        for tier, (k, n) in enumerate(kinds):
            for v in range(n):
                c, foot = fn(tier, v)
                c.outline(OUTLINE)
                sheet.add(f"{k}_{name}_{v}", c, foot)
    for k in range(2):
        for d in ("h", "v", "c"):
            sheet.add(f"wall_{d}{k}", *wall_piece(d, k == 0))
        sheet.add(f"gate{k}", *gate(k == 0))
        sheet.add(f"garden{k}", *garden(k))
        sheet.add(f"lighthouse{k}", *lighthouse(k))
        sheet.add(f"ship{k}", *ship(k))
    for k in range(4):
        sheet.add(f"fountain{k}", *fountain(k))
    for k in range(3):
        sheet.add(f"statue{k}", *statue(k))
    sheet.add("arena", *arena())
    sheet.add("pier", *pier())
    for i, src in enumerate((house_of(FOLK, 0), house_of(FOLK, 2), hall_of(FOLK))):
        sheet.add(f"charred{i}", char(src[0], i + 1), src[1])
