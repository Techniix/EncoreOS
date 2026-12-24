"""
Grace & Dread art: creatures (creatures.png), facing right, two frames each
(the game flips them and steps between the frames). Named by kind:
creature_<kind><frame>, for example creature_wolf1.

Copyright (c) 2026 Techniix
SPDX-License-Identifier: MIT
"""
import math
from pixel import Canvas, ramp, shade, hsh, OUTLINE

LIGHT = (-0.55, -0.83)


def blob(c, cx, cy, rx, ry, base, n=4):
    t = ramp(base, n)

    def col(nx, ny, x, y):
        lit = -(nx * LIGHT[0] + ny * LIGHT[1]) * 0.8 + math.sqrt(max(0, 1 - nx * nx - ny * ny)) * 0.4
        return t[int(max(0, min(n - 1, (lit + 0.3) * n * 0.9)))]
    c.ellipse(cx, cy, rx, ry, col)
    return t


def legs4(c, x0, x1, y_top, y_foot, col, frame, thick=1):
    d = ramp(col, 3)
    for i, x in enumerate((x0, x0 + 2, x1 - 2, x1)):
        step = (1 if (i % 2) == frame else 0)
        for y in range(y_top, y_foot + 1):
            for k in range(thick):
                c.put(x + k + (step if y > y_top + 1 else 0), y, d[1] if i in (0, 2) else d[0])
        c.put(x + (step), y_foot + 1, (40, 30, 24))


def quadruped(frame, body, size=(14, 7), head=None, legs=4, leg_col=None, tail=0, ears=None, horns=None,
              spots=None, belly=None, leg_len=4, neck=0):
    W, H = size[0] + 14, size[1] + leg_len + 12
    c = Canvas(W, H)
    bw, bh = size
    fy = H - 3
    by = fy - leg_len - bh // 2
    bx = W // 2 - 1
    legs4(c, bx - bw // 2 + 2, bx + bw // 2 - 2, by + bh // 2 - 1, fy, leg_col or shade_hex(body, 0.7), frame)
    t = blob(c, bx, by, bw / 2, bh / 2, body)
    if belly:
        for x in range(bx - bw // 2 + 2, bx + bw // 2 - 1):
            c.put(x, by + bh // 2 - 1, rgb(belly))
    if spots:
        for k in range(5):
            c.put(bx - bw // 2 + 2 + (hsh(k, 3) % bw - 2), by - 1 + hsh(k, 7) % 3, rgb(spots))
            c.put(bx - bw // 2 + 3 + (hsh(k, 3) % bw - 2), by - 1 + hsh(k, 7) % 3, rgb(spots))
    if tail:
        for k in range(tail):
            c.put(bx - bw // 2 - 1 - k // 2, by - 1 - k + (k * k) // 6, t[1])
    # head and neck
    hx, hy = bx + bw // 2 + 1, by - 2 - neck
    if neck:
        for k in range(neck + 2):
            c.put(hx - 1, by - k, t[2])
            c.put(hx, by - k, t[1])
    hw, hh, hb = head or (5, 4, body)
    ht = blob(c, hx + hw // 2 - 1, hy, hw / 2, hh / 2, hb)
    c.put(hx + hw // 2, hy - 1, (24, 20, 20))                  # an eye
    c.put(hx + hw - 1, hy + hh // 2 - 1, ht[0])                # a nose
    if ears:
        c.put(hx, hy - hh // 2 - 1, rgb(ears))
        c.put(hx + 1, hy - hh // 2 - 2 if ears else 0, rgb(ears))
    if horns:
        hc = rgb(horns)
        for k in range(3):
            c.put(hx + k // 2, hy - hh // 2 - 1 - k, hc)
            c.put(hx - 1 - k // 2, hy - hh // 2 - 1 - k, hc)
    c.outline(OUTLINE)
    return c, (bx, fy + 1)


def rgb(h):
    return ((h >> 16) & 255, (h >> 8) & 255, h & 255)


def shade_hex(h, f):
    r = shade(rgb(h), f)
    return (r[0] << 16) | (r[1] << 8) | r[2]


def bird(frame, body, wing, size=6, beak=0xe8a020, flying=True):
    c = Canvas(size * 3 + 4, size * 2 + 6)
    cx, cy = c.w // 2, c.h // 2
    blob(c, cx, cy, size / 2 + 1, size / 3 + 1, body)
    blob(c, cx + size // 2 + 1, cy - 1, 2, 2, body)
    c.put(cx + size // 2 + 3, cy - 1, rgb(beak))
    c.put(cx + size // 2 + 1, cy - 2, (20, 20, 20))
    w = ramp(wing, 3)
    up = frame == 0
    for k in range(size + 1):
        y = cy - 1 - (size - k) // 2 if up else cy + 1 + (size - k) // 3
        c.put(cx - 1 - k // 2, y if flying else cy, w[2 if up else 1])
        c.put(cx - k // 2, y + (1 if up else -1) if flying else cy + 1, w[1])
    c.outline(OUTLINE)
    return c, (cx, c.h - 1)


def humanoid(frame, skin, cloth, eyes=(20, 20, 20), tall=16, wide=3, glow=None, ragged=False, bones=False):
    W, H = 18, tall + 8
    c = Canvas(W, H)
    fx, fy = 8, H - 3
    legs, torso, head = tall // 4, tall * 3 // 8, 5
    sk, cl = ramp(skin, 3), ramp(cloth, 3)
    off = [(0, 0), (-1, 1)][frame]
    for side, dx in enumerate((-1, 1)):
        for y in range(fy - legs + 1, fy + 1):
            c.put(fx + dx + (off[side] if y > fy - 2 else 0), y, cl[0] if not bones else sk[1])
    top = fy - legs - torso
    for y in range(top + 1, fy - legs + 1):
        for x in range(fx - wide, fx + wide + 1):
            if bones and (x + y) % 2:
                continue
            col = cl[2] if x == fx - wide else cl[0] if x == fx + wide else cl[1]
            if ragged and y == fy - legs and (x % 2):
                continue
            c.put(x, y, col)
    for y in range(top + 1, top + torso):
        c.put(fx - wide - 1, y + frame, sk[1])
        c.put(fx + wide + 1, y, sk[0])
    for y in range(top - head + 1, top + 1):
        for x in range(fx - 2, fx + 3):
            c.put(x, y, sk[2] if x < fx else sk[1])
    ey = top - head + 3
    c.put(fx + 1, ey, eyes, 254 if glow else 255)
    c.put(fx + 2, ey, eyes, 254 if glow else 255)
    c.outline(OUTLINE)
    return c, (fx, fy + 1)


def fish(frame):
    c = Canvas(14, 8)
    blob(c, 6, 4, 4.5, 2.2, 0x70a8d8)
    tail = [(1, 2), (0, 1), (1, 6), (0, 7)] if frame else [(1, 3), (0, 2), (1, 5), (0, 6)]
    for x, y in tail:
        c.put(x, y, (90, 140, 190))
    c.put(9, 3, (20, 20, 30))
    c.outline((24, 40, 60))
    return c, (6, 7)


def crab(frame):
    c = Canvas(14, 9)
    blob(c, 7, 5, 4, 2.5, 0xd84828)
    for k, x in enumerate((3, 5, 9, 11)):
        c.put(x + (frame if k % 2 else 0), 8, (160, 40, 20))
    c.put(2, 3 - frame, (230, 80, 50))
    c.put(12, 3 - frame, (230, 80, 50))
    c.put(1, 2 - frame, (230, 80, 50))
    c.put(13, 2 - frame, (230, 80, 50))
    c.put(6, 3, (20, 20, 20))
    c.put(8, 3, (20, 20, 20))
    c.outline(OUTLINE)
    return c, (7, 8)


def frog(frame):
    c = Canvas(10, 8)
    blob(c, 5, 5 - frame, 3.5, 2.2, 0x4a9a3a)
    c.put(3, 3 - frame, (240, 240, 200))
    c.put(7, 3 - frame, (240, 240, 200))
    c.put(3, 3 - frame, (20, 20, 20))
    c.put(7, 3 - frame, (20, 20, 20))
    c.put(1, 7, (60, 120, 50))
    c.put(9, 7, (60, 120, 50))
    c.outline(OUTLINE)
    return c, (5, 7)


def slime(frame):
    c = Canvas(14, 12)
    blob(c, 7, 7 + frame, 5.5, 3.5 - frame * 0.5, 0x48b848)
    c.put(5, 6 + frame, (20, 40, 20))
    c.put(9, 6 + frame, (20, 40, 20))
    c.put(4, 5 + frame, (200, 255, 200))
    c.outline((20, 60, 20))
    return c, (7, 11)


def serpent(frame):
    c = Canvas(30, 14)
    t = ramp(0x2a6a6a, 4)
    for x in range(2, 26):
        y = 8 + int(2.5 * math.sin((x + frame * 3) * 0.5))
        for k in range(3):
            c.put(x, y + k, t[2 - k if k < 3 else 0])
    blob(c, 26, 6 + int(2.5 * math.sin((26 + frame * 3) * 0.5)) - 1, 3, 2.5, 0x3a8a7a)
    c.put(27, 5, (255, 224, 64), 254)
    c.outline((10, 30, 30))
    return c, (15, 12)


def sandworm(frame):
    c = Canvas(20, 18)
    t = ramp(0xb08848, 4)
    for k in range(5):
        blob(c, 10 + (k % 2) * frame, 15 - k * 2.5, 5 - k * 0.5, 2.2, 0xb08848 if k % 2 else 0xc09858)
    blob(c, 10, 3, 3.5, 2.5, 0x6a2a18)
    c.put(9, 3, (255, 96, 64), 254)
    c.put(11, 3, (255, 96, 64), 254)
    c.outline(OUTLINE)
    _ = t
    return c, (10, 17)


def dragon(frame):
    c = Canvas(40, 30)
    green = 0x3a8a3a
    t = ramp(green, 4)
    blob(c, 18, 18, 9, 5, green)
    # neck and head
    for k in range(6):
        c.put(25 + k, 15 - k, t[2])
        c.put(26 + k, 15 - k, t[1])
    blob(c, 33, 8, 3.5, 2.5, green)
    c.put(34, 7, (248, 224, 64), 254)
    c.put(37, 9, (200, 60, 40))
    # tail
    for k in range(10):
        c.put(9 - k, 18 + k // 3, t[1])
        c.put(9 - k, 19 + k // 3, t[0])
    # wings
    w = ramp(0x8a2020, 3)
    tip = (6, 2) if frame == 0 else (8, 12)
    c.poly([(14, 15), (22, 15), (tip[0] + 18, tip[1]), (tip[0], tip[1])], lambda x, y: w[1] if (x + y) % 3 else w[0])
    legs4(c, 12, 22, 22, 26, 0x2a6a2a, frame, 2)
    c.outline(OUTLINE)
    return c, (18, 27)


def phoenix(frame):
    c, foot = bird(frame, 0xff6020, 0xffb030, size=10, beak=0xffe060)
    for y in range(c.h):
        for x in range(c.w):
            if c.a[y, x, 3] and tuple(c.a[y, x, :3]) != OUTLINE:
                c.a[y, x, 3] = 254
    return c, foot


def visitor(frame):
    c = Canvas(30, 14)
    t = ramp(0xa8b0b8, 4)
    c.ellipse(15, 9, 13, 3, lambda nx, ny, x, y: t[3] if ny < -0.3 else t[2] if ny < 0.4 else t[0])
    c.ellipse(15, 6, 5, 3.5, lambda nx, ny, x, y: (200, 240, 255) if ny < 0 else None)
    for k in range(5):
        c.put(5 + k * 5, 9, (96, 255, 144) if (k + frame) % 2 else (40, 160, 90), 254)
    c.outline(OUTLINE)
    return c, (15, 13)


def treant(frame):
    c = Canvas(22, 30)
    bark = ramp(0x6a4a2a, 3)
    for y in range(10, 27):
        for x in range(8, 14):
            c.put(x, y, bark[2] if x < 10 else bark[1] if x < 12 else bark[0])
    for k in range(5):
        c.put(7 - k // 2 + frame, 14 + k, bark[1])
        c.put(14 + k // 2, 14 + k - frame, bark[0])
    c.put(9 - frame, 27, bark[0])
    c.put(13 + frame, 27, bark[0])
    for (x, y, r) in [(11, 7, 6), (6, 9, 4), (16, 9, 4)]:
        blob(c, x, y, r, r * 0.8, 0x3a7a30)
    c.put(9, 15, (208, 240, 96), 254)
    c.put(12, 15, (208, 240, 96), 254)
    c.outline(OUTLINE)
    return c, (11, 28)


def golem(frame):
    c = Canvas(20, 24)
    for (x, y, rx, ry) in [(10, 14, 6, 6), (10, 5, 4, 3.5)]:
        blob(c, x, y, rx, ry, 0x8a8478)
    for (x, y) in [(3, 13), (17, 13)]:
        blob(c, x, y + frame, 2.5, 4, 0x7a7468)
    for x in (7, 13):
        c.rect(x - 1, 19, x + 1, 22 - (frame if x == 7 else 0), (100, 96, 88))
    c.put(9, 5, (255, 144, 48), 254)
    c.put(11, 5, (255, 144, 48), 254)
    c.put(10, 12, (255, 144, 48), 254)
    c.outline(OUTLINE)
    return c, (10, 23)


def caravan(frame):
    c = Canvas(30, 20)
    wood = ramp(0x8a5a2a, 3)
    c.rect(10, 9, 25, 13, wood[1])
    c.hline(10, 25, 9, wood[2])
    c.ellipse(17.5, 8, 7.5, 5, lambda nx, ny, x, y: (232, 220, 192) if ny < 0.4 and nx < 0.4 else (200, 188, 160) if ny < 0.4 else None)
    for x in (13, 22):
        c.ellipse(x, 15, 2, 2, lambda nx, ny, px, py: (60, 40, 24) if nx * nx + ny * ny > 0.3 else (140, 110, 70))
    ox, oy = 5, 11
    blob(c, ox, oy, 4, 2.5, 0x7a5a3a)
    blob(c, ox - 4, oy - 2, 2, 1.5, 0x7a5a3a)
    legs4(c, ox - 2, ox + 2, oy + 2, 16, 0x5a4028, frame)
    c.outline(OUTLINE)
    return c, (15, 18)


def forsaken(frame):
    c, foot = humanoid(frame, 0x8a8a98, 0x3a2a3a, eyes=(200, 64, 255), tall=22, wide=4, glow=True, ragged=True)
    for y in range(c.h):
        for x in range(c.w):
            if c.a[y, x, 3] and (x + y + frame) % 7 == 0:
                c.a[y, x, :3] = (120, 60, 160)
    return c, foot


def draw(sheet):
    kinds = {
        "sheep": lambda f: quadruped(f, 0xf0ece0, (12, 7), head=(4, 4, 0x2a2420), belly=0xd8d0c0, leg_col=0x2a2420, leg_len=3),
        "deer": lambda f: quadruped(f, 0xa86a38, (13, 6), head=(4, 4, 0xa86a38), horns=0x9a8060, leg_len=6, neck=3, belly=0xe8d8b8),
        "wolf": lambda f: quadruped(f, 0x8a8a92, (14, 6), head=(5, 4, 0x8a8a92), tail=5, ears=0x6a6a72, leg_len=5),
        "bear": lambda f: quadruped(f, 0x6a4428, (16, 9), head=(6, 5, 0x6a4428), ears=0x4a2e1a, leg_len=4),
        "rabbit": lambda f: quadruped(f, 0xc8b8a0, (7, 5), head=(3, 3, 0xc8b8a0), ears=0xc8b8a0, leg_len=2),
        "fox": lambda f: quadruped(f, 0xd8742a, (11, 5), head=(4, 4, 0xd8742a), tail=6, ears=0x3a2418, belly=0xf0f0e8, leg_len=4),
        "boar": lambda f: quadruped(f, 0x6a4a34, (13, 7), head=(5, 4, 0x6a4a34), horns=0xf0ece0, leg_len=3),
        "cow": lambda f: quadruped(f, 0xf0ece4, (16, 8), head=(5, 5, 0xf0ece4), spots=0x2a2420, horns=0xd8d0b0, leg_len=5),
        "chicken": lambda f: bird(f, 0xf4f0e8, 0xd8d0c0, size=5, flying=False),
        "camel": lambda f: quadruped(f, 0xc8a060, (15, 8), head=(5, 4, 0xc8a060), leg_len=7, neck=5),
        "penguin": lambda f: humanoid(f, 0xf4f4f4, 0x1c1c24, tall=10, wide=2),
        "monkey": lambda f: humanoid(f, 0xd8b088, 0x7a5230, tall=11, wide=2),
        "crab": crab,
        "fish": fish,
        "eagle": lambda f: bird(f, 0x6a4a2a, 0x4a3420, size=8),
        "frog": frog,
        "skeleton": lambda f: humanoid(f, 0xe8e4d0, 0xc8c4b0, bones=True),
        "zombie": lambda f: humanoid(f, 0x8aa070, 0x506a40, eyes=(208, 48, 32), ragged=True),
        "demon": lambda f: humanoid(f, 0xc0201c, 0x901410, eyes=(255, 224, 64), tall=18, glow=True),
        "rime": lambda f: humanoid(f, 0xa0d8f0, 0x70b0d8, eyes=(255, 255, 255), glow=True),
        "troll": lambda f: humanoid(f, 0x6a8a6a, 0x5a4a3a, tall=22, wide=4),
        "golem": golem,
        "wraith": lambda f: humanoid(f, 0x5a5a7a, 0x3a3a5a, eyes=(144, 224, 255), glow=True, ragged=True),
        "slime": slime,
        "treant": treant,
        "harpy": lambda f: bird(f, 0xd8b090, 0x8a5a8a, size=9),
        "sandworm": sandworm,
        "serpent": serpent,
        "dragon": dragon,
        "visitor": visitor,
        "titan": lambda f: humanoid(f, 0x8a8a90, 0x6a6a70, eyes=(255, 208, 64), tall=24, wide=5, glow=True),
        "phoenix": phoenix,
        "forsaken": forsaken,
        "caravan": caravan,
    }
    for name, fn in kinds.items():
        for f in range(2):
            c, foot = fn(f)
            sheet.add(f"creature_{name}{f}", c, foot)
