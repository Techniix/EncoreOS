"""
Grace & Dread art: trees, bushes, rocks, grass and crops (nature.png).
16 art pixels make one tile. Light comes from the upper left.

Copyright (c) 2026 Techniix
SPDX-License-Identifier: MIT
"""
import math
import random
from pixel import Canvas, ramp, shade, hsh, OUTLINE

LIGHT = (-0.55, -0.83)


def lobe_colour(nx, ny, tones, x, y, seed):
    """a round clump of leaves: lit by its normal, with leafy texture"""
    nz = math.sqrt(max(0.0, 1 - nx * nx - ny * ny))
    lit = -(nx * LIGHT[0] + ny * LIGHT[1]) * 0.75 + nz * 0.45
    jitter = ((hsh(x, y, seed) & 7) - 3.5) * 0.035
    lit += jitter
    n = len(tones)
    i = int(max(0, min(n - 1, (lit + 0.25) * n * 0.95)))
    return tones[i]


def crown(c, lobes, tones, seed):
    """overlapping lobes drawn back to front, each with a dark rim below"""
    for (cx, cy, r) in sorted(lobes, key=lambda l: l[1]):
        c.ellipse(cx, cy, r, r * 0.92, lambda nx, ny, x, y: lobe_colour(nx, ny, tones, x, y, seed))
        # the lower edge of each clump falls into shadow, in a scalloped line
        for a in range(0, 180, 9):
            t = math.radians(a)
            x = cx + math.cos(t) * (r - 0.6)
            y = cy + math.sin(t) * (r * 0.92 - 0.6)
            if math.sin(t) > 0.35 and (hsh(int(x), int(y), seed) & 3):
                c.put(x, y, tones[0])
    # a few sunlit leaves
    rnd = random.Random(seed)
    for _ in range(len(lobes) * 3):
        cx, cy, r = rnd.choice(lobes)
        a = rnd.uniform(math.pi * 1.0, math.pi * 1.6)
        d = rnd.uniform(0.2, 0.75) * r
        c.put(cx + math.cos(a) * d, cy + math.sin(a) * d, shade(tones[-1], 1.15))


def trunk(c, x, y0, y1, w, bark=0x7a5232):
    tones = ramp(bark, 3)
    for y in range(y0, y1 + 1):
        for i in range(w):
            c.put(x + i, y, tones[2] if i == 0 else tones[0] if i == w - 1 else tones[1])
    # roots
    c.put(x - 1, y1, tones[1])
    c.put(x + w, y1, tones[0])


def broadleaf(seed, leaf=0x6e9a3a, big=False, fruit=False):
    rnd = random.Random(seed)
    W, H = (30, 34) if big else (24, 28)
    c = Canvas(W, H)
    cx = W // 2
    trunk(c, cx - 1, H - 13, H - 2, 3)
    tones = ramp(leaf, 5)
    r = 7 if big else 5.5
    top = H - 9 - r * 1.6
    lobes = [(cx + rnd.uniform(-1, 1), top, r)]
    for k in range(4 + big * 2):
        a = rnd.uniform(0, math.tau)
        lobes.append((cx + math.cos(a) * r * 0.75, top + 1.5 + math.sin(a) * r * 0.55, r * rnd.uniform(0.62, 0.82)))
    crown(c, lobes, tones, seed)
    if fruit:
        for _ in range(4):
            a, d = rnd.uniform(0, math.tau), rnd.uniform(0.3, 0.8) * r
            c.put(cx + math.cos(a) * d, top + 1 + math.sin(a) * d * 0.8, (214, 70, 52))
    c.outline((30, 44, 22))
    return c, (cx, H - 2)


def pine(seed, needles=0x3f6e4a, snow=False):
    W, H = 18, 30
    c = Canvas(W, H)
    cx = W // 2
    trunk(c, cx - 1, H - 6, H - 2, 2, 0x6a4a2e)
    tones = ramp(needles, 4)
    tiers = 4
    for t in range(tiers):
        ty = 3 + t * 5
        hw = 2.5 + t * 1.6
        for y in range(ty, ty + 7):
            f = (y - ty) / 6.0
            half = hw * f + 1
            for x in range(int(cx - half), int(cx + half) + 1):
                nx = (x + 0.5 - cx) / max(half, 1)
                tone = tones[2] if nx < -0.2 else tones[1] if nx < 0.45 else tones[0]
                if y == ty + 6 and (x + t) % 2 == 0:
                    tone = tones[0]
                if nx < -0.55 and y < ty + 4:
                    tone = tones[3]
                c.put(x, y, tone)
        if snow:
            for x in range(int(cx - hw * 0.5) - 1, int(cx + hw * 0.2) + 1):
                c.put(x, ty + 2 + abs(x - cx) // 2, (236, 242, 246))
    c.put(cx, 2, tones[2])
    c.outline((26, 40, 30))
    return c, (cx, H - 2)


def palm(seed):
    rnd = random.Random(seed)
    W, H = 26, 30
    c = Canvas(W, H)
    bark = ramp(0x9a7448, 3)
    lean = rnd.choice([-1, 1])
    pts = []
    for i in range(16):
        x = W // 2 + lean * (i * i) / 60.0
        y = H - 2 - i
        pts.append((x, y))
        c.put(x, y, bark[2] if i % 3 else bark[0])
        c.put(x + 1, y, bark[1] if i % 3 else bark[0])
    tx, ty = pts[-1]
    leaf = ramp(0x6aa040, 4)
    for k, a in enumerate([200, 235, 270, 305, 340, 160, 20]):
        t = math.radians(a)
        for d in range(1, 10):
            droop = d * d / 18.0
            x = tx + math.cos(t) * d
            y = ty + math.sin(t) * d * 0.5 + droop
            c.put(x, y, leaf[2] if d < 5 else leaf[1])
            c.put(x, y + 1, leaf[0])
    for d in (-1, 1):
        c.put(tx + d, ty + 1, (110, 70, 40))
    c.outline((30, 40, 20))
    return c, (W // 2, H - 2)


def acacia(seed):
    W, H = 30, 24
    c = Canvas(W, H)
    cx = W // 2
    bark = ramp(0x6a4a30, 3)
    for i in range(10):
        c.put(cx, H - 2 - i, bark[1])
        c.put(cx + 1, H - 2 - i, bark[0])
    c.line(cx, H - 10, cx - 5, H - 15, bark[1])
    c.line(cx + 1, H - 10, cx + 6, H - 15, bark[0])
    tones = ramp(0x8a9a3a, 4)
    for y in range(H - 20, H - 14):
        half = 12 - abs(y - (H - 17)) * 1.4 + (hsh(y, seed) & 1)
        for x in range(int(cx - half), int(cx + half) + 1):
            top = y < H - 17
            tone = tones[3] if top and x < cx else tones[2] if top else tones[1] if y < H - 15 else tones[0]
            c.put(x, y, tone)
    c.outline((36, 40, 20))
    return c, (cx, H - 2)


def dead(seed, burnt=False):
    rnd = random.Random(seed)
    W, H = 20, 24
    c = Canvas(W, H)
    cx = W // 2
    col = ramp(0x3a3030 if burnt else 0x6a5a6a, 3)
    for i in range(14):
        c.put(cx, H - 2 - i, col[1])
        c.put(cx + 1, H - 2 - i, col[0])
    for k in range(4):
        y = H - 8 - k * 3
        d = rnd.choice([-1, 1])
        c.line(cx, y, cx + d * rnd.randint(3, 6), y - rnd.randint(2, 4), col[2 if d < 0 else 0])
    c.outline((24, 18, 20))
    return c, (cx, H - 2)


def bush(seed, leaf=0x6e9a3a, berries=False):
    rnd = random.Random(seed)
    c = Canvas(14, 10)
    tones = ramp(leaf, 4)
    lobes = [(4.5, 6, 3.4), (9.5, 6, 3.4), (7, 4, 3.6)]
    crown(c, lobes, tones, seed)
    if berries:
        for _ in range(4):
            c.put(rnd.randint(3, 10), rnd.randint(3, 7), (200, 50, 60))
    c.outline((30, 44, 22))
    return c, (7, 9)


def rock(seed, size=1, base=0x8e8a84):
    W, H = (10, 8) if size == 1 else (16, 12)
    c = Canvas(W, H)
    tones = ramp(base, 4)
    rx, ry = (W / 2 - 1.2), (H / 2 - 0.8)
    def col(nx, ny, x, y):
        lit = -(nx * -0.6 + ny * -0.8)
        i = 3 if lit > 0.45 else 2 if lit > -0.1 else 1 if lit > -0.6 else 0
        if (hsh(x, y, seed) & 15) == 0:
            i = max(0, i - 1)
        return tones[i]
    c.ellipse(W / 2, H / 2 + 0.5, rx, ry, col)
    if size > 1:
        c.ellipse(W / 2 + 3, H / 2 + 2, rx * 0.55, ry * 0.55, col)
    c.outline(OUTLINE)
    return c, (W // 2, H - 1)


def tuft(seed, base=0x6e8a43):
    c = Canvas(7, 5)
    tones = ramp(base, 3)
    for i, h in enumerate([2, 4, 3, 4, 2]):
        x = 1 + i
        for y in range(5 - h, 5):
            c.put(x, y, tones[2] if y < 5 - h + 1 else tones[1] if i % 2 else tones[0])
    return c, (3, 4)


def flowers(seed):
    rnd = random.Random(seed)
    c = Canvas(7, 5)
    col = rnd.choice([(244, 236, 220), (244, 214, 80), (232, 120, 160), (150, 160, 240)])
    for _ in range(3):
        x, y = rnd.randint(1, 5), rnd.randint(1, 3)
        c.put(x, y + 1, (80, 120, 50))
        c.put(x, y, col)
    return c, (3, 4)


def wheat(seed):
    c = Canvas(6, 8)
    tones = ramp(0xd8b24a, 3)
    for i in range(3):
        x = 1 + i * 2
        for y in range(2 + (i % 2), 8):
            c.put(x, y, (150, 140, 60) if y > 4 else tones[2] if (y + i) % 2 else tones[1])
    return c, (3, 7)


def reeds(seed):
    c = Canvas(7, 9)
    for i, h in enumerate([6, 8, 5, 7]):
        x = 1 + i + (i > 1)
        for y in range(9 - h, 9):
            c.put(x, y, (96, 128, 60) if y > 9 - h + 1 else (120, 84, 50))
    return c, (3, 8)


def cactus(seed):
    c = Canvas(10, 14)
    tones = ramp(0x5a9a48, 3)
    c.rect(4, 2, 6, 13, tones[1])
    c.vline(4, 2, 13, tones[2])
    c.rect(1, 5, 2, 9, tones[1])
    c.hline(1, 4, 9, tones[1])
    c.rect(8, 4, 9, 7, tones[0])
    c.hline(6, 9, 7, tones[0])
    c.outline((30, 50, 26))
    return c, (5, 13)


def draw(sheet):
    biomes = {
        "temperate": dict(fn=lambda s: broadleaf(s, 0x6e9a3a, fruit=s % 4 == 0)),
        "jungle": dict(fn=lambda s: broadleaf(s, 0x3e8a3c, big=True)),
        "tundra": dict(fn=lambda s: pine(s, 0x3f6e4a, snow=True)),
        "desert": dict(fn=palm),
        "savanna": dict(fn=acacia),
        "corrupt": dict(fn=lambda s: broadleaf(s, 0x7a4a8a) if s % 2 else dead(s)),
    }
    for name, b in biomes.items():
        for v in range(6):
            c, foot = b["fn"](1000 + v * 37 + len(name))
            sheet.add(f"tree_{name}{v}", c, foot)
    for v in range(4):
        c, foot = pine(500 + v, 0x3f6e4a)
        sheet.add(f"pine{v}", c, foot)
    for v in range(3):
        c, foot = dead(700 + v, burnt=True)
        sheet.add(f"burnt{v}", c, foot)
    for v in range(4):
        c, foot = bush(800 + v, berries=v == 1)
        sheet.add(f"bush{v}", c, foot)
    for v in range(4):
        c, foot = rock(900 + v, 1 + (v >= 2))
        sheet.add(f"rock{v}", c, foot)
    for v in range(3):
        c, foot = rock(950 + v, 2, 0x9a8ea8)
        sheet.add(f"crag{v}", c, foot)
    for v in range(4):
        c, foot = tuft(v)
        sheet.add(f"tuft{v}", c, foot)
    for v in range(4):
        c, foot = flowers(40 + v)
        sheet.add(f"flowers{v}", c, foot)
    c, foot = wheat(0)
    sheet.add("wheat", c, foot)
    c, foot = reeds(0)
    sheet.add("reeds", c, foot)
    c, foot = cactus(0)
    sheet.add("cactus", c, foot)


def mountain(seed, snow=True, purple=True):
    """a peak in the concept pictures' style: a lit lilac face on the left,
    a deep shadowed face on the right, ridges, snow on top"""
    rnd = random.Random(seed)
    W, H = 40, 34
    c = Canvas(W, H)
    apex_x = W // 2 + rnd.randint(-4, 4)
    apex_y = 2 + rnd.randint(0, 4)
    left = ramp(0xb39596 if purple else 0x9a948a, 4)
    right = ramp(0x6e5d65 if purple else 0x6a6660, 4)
    base_l, base_r = 1, W - 2
    ridge = []
    x = apex_x
    for y in range(apex_y, H - 1):
        x += rnd.choice([0, 0, 1, -1]) * 0.5
        ridge.append(x)
    for y in range(apex_y, H - 1):
        f = (y - apex_y) / (H - 2 - apex_y)
        lx = apex_x - (apex_x - base_l) * f
        rx = apex_x + (base_r - apex_x) * f
        rdg = ridge[y - apex_y]
        for xx in range(int(lx), int(rx) + 1):
            lit = xx < rdg
            t = left if lit else right
            i = 2 if lit else 1
            # gullies running down the faces
            g = (xx * 3 + y * (1 if lit else -1)) % 9
            if g == 0:
                i -= 1
            if lit and (hsh(xx, y, seed) & 15) == 0:
                i += 1
            if y > H - 6:
                i = max(0, i - 1)
            col = t[max(0, min(3, i))]
            cap = snow and f < 0.38 + 0.08 * math.sin(xx * 1.3 + seed)
            if cap:
                col = (240, 244, 248) if lit else (196, 206, 224)
            c.put(xx, y, col)
    c.outline((40, 30, 40))
    return c, (W // 2, H - 2)


def _draw_mountains(sheet):
    for v in range(4):
        c, foot = mountain(300 + v * 11, snow=True)
        sheet.add(f"mountain{v}", c, foot)
    for v in range(3):
        c, foot = mountain(400 + v * 7, snow=False)
        sheet.add(f"hill_peak{v}", c, foot)


_old_draw = draw


def draw(sheet):  # noqa: F811
    _old_draw(sheet)
    _draw_mountains(sheet)
