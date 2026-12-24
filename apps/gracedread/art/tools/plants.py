"""
Grace & Dread art: what grows, and small things about a town (plants.png), in
the finish of the painted land: domes of overlapping clumps of leaves lit
from the upper left, rooted trunks, dark green outlines. These take the
place of the first drawings under the same names.
16 art pixels make one tile.

Copyright (c) 2026 Techniix
SPDX-License-Identifier: MIT
"""
import math
from pixel import Canvas, ramp, shade, rgb, hsh, OUTLINE, TEAM, WINDOW

LEAF_OUT = (28, 52, 34)


def leaves(base, n=6):
    b = rgb(base) if isinstance(base, int) else base
    return [shade(b, f) for f in (0.46, 0.62, 0.80, 1.0, 1.20, 1.42)]


def foliage(c, inside, x0, y0, x1, y1, tones, seed, cw=7, ch=5):
    """fill a shape with clumps in rows, each lapping over the one above.
    inside(x, y) gives None, or (nx, ny) from -1 to 1 for the light"""
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            p = inside(x + 0.5, y + 0.5)
            if p is None:
                continue
            best = None
            for row in range((y - y0) // ch + 1, (y - y0) // ch - 3, -1):
                off = (row % 2) * cw / 2
                for col in (int((x - x0 - off) // cw), int((x - x0 - off) // cw) + 1):
                    j = hsh(col, row, seed)
                    cx = x0 + off + col * cw + (j % 3) - 1
                    cy = y0 + row * ch + ((j >> 3) % 3) - 1
                    dx, dy = (x + 0.5 - cx) / (cw * 0.62), (y + 0.5 - cy) / (ch * 0.95)
                    if dx * dx + dy * dy <= 1.0 and (best is None or cy > best[0]):
                        best = (cy, dx, dy, j)
            nx, ny = p
            g = -(nx * 0.55 + ny * 0.80) * 0.5 + 0.52            # the light on the whole
            if best:
                _, dx, dy, j = best
                v = g * 4.0 - dy * 1.05 - dx * 0.35 + ((j >> 6) % 3 - 1) * 0.28 + 0.55
            else:
                v = g * 4.0 - 1.2
            c.put(x, y, tones[max(0, min(5, int(v)))])


def roots(c, cx, y0, y1, w, bark):
    t = ramp(bark, 4)
    for y in range(y0, y1 + 1):
        f = (y - y0) / max(1, y1 - y0)
        half = w / 2 + max(0, f - 0.62) * w * 1.1
        for x in range(int(cx - half), int(cx + half) + 1):
            nx = (x + 0.5 - cx) / (half + 0.5)
            i = 3 if nx < -0.45 else 2 if nx < 0.15 else 1 if nx < 0.6 else 0
            if y < y0 + 4:
                i -= 1                                 # in the crown's shade
            if (x * 2 + y // 3) % 5 == 0:
                i -= 1
            if f > 0.88 and abs(int(x - cx)) % 3 == 2:
                continue
            c.put(x, y, t[max(0, min(3, i))])


def dome(seed, leaf, rx=13, h=25, tall=0.0, bark=0x7a4e30, fruit=None, stem=11):
    """a broad-leaved tree: egg-shaped, widest a third up"""
    W, H = rx * 2 + 10, h + stem + 8
    c = Canvas(W, H)
    cx, yb = W // 2, H - 3
    top, bot = yb - stem - h + 5, yb - stem + 5
    roots(c, cx, bot - 5, yb, 5 if rx > 10 else 4, bark)
    tones = leaves(leaf)
    k0 = (hsh(seed, 1) % 100) / 100 * 6.28

    def inside(x, y):
        f = (y - top) / (bot - top)
        if f < 0 or f > 1:
            return None
        w = rx * (math.sin(min(1, f * (1.45 - tall)) * math.pi / 2) ** 0.75) * (1 - max(0, f - 0.72) ** 2 * 5.2)
        w += math.sin(f * 11 + k0) * 0.9 + math.sin(f * 23 + k0) * 0.6
        nx = (x - cx) / max(1, w)
        return None if abs(nx) > 1 else (nx, f * 2 - 1.05)
    foliage(c, inside, cx - rx - 3, top, cx + rx + 3, bot, tones, seed)
    if fruit:
        for k in range(7):
            a, d = hsh(k, seed) % 628 / 100, 0.25 + hsh(k, seed, 2) % 50 / 100
            x, y = cx + math.cos(a) * d * rx, (top + bot) / 2 + math.sin(a) * d * h * 0.5
            c.put(x, y, fruit)
            c.put(x + 1, y, shade(fruit, 0.75))
            c.put(x, y + 1, shade(fruit, 0.6))
    c.outline(LEAF_OUT)
    return c, (cx, yb)


def conifer(seed, needle, snow=False, rx=10, h=36):
    """a fir: boughs in tiers that droop and turn up at their tips"""
    W, H = rx * 2 + 8, h + 9
    c = Canvas(W, H)
    cx, yb = W // 2, H - 3
    roots(c, cx, yb - 7, yb, 4, 0x6a4630)
    t = leaves(needle)
    tiers = 6
    for k in range(tiers):                             # from the bottom up, each over the one below
        i = tiers - 1 - k
        y1 = yb - 5 - k * (h - 9) / tiers
        half = 2.6 + (i / (tiers - 1)) * (rx - 2.6) + (hsh(k, seed) % 3 - 1) * 0.5
        rise = (h - 9) / tiers + 6
        for x in range(int(cx - half), int(cx + half) + 1):
            nx = (x + 0.5 - cx) / half
            y_low = y1 + 1.6 * (1 - abs(nx)) * 1.2 - (abs(nx) ** 3) * 1.8 + (hsh(x, k, seed) % 3) * 0.7
            y_top = y1 - rise * max(0, 1 - abs(nx)) ** 0.9
            for y in range(int(y_top), int(y_low) + 1):
                f = (y - y_top) / max(1, y_low - y_top)
                v = 3.6 - nx * 1.3 - f * 1.7 + ((x + y * 2 + k) % 4 == 0) * 0.7 - ((x - y) % 5 == 0) * 0.5
                if f > 0.86:
                    v -= 1.0
                c.put(x, y, t[max(0, min(5, int(v)))])
            if snow and nx < 0.75:
                ys = int(y_top + (y_low - y_top) * 0.42)
                for q in range(2 + (nx < 0)):
                    if hsh(x, k, seed + q) % 5:
                        c.put(x, ys + q, (244, 248, 252) if nx < 0.1 else (206, 218, 234))
    c.outline((22, 42, 38))
    return c, (cx, yb)


def cypress(seed, leaf):
    c, foot = dome(seed, leaf, rx=6, h=27, tall=0.35, stem=9)
    return c, foot


def palm(seed, coco=True):
    W, H = 46, 48
    c = Canvas(W, H)
    bark = ramp(0x8e6440, 4)
    lean = -1 if seed % 2 else 1
    x0, yb = W // 2 - lean * 4, H - 3
    n = 25 + seed % 4
    tx = ty = 0
    for i in range(n):
        f = i / n
        tx = x0 + lean * 8 * f ** 1.8
        ty = yb - i
        w = 2.4 - f * 0.8 + (0.6 if i < 2 else 0)
        for x in range(int(tx - w), int(tx + w) + 1):
            nx = (x + 0.5 - tx) / w
            k = 3 if nx < -0.3 else 2 if nx < 0.35 else 1
            if i % 4 == 0:
                k -= 1
            c.put(x, ty, bark[max(0, k)])
    g = leaves(0x5aa844)
    for k, a in enumerate((18, 162, 52, 128, 88, -14, 194, 215, -35)):   # fronds, the far ones first
        an = math.radians(a + (seed * 7) % 12 - 6)
        ln = 17 - (k > 6) * 3
        px, py = tx, ty
        for d in range(1, ln):
            f = d / ln
            x = tx + math.cos(an) * d * (1 - f * 0.12)
            y = ty - math.sin(an) * d * 0.72 + f * f * (9 if k < 5 else 12)
            for q in range(0, max(1, int(4 * math.sin(f * 2.9 + 0.2)))):
                c.put(x - 0.3 * q, y + q, g[max(0, (4 if a > 40 and a < 140 else 3) - q - (math.cos(an) > 0.3))])
            c.put(x, y, g[4 if math.cos(an) < 0.3 else 3])
            px, py = x, y
    if coco:
        for d in (-2, 1):
            c.rect(tx + d, ty + 1, tx + d + 1, ty + 2, (104, 66, 40))
            c.put(tx + d, ty + 1, (150, 104, 66))
    c.outline(LEAF_OUT)
    return c, (x0, yb)


def umbrella(seed):
    """an acacia: flat plates of leaf on forked limbs"""
    W, H = 52, 40
    c = Canvas(W, H)
    cx, yb = W // 2, H - 3
    b = ramp(0x7a5638, 4)
    roots(c, cx, yb - 13, yb, 4, 0x7a5638)
    for s in (-1, 1):
        c.line(cx, yb - 12, cx + s * 11, yb - 22, b[2])
        c.line(cx + 1, yb - 12, cx + s * 11 + 1, yb - 22, b[1])
    t = leaves(0x8ea040)
    for (ox, oy, rx, ry) in ((-10, -23, 11, 4.5), (11, -24, 11, 4.5), (0, -28, 14, 5.5)):
        x0, y0 = cx + ox, yb + oy

        def inside(x, y, x0=x0, y0=y0, rx=rx, ry=ry):
            nx, ny = (x - x0) / rx, (y - y0) / ry
            if ny > 0.35:
                return None
            return (nx, ny) if nx * nx + ny * ny <= 1 else None
        foliage(c, inside, int(x0 - rx - 1), int(y0 - ry - 1), int(x0 + rx + 1), int(y0 + ry), t, seed, 6, 3)
    c.outline((44, 54, 26))
    return c, (cx, yb)


def bare(seed, burnt=False):
    W, H = 34, 40
    c = Canvas(W, H)
    cx, yb = W // 2, H - 3
    b = ramp(0x4a4044 if burnt else 0x7a6a78, 4)

    def limb(x, y, an, ln, w, depth):
        for k in range(int(ln)):
            xx, yy = x + math.cos(an) * k, y - math.sin(an) * k
            for q in range(max(1, int(w))):
                c.put(xx + q, yy, b[3 if q == 0 else 1 if q == int(w) - 1 and w > 1 else 2])
        if depth:
            for s in (-1, 1):
                limb(xx, yy, an + s * (0.5 + (hsh(depth, seed, s + 2) % 30) / 100), ln * 0.66, w - 1, depth - 1)
    limb(cx - 1, yb, 1.57 + (seed % 5 - 2) * 0.05, 13, 4, 3)
    c.hline(cx - 4, cx + 5, yb, b[1])
    if burnt:
        for k in range(4):
            c.put(cx - 1 + k % 2, yb - 3 - k * 4, (255, 130, 50), 254)
    c.outline((26, 20, 26))
    return c, (cx, yb)


def shrub(seed, leaf, berry=None):
    W, H = 26, 20
    c = Canvas(W, H)
    cx, yb = W // 2, H - 3
    rx, ry = 7 + seed % 2, 8

    def inside(x, y):
        nx, ny = (x - cx) / rx, (y - yb) / ry
        return (nx, ny * 2 + 0.9) if nx * nx + ny * ny <= 1 and y <= yb + 1 else None
    foliage(c, inside, cx - rx - 1, yb - ry - 1, cx + rx + 1, yb, leaves(leaf), seed, 5, 4)
    if berry:
        for k in range(7):
            x, y = cx - 7 + (hsh(k, seed) % 14), yb - 1 - hsh(k, seed, 1) % 7
            if c.solid(x, y):
                c.put(x, y, berry)
                c.put(x + 1, y, shade(berry, 1.3))
    c.outline(LEAF_OUT)
    return c, (cx, yb)


def cactus(seed):
    c = Canvas(24, 32)
    cx, yb = 11, 29
    t = leaves(0x5a9e50)

    def arm(x, y0, y1, w):
        for y in range(y0, y1 + 1):
            for q in range(w):
                i = 4 if q == 0 else 2 if q < w - 1 else 1
                if q % 2 == 1:
                    i -= 1
                c.put(x + q, y, t[i])
        c.hline(x + 1, x + w - 2, y0 - 1, t[4])
    arm(cx - 2, yb - 21, yb, 6)
    arm(cx - 8, yb - 16, yb - 9, 4)
    c.rect(cx - 7, yb - 9, cx - 3, yb - 7, t[2])
    arm(cx + 6, yb - 19, yb - 13, 4)
    c.rect(cx + 4, yb - 13, cx + 8, yb - 11, t[2])
    c.put(cx, yb - 23, (240, 120, 160))
    c.put(cx + 1, yb - 23, (250, 170, 200))
    c.outline(LEAF_OUT)
    return c, (cx, yb)


# ------------------------------------------------------- about the town

def stone(v):
    """a few stones in the grass"""
    c = Canvas(26, 18)
    cx, yb = 12, 14
    t = ramp(0xa8a49e, 5)
    for (ox, rx, ry) in (((0, 6, 5), (7, 3, 2.4)), ((-3, 4, 3.4), (4, 5, 4)), ((0, 7, 6),), ((-5, 3, 2.4), (1, 4, 3.4), (7, 2.4, 2)))[v]:
        def px(nx, ny, x, y):
            if y > yb:
                return None
            i = int((-(nx * 0.5 + ny * 0.85) * 0.55 + 0.52) * 5)
            return t[max(0, min(4, i - (hsh(x // 2, y // 2, v) % 8 == 0)))]
        c.ellipse(cx + ox, yb - ry * 0.6, rx, ry, px)
    c.outline((66, 62, 60))
    for k in range(4):
        c.put(cx - 7 + k * 5, yb + 1, (96, 134, 62))
        c.put(cx - 6 + k * 5, yb, (122, 160, 74))
    return c, (cx, yb)


def well():
    c = Canvas(34, 40)
    cx, yb = 16, 36
    st = ramp(0xa8a49c, 5)
    wd = ramp(0x8a5e38, 4)
    for x in (cx - 10, cx + 9):
        c.rect(x, yb - 26, x + 2, yb - 8, wd[2])
        c.vline(x, yb - 26, yb - 8, wd[3])
        c.vline(x + 2, yb - 26, yb - 8, wd[1])
    for k in range(3):
        c.line(cx - 12, yb - 25 + k, cx + 14, yb - 28 + k, wd[3 - k])
    c.vline(cx, yb - 24, yb - 13, (206, 190, 150))
    c.rect(cx - 2, yb - 14, cx + 2, yb - 11, wd[2])
    c.ellipse(cx + 0.5, yb - 9, 12, 5, lambda nx, ny, x, y: (38, 58, 84) if nx * nx + ny * ny < 0.6 else st[4 if ny < 0 else 3])
    for y in range(yb - 8, yb + 1):
        half = 12 * math.sqrt(max(0, 1 - max(0, (y - yb + 3) / 5) ** 2))
        for x in range(int(cx + 0.5 - half), int(cx + 0.5 + half) + 1):
            nx = (x - cx) / 12
            y_rim = yb - 9 + 5 * math.sqrt(max(0, 1 - nx * nx))
            if y < y_rim:
                continue
            row = (y - int(y_rim)) // 3
            i = 3 if nx < -0.4 else 2 if nx < 0.35 else 1
            if (y - int(y_rim)) % 3 == 2 or (x + row * 3) % 6 == 0:
                i -= 1
            c.put(x, y, st[i])
    c.outline(OUTLINE)
    return c, (cx, yb)


def campfire(f):
    c = Canvas(26, 28)
    cx, yb = 12, 24
    st = ramp(0x9a9690, 4)
    c.ellipse(cx, yb - 3, 9, 4, lambda nx, ny, x, y: (58, 42, 36))
    fl = [[1, 2, 3, 4, 4, 5, 5, 5, 4, 4, 3, 2, 2, 1], [1, 1, 2, 3, 4, 5, 5, 5, 5, 4, 3, 3, 1, 1]][f]
    for k, half in enumerate(fl):
        y = yb - 3 - k
        for x in range(cx - half, cx + half + 1):
            d = abs(x - cx + math.sin(k * 0.9 + f * 2) * 1.2) / (half + 0.6)
            hot = 1 - d - k / 22
            c.put(x + math.sin(k * 0.7 + f * 3) * 1.1, y, (255, 244, 176) if hot > 0.55 else (255, 206, 84) if hot > 0.3 else (252, 142, 44) if hot > 0.05 else (222, 76, 34), 254)
    c.put(cx - 5 + f * 9, yb - 19 - f, (255, 190, 80), 254)
    for k in range(9):                                 # a ring of stones
        an = k * math.pi * 2 / 9 + 0.2
        x, y = cx + math.cos(an) * 9.5, yb - 2.5 + math.sin(an) * 4
        if math.sin(an) < -0.6:
            continue
        c.ellipse(x, y, 2.6, 2, lambda nx, ny, px, py: st[3 if nx + ny < -0.4 else 2 if nx + ny < 0.5 else 1])
    c.outline(OUTLINE)
    return c, (cx, yb)


def barrel():
    c = Canvas(16, 20)
    cx, yb = 7, 17
    w = ramp(0x9a6438, 5)
    for y in range(yb - 10, yb + 1):
        half = 3.8 + 1.1 * math.sin((y - yb + 10) / 10 * math.pi)
        for x in range(int(cx - half), int(cx + half) + 1):
            nx = (x + 0.5 - cx) / half
            i = 4 if nx < -0.5 else 3 if nx < 0 else 2 if nx < 0.5 else 1
            if int((nx + 1) * 3.4) != int((nx + 1) * 3.4 - 3.4 / (half * 2)):
                i -= 1
            c.put(x, y, (74, 70, 74) if y in (yb - 7, yb - 2) else (118, 112, 114) if y in (yb - 8, yb - 3) else w[max(0, i)])
    c.ellipse(cx + 0.5, yb - 10, 3.8, 1.6, lambda nx, ny, x, y: w[3] if nx * nx + ny * ny < 0.6 else w[1])
    c.outline(OUTLINE)
    return c, (cx, yb)


def haystack():
    c = Canvas(28, 26)
    cx, yb = 13, 22
    t = ramp(0xdcb450, 5)
    for y in range(yb - 18, yb + 1):
        f = (y - yb + 18) / 18
        half = 11 * math.sin(min(1, f * 1.15) * math.pi / 2) ** 0.8
        for x in range(int(cx - half), int(cx + half) + 1):
            nx = (x - cx) / max(1, half)
            i = 3 if nx < -0.2 else 2 if nx < 0.45 else 1
            i += (hsh(x, y // 3) % 4 == 0) - (hsh(x, y // 4, 3) % 4 == 0)
            c.put(x, y, t[max(0, min(4, i))])
    c.vline(cx, yb - 22, yb - 17, (140, 100, 60))
    for k in range(9):
        c.put(cx - 12 + k * 3, yb, t[3 if k % 2 else 2])
    c.outline(OUTLINE)
    return c, (cx, yb)


def tent():
    c = Canvas(38, 30)
    yb = 26
    t = ramp(0xe2cfa4, 5)
    c.poly([(3, yb), (15, yb - 20), (28, yb - 23), (35, yb - 5), (26, yb)], lambda x, y: t[2 if (x + y) % 7 else 1])
    c.poly([(3, yb + 1), (15, yb - 20), (26, yb + 1)], lambda x, y: t[3 if (x + y // 2) % 6 else 2])
    c.poly([(11, yb + 1), (15, yb - 13), (20, yb + 1)], lambda x, y: (70, 50, 38))
    c.line(14, yb - 23, 17, yb - 17, (128, 92, 58))
    c.line(17, yb - 23, 14, yb - 17, (128, 92, 58))
    c.outline(OUTLINE)
    return c, (17, yb)


def jetty():
    """a landing stage of planks on posts"""
    c = Canvas(46, 34)
    yb = 28
    w = ramp(0xa06c40, 5)
    for x in (4, 21, 38):                              # the far posts
        c.rect(x, yb - 19, x + 2, yb - 10, w[1])
    for y in range(yb - 15, yb - 3):
        for x in range(3, 43):
            i = 3 if y < yb - 13 else 2
            if (x - 3) % 5 == 4:
                i = 0
            elif hsh((x - 3) // 5, 7) % 3 == 0:
                i += 1
            if hsh(x, y) % 17 == 0:
                i -= 1
            c.put(x, y, w[i])
    c.hline(3, 42, yb - 3, w[0])
    c.hline(3, 42, yb - 2, w[1])
    for x in (3, 21, 39):
        c.rect(x, yb - 9, x + 3, yb + 2, w[2])
        c.vline(x, yb - 9, yb + 2, w[4])
        c.vline(x + 3, yb - 9, yb + 2, w[1])
        c.hline(x, x + 3, yb - 10, w[4])
    c.outline(OUTLINE)
    return c, (22, yb)


def draw(sheet):
    for v in range(6):
        s = 10 + v * 7
        big = v % 3 == 0
        rx, h = (14, 27) if big else (12, 24) if v % 3 == 1 else (11, 21)
        sheet.add(f"tree_temperate{v}", *(cypress(s, 0x9aac48) if v == 5 else dome(s, (0x8cac44, 0x5c9a4a, 0x98b44c, 0x46905a, 0x7aa646, 0)[v], rx, h, fruit=(224, 74, 54) if v == 4 else None)))
        sheet.add(f"tree_jungle{v}", *dome(s + 1, (0x3f9150, 0x2f8258, 0x52a050, 0x3a8a4a, 0x2c7a56, 0x469a4c)[v], rx + 2, h + 6, stem=13))
        sheet.add(f"tree_autumn{v}", *dome(s + 2, (0xd8782e, 0xc84a30, 0xe2a636, 0xb86030, 0xd89038, 0xc83c34)[v], rx, h))
        sheet.add(f"tree_blossom{v}", *dome(s + 3, (0xf0a4c4, 0xf4c4d8, 0xe88cb4, 0xf6dce6, 0xf0a0c0, 0xb8cc6c)[v], rx, h, bark=0x6a4a48))
        sheet.add(f"tree_tundra{v}", *conifer(s, 0x4e8070, True, 9 + v % 3, 32 + (v % 3) * 4))
        sheet.add(f"tree_boreal{v}", *conifer(s + 5, (0x3e7a56, 0x347052, 0x4a845a)[v % 3], v == 3, 9 + v % 3, 32 + (v % 3) * 4))
        sheet.add(f"tree_desert{v}", *palm(v))
        sheet.add(f"tree_coral{v}", *palm(v + 3))
        sheet.add(f"tree_savanna{v}", *umbrella(s))
        sheet.add(f"tree_corrupt{v}", *(dome(s, 0x7a4a92, rx, h, bark=0x4a3a4e) if v % 2 else bare(s)))
    for v in range(4):
        sheet.add(f"pine{v}", *conifer(60 + v, 0x4a8650, False, 9 + v % 3, 30 + v * 2))
        sheet.add(f"bush{v}", *shrub(v, (0x6c9e42, 0x5a9448, 0x8aac48, 0x4c8a4c)[v], ((236, 206, 90), (214, 66, 70), None, None)[v]))
    for v in range(4):
        sheet.add(f"rock{v}", *stone(v))
    for v in range(3):
        sheet.add(f"burnt{v}", *bare(80 + v, True))
    sheet.add("cactus", *cactus(0))
    sheet.add("well", *well())
    sheet.add("campfire0", *campfire(0))
    sheet.add("campfire1", *campfire(1))
    sheet.add("barrel", *barrel())
    sheet.add("haystack", *haystack())
    sheet.add("tent", *tent())
    sheet.add("dock", *jetty())
