"""
Grace & Dread art: buildings and town props (buildings.png), in a three-
quarter view: a lit front, a shaded right side, roofs going back up to
the right. 16 art pixels make one tile.

Copyright (c) 2026 Techniix
SPDX-License-Identifier: MIT
"""
from pixel import Canvas, ramp, shade, rgb, hsh, OUTLINE, TEAM, GOD, WINDOW

PLASTER = 0xe0c896
THATCH = 0xc4964e
TILE_RED = 0xb4553c
TIMBER = 0x6e4a2c
STONE = 0xa29c92
WOOD = 0x9a6a3c


def thatch_px(x, y, base, lit):
    """straw in rows, streaked"""
    t = ramp(base, 4)
    row = y % 3
    i = 2 if lit else 1
    if row == 2:
        i -= 1
    if (hsh(x, y // 3) & 3) == 0:
        i = min(3, i + 1)
    return t[max(0, i)]


def stone_px(x, y, base, lit):
    t = ramp(base, 4)
    course = y // 3
    joint = (y % 3 == 2) or ((x + course * 3) % 6 == 0)
    i = (2 if lit else 1) - (1 if joint else 0)
    if not joint and (hsh(x, course) & 7) == 0:
        i += 1
    return t[max(0, min(3, i))]


def plank_px(x, y, base, lit, vertical=False):
    t = ramp(base, 4)
    seam = (x % 4 == 3) if vertical else (y % 3 == 2)
    i = (2 if lit else 1) - (1 if seam else 0)
    return t[max(0, i)]


def box(c, x, yb, fw, wh, depth, front, side):
    """a block: front face x..x+fw-1, ground at yb, height wh; right side
    rising back by depth (2 across, 1 up)"""
    for y in range(yb - wh + 1, yb + 1):
        for i in range(fw):
            col = front(x + i, y, True)
            if col is not None:
                c.put(x + i, y, col)
    for k in range(depth):
        sx = x + fw + k
        for y in range(yb - wh + 1 - k // 2, yb + 1 - k // 2):
            col = side(sx, y, False)
            if col is not None:
                c.put(sx, y, col)


def gable(c, x, yb_eave, fw, rh, depth, roof_base, wall_fn, roof_fn=None):
    """a gable roof: the gable end over the front (wall), the slope back to
    the right (roof)"""
    apex = (x + fw / 2.0, yb_eave - rh)
    back_apex = (apex[0] + depth, apex[1] - depth / 2.0)
    fl, fr = (x - 1.5, yb_eave + 1), (x + fw + 0.5, yb_eave + 1)
    br = (fr[0] + depth, fr[1] - depth / 2.0)
    slope = [apex, back_apex, br, fr]
    tri = [fl, apex, fr]
    rf = roof_fn or (lambda px, py, lit: thatch_px(px, py, roof_base, lit))
    c.poly(slope, lambda px, py: rf(px, py, True))
    c.poly(tri, lambda px, py: wall_fn(px, py, True))
    # the roof's front edge, thick, shading down the far side of the gable
    t = ramp(roof_base, 4)
    for i in range(int(rh) + 2):
        f = i / max(1, rh + 1)
        lx = apex[0] - (apex[0] - fl[0]) * f
        rx = apex[0] + (fr[0] - apex[0]) * f
        y = apex[1] + i
        c.put(lx, y, t[3])
        c.put(lx - 1, y, t[2])
        c.put(rx, y, t[1])
        c.put(rx + 1, y, t[0])


def window(c, x, y, w=2, h=2, frame=TIMBER):
    for yy in range(h):
        for xx in range(w):
            c.put(x + xx, y + yy, WINDOW)
    c.hline(x - 1, x + w, y + h, shade(rgb(frame), 1.0))


def door(c, x, y_ground, w=3, h=5, wood=0x5a3a22, arch=True):
    t = ramp(wood, 3)
    for yy in range(h):
        for xx in range(w):
            if arch and yy == 0 and xx in (0, w - 1):
                continue
            c.put(x + xx, y_ground - h + 1 + yy, t[0] if yy == 0 or xx == w - 1 else t[1])


def flag(c, x, y_top, h=8):
    pole = ramp(0x7a5a3a, 3)
    c.vline(x, y_top, y_top + h, pole[1])
    c.put(x, y_top - 1, (230, 200, 90))
    for yy in range(4):
        for xx in range(6):
            wave = 1 if (xx // 2) % 2 else 0
            c.put(x + 1 + xx, y_top + yy + wave, TEAM(230 if yy < 2 else 170))


def hut():
    c = Canvas(26, 40)
    cx, yb = 12, 38
    # a round plastered wall
    wall = ramp(PLASTER, 4)
    for y in range(yb - 8, yb + 1):
        for x in range(cx - 8, cx + 9):
            nx = (x + 0.5 - cx) / 8.5
            i = 3 if nx < -0.55 else 2 if nx < 0.2 else 1 if nx < 0.7 else 0
            if y == yb:
                i = max(0, i - 1)
            c.put(x, y, wall[i])
    door(c, cx - 2, yb, 4, 6, 0x3a2416)
    c.put(cx + 5, yb - 5, WINDOW)
    c.put(cx + 5, yb - 4, WINDOW)
    # a conical thatch roof with an overhang
    top = yb - 22
    for y in range(top, yb - 6):
        f = (y - top) / (yb - 6 - top)
        half = 1 + f * 11
        for x in range(int(cx - half), int(cx + half) + 1):
            nx = (x + 0.5 - cx) / max(half, 1)
            c.put(x, y, thatch_px(x, y, THATCH, nx < 0.15))
        c.put(cx + half, y, shade(rgb(THATCH), 0.55))
    t = ramp(THATCH, 4)
    for x in range(cx - 12, cx + 13):
        c.put(x, yb - 6, t[0] if (x % 2) else t[1])
    c.put(cx, top - 1, t[2])
    flag(c, cx + 1, top - 9, 8)
    c.outline(OUTLINE)
    return c, (cx, yb)


def house(roof=THATCH, tiles=False):
    c = Canvas(32, 30)
    x, yb, fw, wh, depth = 4, 28, 14, 9, 10
    wall = lambda px, py, lit: (plank_px(px, py, TIMBER, lit, True) if (px - x) in (0, fw - 1) or py == yb - wh + 1
                                else ramp(PLASTER, 4)[2 if lit else 1])
    box(c, x, yb, fw, wh, depth, wall, lambda px, py, lit: ramp(PLASTER, 4)[0] if (px % 5) else ramp(TIMBER, 3)[0])
    roof_fn = (lambda px, py, lit: ramp(roof, 4)[2 if (py % 3) else 1] if (px + (py // 3) * 2) % 4 else ramp(roof, 4)[1]) if tiles else None
    gable(c, x, yb - wh, fw, 8, depth, roof, wall, roof_fn)
    door(c, x + 2, yb, 3, 6)
    window(c, x + 8, yb - 6, 3, 2)
    window(c, x + fw + 4, yb - 7, 2, 2)
    # a chimney
    ch = ramp(STONE, 3)
    c.rect(x + fw + 3, yb - wh - 12, x + fw + 4, yb - wh - 7, ch[1])
    c.vline(x + fw + 3, yb - wh - 12, yb - wh - 7, ch[2])
    c.outline(OUTLINE)
    return c, (x + fw // 2 + 2, yb)


def hall():
    c = Canvas(46, 38)
    x, yb, fw, wh, depth = 4, 36, 22, 11, 16
    wall = lambda px, py, lit: stone_px(px, py, STONE, lit) if py > yb - 3 or (px - x) in (0, fw - 1) else plank_px(px, py, WOOD, lit, True)
    box(c, x, yb, fw, wh, depth, wall, lambda px, py, lit: plank_px(px, py, WOOD, False, True) if py < yb - 2 else stone_px(px, py, STONE, False))
    gable(c, x, yb - wh, fw, 11, depth, TILE_RED, wall,
          lambda px, py, lit: ramp(TILE_RED, 4)[2 if (py % 3) else 1] if (px + (py // 3) * 2) % 4 else ramp(TILE_RED, 4)[1])
    door(c, x + fw // 2 - 2, yb, 5, 7)
    for wx in (x + 3, x + fw - 6):
        window(c, wx, yb - 8, 3, 3)
    for k in range(2):
        window(c, x + fw + 4 + k * 6, yb - 8 - k * 3, 2, 3)
    # banners either side of the door
    for bx in (x + fw // 2 - 5, x + fw // 2 + 4):
        for yy in range(5):
            c.put(bx, yb - 9 + yy, TEAM(210))
            c.put(bx + 1, yb - 9 + yy, TEAM(160))
    flag(c, x + fw // 2, yb - wh - 20, 9)
    c.outline(OUTLINE)
    return c, (x + fw // 2 + 3, yb)


def tower():
    c = Canvas(20, 42)
    cx, yb, r = 9, 40, 6
    for y in range(yb - 30, yb + 1):
        for x in range(cx - r, cx + r + 1):
            nx = (x + 0.5 - cx) / (r + 0.5)
            c.put(x, y, stone_px(x, y, STONE, nx < 0.1))
    for x in range(cx - r - 1, cx + r + 2):
        c.put(x, yb - 31, ramp(STONE, 4)[2])
        if (x - cx) % 3 != 1:
            c.put(x, yb - 32, ramp(STONE, 4)[3 if x < cx else 1])
            c.put(x, yb - 33, ramp(STONE, 4)[2 if x < cx else 0])
    window(c, cx - 1, yb - 22, 2, 3)
    window(c, cx - 1, yb - 12, 2, 3)
    door(c, cx - 2, yb, 4, 6)
    c.put(cx + 3, yb - 35, (255, 200, 80), 254)
    c.put(cx + 3, yb - 34, (255, 140, 40), 254)
    c.vline(cx + 3, yb - 33, yb - 32, ramp(TIMBER, 3)[1])
    flag(c, cx - 2, yb - 43, 9)
    c.outline(OUTLINE)
    return c, (cx, yb)


def ruin():
    c = Canvas(28, 18)
    yb = 16
    for (x0, w, h) in [(2, 4, 9), (8, 3, 5), (13, 5, 12), (20, 4, 7)]:
        for y in range(yb - h, yb + 1):
            for x in range(x0, x0 + w):
                if y < yb - h + 2 and (hsh(x, y) & 1):
                    continue
                c.put(x, y, stone_px(x, y, 0x8a847a, x < x0 + w - 1))
    for x in range(0, 27):
        if hsh(x, 9) & 1:
            c.put(x, yb, ramp(0x8a847a, 3)[0])
    tones = ramp(0x6e9a3a, 3)
    for k in range(6):
        c.put(3 + k * 4, yb - 1 - (k % 2), tones[1])
    c.outline(OUTLINE)
    return c, (14, yb)


def tumor():
    c = Canvas(24, 18)
    # (a growth of corruption, low and lumpy)
    t = ramp(0x9a3aa8, 4)
    def col(nx, ny, x, y):
        lit = -(nx * -0.6 + ny * -0.8)
        if (hsh(x, y) & 15) == 0:
            return (255, 150, 255)
        return t[3 if lit > 0.5 else 2 if lit > 0 else 1 if lit > -0.5 else 0]
    c.ellipse(12, 13, 9, 4, col)
    c.ellipse(8, 11, 4, 3, col)
    c.ellipse(15, 10, 3, 3, col)
    for (x, y) in [(10, 9), (14, 11), (7, 12)]:
        c.put(x, y, (255, 160, 255), 254)
    c.outline((40, 16, 40))
    return c, (12, 16)


def shrine():
    c = Canvas(18, 26)
    cx, yb = 8, 24
    st = ramp(STONE, 4)
    c.rect(cx - 6, yb - 2, cx + 6, yb, st[1])
    c.hline(cx - 6, cx + 6, yb - 2, st[2])
    c.rect(cx - 4, yb - 9, cx + 4, yb - 3, st[2])
    c.vline(cx + 4, yb - 9, yb - 3, st[0])
    c.hline(cx - 5, cx + 5, yb - 10, st[3])
    # the flame of its god
    for y in range(6):
        half = [1, 2, 2, 3, 2, 1][y]
        for x in range(cx - half, cx + half + 1):
            c.put(x, yb - 17 + y, GOD(255 if abs(x - cx) < half else 180), 254)
    c.outline(OUTLINE)
    return c, (cx, yb)


def temple():
    c = Canvas(42, 40)
    x, yb, fw = 4, 38, 26
    st = ramp(0xd8d0c0, 4)
    # steps
    for k in range(3):
        c.hline(x - 2 + k, x + fw + 1 - k, yb - k, st[1 + (k % 2)])
    # columns
    for i in range(6):
        cxp = x + 1 + i * 5
        for y in range(yb - 14, yb - 2):
            c.put(cxp, y, st[3])
            c.put(cxp + 1, y, st[2])
            c.put(cxp + 2, y, st[1])
    for y in range(yb - 14, yb - 2):
        for i in range(fw):
            if not c.solid(x + i, y):
                c.put(x + i, y, shade(st[0], 0.75))
    # the god's light inside
    for y in range(yb - 11, yb - 2):
        c.put(x + fw // 2, y, GOD(200), 254)
        c.put(x + fw // 2 + 1, y, GOD(160), 254)
    # entablature and pediment
    c.rect(x - 1, yb - 17, x + fw, yb - 15, st[2])
    c.hline(x - 1, x + fw, yb - 17, st[3])
    for y in range(9):
        half = (fw / 2 + 1) * (y + 1) / 9
        for xx in range(int(x + fw / 2 - half), int(x + fw / 2 + half) + 1):
            c.put(xx, yb - 26 + y, st[3] if y > 6 else st[2])
    c.put(x + fw // 2, yb - 22, GOD(255), 254)
    c.put(x + fw // 2 - 1, yb - 21, GOD(220), 254)
    c.put(x + fw // 2 + 1, yb - 21, GOD(220), 254)
    # side, going back
    for k in range(8):
        for y in range(yb - 17 - k // 2, yb + 1 - k // 2):
            c.put(x + fw + 1 + k, y, st[0] if (y % 4) else shade(st[0], 0.9))
    c.outline(OUTLINE)
    return c, (x + fw // 2, yb)


def cathedral():
    c = Canvas(46, 56)
    x, yb, fw, wh = 8, 54, 22, 20
    box(c, x, yb, fw, wh, 10, lambda px, py, lit: stone_px(px, py, 0xc8c0b0, lit), lambda px, py, lit: stone_px(px, py, 0xc8c0b0, False))
    gable(c, x, yb - wh, fw, 9, 10, 0x6a6a7a, lambda px, py, lit: stone_px(px, py, 0xc8c0b0, lit),
          lambda px, py, lit: ramp(0x6a6a7a, 4)[2 if py % 2 else 1])
    # spires
    for sx in (x - 3, x + fw - 3):
        for y in range(yb - wh - 8, yb + 1):
            for i in range(6):
                c.put(sx + i, y, stone_px(sx + i, y, 0xc8c0b0, i < 3))
        for y in range(10):
            half = 3 - y * 3 / 10
            for xx in range(int(sx + 3 - half), int(sx + 3 + half) + 1):
                c.put(xx, yb - wh - 18 + y, ramp(0x6a6a7a, 4)[2 if xx < sx + 3 else 0])
        c.put(sx + 2, yb - wh - 19, (240, 200, 80))
        c.put(sx + 3, yb - wh - 19, (240, 200, 80))
        window(c, sx + 2, yb - wh - 4, 2, 4)
    # a rose window of the god's light, a great door
    for yy in range(-3, 4):
        for xx in range(-3, 4):
            if xx * xx + yy * yy <= 10:
                c.put(x + fw // 2 + xx, yb - 13 + yy, GOD(255 if (xx + yy) % 2 else 190), 254)
    door(c, x + fw // 2 - 3, yb, 6, 8)
    c.outline(OUTLINE)
    return c, (x + fw // 2 + 2, yb)


def granary():
    c = Canvas(22, 32)
    cx, yb, r = 10, 30, 7
    for y in range(yb - 14, yb + 1):
        for x in range(cx - r, cx + r + 1):
            nx = (x + 0.5 - cx) / (r + 0.5)
            c.put(x, y, plank_px(x, y, WOOD, nx < 0.15, True))
    door(c, cx - 1, yb, 3, 5)
    top = yb - 26
    for y in range(top, yb - 13):
        half = 1 + (y - top) / (yb - 13 - top) * (r + 2)
        for x in range(int(cx - half), int(cx + half) + 1):
            c.put(x, y, thatch_px(x, y, THATCH, x < cx + 1))
    c.outline(OUTLINE)
    return c, (cx, yb)


def mine():
    c = Canvas(32, 24)
    yb = 22
    def col(nx, ny, x, y):
        lit = -(nx * -0.6 + ny * -0.8)
        return stone_px(x, y, 0x8a8278, lit > 0)
    c.ellipse(15, 15, 14, 9, col)
    # the dark mouth, framed in timber
    for y in range(yb - 9, yb + 1):
        for x in range(11, 19):
            c.put(x, y, (24, 18, 14))
    tim = ramp(TIMBER, 3)
    c.vline(10, yb - 10, yb, tim[2])
    c.vline(19, yb - 10, yb, tim[0])
    c.hline(9, 20, yb - 10, tim[1])
    # a cart of ore
    c.rect(22, yb - 3, 27, yb - 1, ramp(WOOD, 3)[1])
    for x in (23, 25, 26):
        c.put(x, yb - 4, (170, 176, 190))
    c.put(23, yb, (30, 30, 30))
    c.put(26, yb, (30, 30, 30))
    c.outline(OUTLINE)
    return c, (15, yb)


def lumber():
    c = Canvas(34, 24)
    yb = 22
    # a shed
    x, fw, wh = 16, 12, 7
    box(c, x, yb, fw, wh, 4, lambda px, py, lit: plank_px(px, py, WOOD, lit, True), lambda px, py, lit: plank_px(px, py, WOOD, False, True))
    gable(c, x, yb - wh, fw, 5, 4, THATCH, lambda px, py, lit: plank_px(px, py, WOOD, lit, True))
    door(c, x + 4, yb, 4, 5)
    # a pile of logs, ends showing
    log = ramp(0x8a5a30, 3)
    for row in range(3):
        for k in range(4 - row):
            lx, ly = 2 + k * 3 + row, yb - 1 - row * 3
            c.rect(lx, ly - 1, lx + 2, ly + 1, log[1])
            c.put(lx + 1, ly, (214, 176, 120))
            c.put(lx + 2, ly + 1, log[0])
    c.outline(OUTLINE)
    return c, (16, yb)


def smithy():
    c = Canvas(34, 32)
    x, yb, fw, wh = 4, 30, 16, 9
    box(c, x, yb, fw, wh, 8, lambda px, py, lit: stone_px(px, py, STONE, lit), lambda px, py, lit: stone_px(px, py, STONE, False))
    gable(c, x, yb - wh, fw, 7, 8, 0x7a6a5a, lambda px, py, lit: stone_px(px, py, STONE, lit),
          lambda px, py, lit: ramp(0x7a6a5a, 4)[2 if py % 2 else 1])
    # the open forge, glowing
    for y in range(yb - 5, yb + 1):
        for xx in range(x + 2, x + 8):
            c.put(xx, y, (255, 150 + (xx * 13 + y * 7) % 90, 40) if y > yb - 3 else (60, 30, 20), 254 if y > yb - 3 else 255)
    window(c, x + 11, yb - 6, 3, 2)
    # the chimney, with a glow
    ch = ramp(STONE, 3)
    c.rect(x + fw + 3, yb - wh - 16, x + fw + 5, yb - wh - 5, ch[1])
    c.vline(x + fw + 3, yb - wh - 16, yb - wh - 5, ch[2])
    c.put(x + fw + 4, yb - wh - 17, (255, 160, 60), 254)
    # an anvil
    c.rect(x + fw + 6, yb - 3, x + fw + 9, yb - 2, (70, 72, 80))
    c.vline(x + fw + 7, yb - 1, yb, (50, 52, 58))
    c.outline(OUTLINE)
    return c, (x + fw // 2 + 2, yb)


def barracks():
    c = Canvas(46, 32)
    x, yb, fw, wh = 4, 30, 26, 9
    box(c, x, yb, fw, wh, 10, lambda px, py, lit: plank_px(px, py, WOOD, lit) if py < yb - 3 else stone_px(px, py, STONE, lit),
        lambda px, py, lit: plank_px(px, py, WOOD, False))
    gable(c, x, yb - wh, fw, 7, 10, "team", lambda px, py, lit: plank_px(px, py, WOOD, lit),
          lambda px, py, lit: ramp("team", 4)[2 if py % 3 else 1])
    door(c, x + fw // 2 - 2, yb, 5, 6)
    for wx in (x + 3, x + 8, x + fw - 11, x + fw - 6):
        window(c, wx, yb - 7, 2, 2)
    # a rack of spears
    for k in range(4):
        c.vline(x + fw + 4 + k * 2, yb - 10, yb, (110, 80, 50))
        c.put(x + fw + 4 + k * 2, yb - 11, (200, 205, 215))
    flag(c, x + 1, yb - wh - 14, 12)
    c.outline(OUTLINE)
    return c, (x + fw // 2 + 2, yb)


def market():
    c = Canvas(36, 24)
    yb = 22
    for sx in (2, 19):
        # posts
        c.vline(sx, yb - 9, yb, ramp(TIMBER, 3)[1])
        c.vline(sx + 13, yb - 9, yb, ramp(TIMBER, 3)[0])
        # the striped awning, in the kingdom's colours
        for y in range(yb - 14, yb - 9):
            for x in range(sx - 1, sx + 15):
                stripe = ((x - sx) // 2) % 2
                c.put(x, y, TEAM(230 if y < yb - 11 else 180) if stripe else (236, 228, 210))
        # the counter and its goods
        c.rect(sx + 1, yb - 4, sx + 12, yb - 1, ramp(WOOD, 3)[1])
        c.hline(sx + 1, sx + 12, yb - 4, ramp(WOOD, 3)[2])
        for k in range(5):
            col = [(220, 70, 50), (240, 190, 60), (110, 160, 60), (200, 130, 60), (160, 90, 160)][(k + sx) % 5]
            c.put(sx + 2 + k * 2, yb - 5, col)
            c.put(sx + 3 + k * 2, yb - 5, shade(col, 0.8))
    c.outline(OUTLINE)
    return c, (17, yb)


def dock():
    c = Canvas(36, 16)
    yb = 14
    pl = ramp(WOOD, 4)
    for y in range(yb - 6, yb - 1):
        for x in range(1, 34):
            c.put(x, y, pl[2] if (x % 3) else pl[1])
    c.hline(1, 33, yb - 6, pl[3])
    for px in (2, 12, 22, 32):
        c.vline(px, yb - 9, yb, pl[0])
        c.put(px, yb - 10, pl[2])
    c.outline(OUTLINE)
    return c, (17, yb)


def library():
    c = Canvas(36, 36)
    x, yb, fw, wh = 4, 34, 22, 12
    box(c, x, yb, fw, wh, 8, lambda px, py, lit: stone_px(px, py, 0xd4ccb8, lit), lambda px, py, lit: stone_px(px, py, 0xd4ccb8, False))
    # a dome
    dm = ramp(0x5a8aa0, 4)
    def col(nx, ny, px, py):
        if ny > 0.05:
            return None
        lit = -(nx * -0.6 + ny * -0.8)
        return dm[3 if lit > 0.6 else 2 if lit > 0.1 else 1 if lit > -0.4 else 0]
    c.ellipse(x + fw / 2 + 2, yb - wh, 10, 9, col)
    c.put(x + fw // 2 + 2, yb - wh - 10, (240, 200, 80))
    for wx in range(x + 2, x + fw - 2, 5):
        window(c, wx, yb - 9, 2, 4)
    door(c, x + fw // 2 - 1, yb, 4, 6)
    c.outline(OUTLINE)
    return c, (x + fw // 2 + 3, yb)


def wall():
    c = Canvas(18, 16)
    yb = 14
    for y in range(yb - 8, yb + 1):
        for x in range(1, 17):
            c.put(x, y, stone_px(x, y, STONE, y < yb - 4 or x < 9))
    for x in range(1, 17):
        if (x // 3) % 2 == 0:
            c.put(x, yb - 9, ramp(STONE, 4)[3])
            c.put(x, yb - 10, ramp(STONE, 4)[2])
    c.outline(OUTLINE)
    return c, (9, yb)


# --------------------------------------------------------------- props

def well():
    c = Canvas(16, 18)
    cx, yb = 7, 16
    st = ramp(STONE, 4)
    for y in range(yb - 5, yb + 1):
        for x in range(cx - 5, cx + 6):
            c.put(x, y, stone_px(x, y, STONE, x < cx))
    c.ellipse(cx + 0.5, yb - 5.5, 5, 1.6, lambda nx, ny, x, y: (30, 50, 70) if abs(nx) < 0.75 else st[3])
    tim = ramp(TIMBER, 3)
    c.vline(cx - 5, yb - 13, yb - 6, tim[1])
    c.vline(cx + 5, yb - 13, yb - 6, tim[0])
    for k in range(13):
        c.put(cx - 6 + k, yb - 14 - (1 if 3 < k < 9 else 0), thatch_px(k, 0, THATCH, k < 7))
        c.put(cx - 6 + k, yb - 15 - (1 if 3 < k < 9 else 0) - (1 if 5 < k < 8 else 0), thatch_px(k, 1, THATCH, k < 7))
    c.vline(cx, yb - 13, yb - 8, (120, 100, 70))
    c.outline(OUTLINE)
    return c, (cx, yb)


def campfire(frame):
    c = Canvas(12, 14)
    cx, yb = 6, 12
    log = ramp(0x6a4428, 3)
    c.line(cx - 4, yb, cx + 3, yb - 2, log[1])
    c.line(cx - 3, yb - 2, cx + 4, yb, log[0])
    for k in range(6):
        c.put(cx - 4 + k * 2 - (k > 2), yb + (1 if k % 2 else 0), (120, 116, 110))
    shapes = [[1, 2, 3, 3, 2, 1], [1, 1, 2, 3, 3, 1]][frame]
    for i, half in enumerate(shapes):
        y = yb - 3 - (len(shapes) - 1 - i)
        for x in range(cx - half + 1 - frame, cx + half - frame + 1):
            hot = abs(x - cx + frame * 0.5) < half - 1
            c.put(x, y, (255, 236, 140) if hot and i > 2 else (255, 150, 40) if hot else (230, 80, 30), 254)
    c.outline(OUTLINE)
    return c, (cx, yb)


def tent():
    c = Canvas(20, 16)
    yb = 14
    cl = ramp(0xd8c8a0, 4)
    c.poly([(1, yb + 1), (9, 2), (17, yb + 1)], lambda x, y: cl[2] if x < 9 else cl[1])
    c.poly([(9, 2), (13, 1), (19, yb - 1), (17, yb + 1)], lambda x, y: cl[0])
    c.poly([(7, yb + 1), (9, yb - 6), (11, yb + 1)], lambda x, y: (60, 44, 30))
    c.outline(OUTLINE)
    return c, (9, yb)


def barrel():
    c = Canvas(8, 10)
    w = ramp(WOOD, 4)
    for y in range(1, 9):
        for x in range(1, 7):
            c.put(x, y, (90, 90, 96) if y in (2, 6) else w[3 if x < 3 else 2 if x < 5 else 1])
    c.outline(OUTLINE)
    return c, (4, 8)


def haystack():
    c = Canvas(14, 12)
    c.ellipse(7, 7, 6, 5, lambda nx, ny, x, y: thatch_px(x, y, 0xd8b04a, nx + ny < 0.2))
    c.outline(OUTLINE)
    return c, (7, 11)


def boat(frame):
    """a small sailing boat (people at sea)"""
    c = Canvas(26, 24)
    yb = 20
    hull = ramp(0x8a5a32, 4)
    c.poly([(2, yb - 4), (24, yb - 4), (21, yb), (5, yb)], lambda x, y: hull[2] if y < yb - 2 else hull[1])
    c.hline(2, 24, yb - 4, hull[3])
    c.vline(12, yb - 18, yb - 4, ramp(TIMBER, 3)[1])
    sail = ramp(0xece2c8, 3)
    bulge = 1 + frame
    c.poly([(13, yb - 17), (13, yb - 6), (21 + bulge, yb - 6)], lambda x, y: sail[2] if x < 16 else sail[1])
    c.poly([(11, yb - 15), (11, yb - 6), (5, yb - 6)], lambda x, y: sail[1])
    for x in range(13, 17):
        c.put(x, yb - 12, TEAM(200))
    c.outline(OUTLINE)
    return c, (13, yb)


def draw(sheet):
    sheet.add("hut", *hut())
    sheet.add("house", *house())
    sheet.add("house_tiled", *house(TILE_RED, True))
    sheet.add("hall", *hall())
    sheet.add("tower", *tower())
    sheet.add("ruin", *ruin())
    sheet.add("tumor", *tumor())
    sheet.add("shrine", *shrine())
    sheet.add("temple", *temple())
    sheet.add("cathedral", *cathedral())
    sheet.add("granary", *granary())
    sheet.add("mine", *mine())
    sheet.add("lumber", *lumber())
    sheet.add("smithy", *smithy())
    sheet.add("barracks", *barracks())
    sheet.add("market", *market())
    sheet.add("dock", *dock())
    sheet.add("library", *library())
    sheet.add("wall", *wall())
    sheet.add("well", *well())
    sheet.add("campfire0", *campfire(0))
    sheet.add("campfire1", *campfire(1))
    sheet.add("tent", *tent())
    sheet.add("barrel", *barrel())
    sheet.add("haystack", *haystack())
    sheet.add("boat0", *boat(0))
    sheet.add("boat1", *boat(1))
