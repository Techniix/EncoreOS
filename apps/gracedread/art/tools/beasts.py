"""
Grace & Dread art: animals and monsters (beasts.png) in the finish of the
painted land. Each is put together from rounded parts that lie at different
depths; the light falls on them from the upper left, and where one part
passes before another a thin shadow parts them. Two frames each, facing
right. They take the place of the first drawings under the same names.

Copyright (c) 2026 Techniix
SPDX-License-Identifier: MIT
"""
import math
from pixel import Canvas, ramp, shade, rgb, hsh, OUTLINE, TEAM


class Form:
    """a figure being put together: parts are ellipses (perhaps turned)
    with a colour and a depth; y up from the ground, x to the front"""
    def __init__(self, w, h, foot=None):
        self.c = Canvas(w, h)
        self.fx, self.fy = foot or (w // 2, h - 3)
        self.parts = []
        self.dots = []

    def e(self, x, y, rx, ry, col, z=0.0, rot=0.0, tex=None):
        self.parts.append((self.fx + x, self.fy - y, max(0.6, rx), max(0.6, ry), rgb(col) if isinstance(col, int) else col, z, rot, tex))
        return self

    def limb(self, x0, y0, x1, y1, r0, r1, col, z=0.0, tex=None):
        """a tapering limb from one point to another"""
        n = max(2, int(math.hypot(x1 - x0, y1 - y0) / 1.1))
        for k in range(n + 1):
            f = k / n
            self.e(x0 + (x1 - x0) * f, y0 + (y1 - y0) * f, r0 + (r1 - r0) * f, r0 + (r1 - r0) * f, col, z, 0, tex)
        return self

    def dot(self, x, y, col, glow=False):
        self.dots.append((self.fx + x, self.fy - y, col, glow))
        return self

    def done(self, outline=OUTLINE, contrast=1.0):
        c = self.c
        best = {}
        for idx, (cx, cy, rx, ry, col, z, rot, tex) in enumerate(self.parts):
            R = max(rx, ry) + 1.5
            cs, sn = math.cos(rot), math.sin(rot)
            for y in range(max(0, int(cy - R)), min(c.h - 1, int(cy + R + 1)) + 1):
                for x in range(max(0, int(cx - R)), min(c.w - 1, int(cx + R + 1)) + 1):
                    dx, dy = x + 0.5 - cx, y + 0.5 - cy
                    u, v = (dx * cs + dy * sn) / rx, (-dx * sn + dy * cs) / ry
                    q = u * u + v * v
                    if q > 1.0:
                        continue
                    nz = math.sqrt(1 - q)
                    d = z + nz * min(rx, ry) * 0.6
                    if (x, y) not in best or d > best[(x, y)][0]:
                        ux, uy = u * cs - v * sn, u * sn + v * cs
                        best[(x, y)] = (d, idx, ux, uy, nz, col, tex, z)
        for (x, y), (d, idx, nx, ny, nz, col, tex, z) in best.items():
            lit = (-(nx * 0.52 + ny * 0.78) * 0.62 + nz * 0.32) * contrast
            f = 0.92 + lit * 0.52
            if tex == "wool":
                h = hsh(x // 2, y // 2, 3)
                f += ((h % 5) - 2) * 0.055 + (0.07 if (x + y * 2) % 5 == 0 else 0)
            elif tex == "fur":
                f += 0.07 if hsh(x + y // 2, y // 3, 5) % 5 == 0 else -0.06 if hsh(x + y // 2, y // 3, 6) % 6 == 0 else 0
            elif tex == "rock":
                f += ((hsh(x // 3, y // 3, 7) % 5) - 2) * 0.06 - (0.16 if hsh(x // 4 + y // 5, y // 4, 8) % 11 == 0 else 0)
            elif tex == "scale":
                f += 0.08 if (x + (y // 2) * 2) % 4 == 0 else -0.05 if y % 2 else 0
            elif tex == "bark":
                f += -0.16 if (x + hsh(y // 4, 2) % 2) % 3 == 0 else 0.05
            for ox, oy in ((-1, 0), (1, 0), (0, -1), (0, 1)):      # a part before this one throws a line of shade
                o = best.get((x + ox, y + oy))
                if o and o[7] > z + 0.6 and o[0] > d + 0.5:
                    f -= 0.20
                    break
            f = round(f * 9) / 9                       # a few clear tones
            c.put(x, y, shade(col, max(0.42, min(1.5, f))))
        c.outline(outline)
        for (x, y, col, glow) in self.dots:
            c.put(x, y, rgb(col) if isinstance(col, int) else col, 254 if glow else 255)
        return c, (self.fx, self.fy)


def beast(f, col, L=11, H=5, leg=6, neck=(4, 3), head=(3.4, 2.8), muzzle=(2.4, 1.8), tail=None, ears=None, horns=None, belly=None,
          mane=None, patch=None, tex="fur", legs=None, lr=1.25, hump=0, face=None, tuft=None, hoof=0x3a2c24, snout=None, stripe=None):
    """an animal on four legs. L, H: half its length and height; neck: how
    far the head stands before and above the shoulder"""
    F = Form(int(L * 2 + neck[0] + 26), int(leg + H * 2 + neck[1] + 24), (int(L + 11), int(leg + H * 2 + neck[1] + 20)))
    lc = legs if legs is not None else col
    y0 = leg + H
    st = 1.6 if f else -0.4
    for (x, s, z) in ((-L * 0.68, -st, -4), (L * 0.52, st, -4), (-L * 0.50, st, 3), (L * 0.70, -st, 3)):
        c2 = shade(rgb(lc), 0.78) if z < 0 else lc
        F.limb(x, y0 - H * 0.5, x + s * 0.4, leg * 0.45, lr * 1.35, lr, c2, z, tex)
        F.limb(x + s * 0.4, leg * 0.45, x + s, 0.6, lr, lr * 0.85, c2, z)
        F.e(x + s + 0.3, 0.6, lr + 0.35, 1.0, hoof, z + 0.4)
    F.e(0, y0, L, H, col, 0, 0, tex)
    F.e(-L * 0.55, y0 + 0.2, L * 0.46, H * 1.02, col, 0.4, 0, tex)
    F.e(L * 0.55, y0 + 0.1, L * 0.44, H * 1.04, col, 0.5, 0, tex)
    if hump:
        F.e(-L * 0.05, y0 + H * 0.9, L * 0.42, hump, col, 0.8, 0, tex)
    if belly is not None:
        F.e(0, y0 - H * 0.62, L * 0.72, H * 0.42, belly, 1.6)
    if patch is not None:
        for (px, py, r) in ((-L * 0.45, 1.2, 2.8), (L * 0.18, 0.2, 2.4), (L * 0.62, 2.0, 1.7), (-L * 0.05, 2.6, 1.6)):
            F.e(px, y0 + py, r, r * 0.8, patch, 3.4, 0, tex)
    if stripe is not None:
        F.e(0, y0 + H * 0.82, L * 0.8, 0.9, stripe, 3.0)
    hx, hy = L * 0.82 + neck[0], y0 + H * 0.35 + neck[1] + (0 if not f else -0.4)
    F.limb(L * 0.74, y0 + H * 0.3, hx - 0.8, hy - 0.6, H * 0.62, head[1] * 0.78, col, 1.2, tex)
    if mane is not None:
        F.limb(L * 0.62, y0 + H * 0.85, hx - head[0] * 0.55, hy + head[1] * 0.9, 1.6, 1.5, mane, 2.2)
    hc = face if face is not None else col
    F.e(hx, hy, head[0], head[1], hc, 3.0, 0, tex)
    F.e(hx + head[0] * 0.8, hy - head[1] * 0.28, muzzle[0], muzzle[1], snout if snout is not None else hc, 3.3, 0.12)
    F.dot(hx + head[0] * 0.25, hy + head[1] * 0.28, 0x1c1618)
    F.dot(hx + head[0] * 0.8 + muzzle[0] - 0.4, hy - head[1] * 0.1, 0x2a2024)
    if ears is not None:
        n, ec = ears
        F.limb(hx - head[0] * 0.55, hy + head[1] * 0.8, hx - head[0] * 0.55 - 0.7, hy + head[1] * 0.8 + n, 1.15, 0.6, ec, 3.6)
        F.limb(hx - head[0] * 0.05, hy + head[1] * 0.9, hx + 0.1, hy + head[1] * 0.9 + n, 1.0, 0.5, shade(rgb(ec), 0.8), 2.6)
    if horns is not None:
        kind, hc2 = horns
        bx, by = hx - head[0] * 0.2, hy + head[1] * 0.9
        if kind == "antler":
            for s, z in ((-1, 2.4), (0.6, 4)):
                F.limb(bx, by, bx - 2.4 + s, by + 6, 0.75, 0.6, hc2, z)
                F.limb(bx - 1 + s * 0.5, by + 3, bx + 1.6 + s, by + 6.2, 0.6, 0.55, hc2, z)
                F.limb(bx - 2.0 + s, by + 5, bx - 4.4 + s, by + 7.4, 0.6, 0.5, hc2, z)
        elif kind == "curl":
            for k in range(9):
                a = 2.0 + k * 0.52
                F.e(bx - 0.6 + math.cos(a) * 2.5, by - 0.8 + math.sin(a) * 2.4, 1.05, 1.05, hc2, 4 + k * 0.05)
        elif kind == "back":
            F.limb(bx, by, bx - 3.6, by + 4.4, 0.95, 0.5, hc2, 4)
        elif kind == "up":
            F.limb(bx - 0.6, by, bx - 1.8, by + 3.0, 0.8, 0.5, hc2, 4)
            F.limb(bx + 1.0, by, bx + 2.0, by + 3.0, 0.8, 0.5, hc2, 2.8)
        elif kind == "tusk":
            F.limb(hx + head[0] * 0.9, hy - head[1] * 0.7, hx + head[0] * 0.9 + 1.8, hy + 0.8, 0.7, 0.5, hc2, 5)
    if tail is not None:
        kind, tc = tail
        wag = 0.8 if f else 0
        if kind == "brush":
            F.limb(-L * 0.95, y0 + H * 0.3, -L - 5, y0 + 1.4 + wag, 1.3, 2.2, tc, 0.3, tex)
            F.e(-L - 6.2, y0 + 1.6 + wag, 1.5, 1.3, tuft if tuft is not None else tc, 0.8)
        elif kind == "long":
            F.limb(-L * 0.98, y0 + H * 0.5, -L - 2.2, y0 - H * 0.9 + wag, 0.8, 0.7, tc, 0.3)
            F.e(-L - 2.4, y0 - H * 1.05 + wag, 1.2, 1.6, tuft if tuft is not None else tc, 0.6)
        elif kind == "hair":
            F.limb(-L * 0.95, y0 + H * 0.6, -L - 2.6 - wag, y0 - H * 0.8, 1.5, 1.3, tc, 0.3)
        else:
            F.e(-L * 1.0, y0 + H * 0.5, 1.6, 1.4, tc, 1.4)
    return F


# ------------------------------------------------------------ small fry

def fowl(f, col, wing, comb=0xd83a34, beak=0xe8a434, s=1.0, tailc=None):
    F = Form(int(26 * s) + 6, int(24 * s) + 4)
    dip = -1.6 if f else 0
    for x in (-1.0, 1.4):
        F.limb(x * s, 4 * s, x * s + (0.8 if f and x < 0 else 0), 0.6, 0.6, 0.6, beak, -1)
    F.e(0, 7 * s, 5.2 * s, 4.2 * s, col, 0, -0.18, "fur")
    for k in range(3):
        F.limb(-4 * s, (8 + k) * s, (-7.6 - k * 0.3) * s, (10.5 + k * 1.5) * s, 1.4 * s, 0.9 * s, tailc or wing, -0.5)
    F.e(-0.8 * s, 7.2 * s, 3.2 * s, 2.2 * s, wing, 2.4, -0.1)
    hx, hy = 5.2 * s + (1 if f else 0), 12.2 * s + dip
    F.limb(3.4 * s, 8.6 * s, hx - 0.4, hy - 1, 2.3 * s, 1.7 * s, col, 1)
    F.e(hx, hy, 2.2 * s, 2.0 * s, col, 2)
    if comb is not None:
        for k in range(3):
            F.e(hx - 1.2 * s + k * 1.1 * s, hy + 2.1 * s, 0.8, 1.0, comb, 2.6)
        F.e(hx + 1.6 * s, hy - 1.9 * s, 0.8, 1.0, comb, 2.8)
    F.limb(hx + 1.8 * s, hy - 0.1, hx + 3.6 * s, hy - 0.5, 0.8, 0.5, beak, 2.6)
    F.dot(hx + 0.7 * s, hy + 0.4, 0x1c1618)
    return F.done()


def raptor(f, col, wing, tip, s=1.0, head=None, beak=0xe8b040, person=None):
    F = Form(int(54 * s) + 6, int(38 * s) + 8, (int(27 * s) + 2, int(38 * s) + 4))
    by = 15 * s
    up = 1 if f == 0 else -0.55
    for side, z in ((1, -2), (-1, 3)):
        c2 = shade(rgb(wing), 0.8) if z < 0 else wing
        ax = -1 * s
        for k in range(7):
            g = k / 6
            x0, y0 = ax - 1.6 * k * s * 0.55, by + 1.5 * s + (3.8 * k * s * 0.5) * up
            F.limb(x0, y0, x0 - (4.6 - g) * s, y0 - (4.5 + 2 * g) * s, 1.7 * s, 0.9 * s, c2 if k < 5 else tip, z - k * 0.06)
        F.limb(ax + 1.5 * s, by + 1 * s, ax - 5.6 * s, by + 1.5 * s + 11.4 * s * up, 2.0 * s, 1.0 * s, shade(rgb(wing), 1.12) if z > 0 else c2, z + 0.5)
    F.limb(-5 * s, by - 0.5 * s, -10.5 * s, by - 3 * s, 2.0 * s, 2.4 * s, tip, -0.4)
    F.e(0, by, 6.4 * s, 3.3 * s, col, 0, -0.16, "fur")
    if person is None:
        F.e(6.6 * s, by + 2.4 * s, 2.7 * s, 2.4 * s, head if head is not None else col, 1.6)
        F.limb(8.8 * s, by + 2.2 * s, 10.8 * s, by + 1.0 * s, 1.0 * s, 0.6, beak, 2)
        F.dot(7.3 * s, by + 3.0 * s, 0x1c1618)
        for x in (-0.5, 1.6):
            F.limb(x * s, by - 2.8 * s, (x - 1.4) * s, by - 5 * s, 0.8, 0.7, beak, 1)
    else:                                              # a harpy: a face, hair, claws
        F.limb(3.5 * s, by + 1 * s, 5.4 * s, by + 4 * s, 2.3 * s, 1.8 * s, person, 1.4)
        F.e(6 * s, by + 6.4 * s, 2.7 * s, 2.8 * s, person, 2)
        F.limb(5.6 * s, by + 8.6 * s, 1.0 * s, by + 5 * s, 1.9 * s, 1.0 * s, 0x5a3a6a, 2.6)
        F.dot(7.2 * s, by + 6.8 * s, 0xf0d040, True)
        for x in (-1, 2):
            F.limb(x * s, by - 2.6 * s, (x + 1.8) * s, by - 7 * s, 1.0, 0.8, beak, 1)
            F.limb((x + 1.8) * s, by - 7 * s, (x + 3.4) * s, by - 8 * s, 0.7, 0.5, 0x3a2c24, 1.4)
    return F.done()


def standing(f, skin, cloth, tall=17, wide=4.4, head=3.4, eyes=(20, 20, 20), glow=False, tex=None, ctex=None, arms=1.5, legs=1.7, hunch=0.0,
             reach=0.0, extra=None, legc=None, outline=OUTLINE):
    """something on two legs"""
    F = Form(int(wide * 4 + 34), int(tall + head * 2 + 26), (int(wide * 2 + 16), int(tall + head * 2 + 22)))
    lg = tall * 0.42
    st = 1.5 if f else -0.3
    lc = legc if legc is not None else cloth
    for x, s, z in ((-wide * 0.45, -st, -2), (wide * 0.45, st, 1)):
        F.limb(x, lg + 1, x + s, 1.2, legs, legs * 0.85, shade(rgb(lc), 0.8) if z < 0 else lc, z, ctex)
        F.e(x + s + 0.8, 1.0, legs + 0.7, 1.2, 0x3a2c28, z + 0.4)
    ty = lg + (tall - lg) * 0.5
    F.e(hunch * 0.4, ty, wide, (tall - lg) * 0.62, cloth, 0, -hunch * 0.05, ctex)
    F.e(hunch * 0.7, ty + (tall - lg) * 0.24, wide * 1.08, (tall - lg) * 0.34, cloth, 0.6, 0, ctex)
    sy = lg + (tall - lg) * 0.86
    sw = 1.2 if f else -0.8
    F.limb(-wide * 0.95 + hunch, sy, -wide * 1.15 - sw + reach * 0.6, sy - (tall - lg) * (0.8 - reach * 0.05), arms, arms * 0.85, shade(rgb(skin), 0.82), -2.5, tex)
    F.limb(wide * 0.85 + hunch, sy, wide * 1.1 + sw + reach, sy - (tall - lg) * (0.8 - reach * 0.07), arms, arms * 0.85, skin, 3, tex)
    hx, hy = hunch + 0.4, tall + head * 0.75
    F.e(hx, hy, head, head * 1.04, skin, 2, 0, tex)
    F.dot(hx + head * 0.25, hy + 0.6, eyes, glow)
    F.dot(hx + head * 0.8, hy + 0.6, eyes, glow)
    F.head = (hx, hy, head)
    F.shoulder = (sy, wide, hunch)
    if extra:
        extra(F)
    return F.done(outline)


def horns(col, n=5.0, spread=1.0):
    def add(F):
        x, y, h = F.head
        F.limb(x - h * 0.6, y + h * 0.6, x - h * 0.6 - 1.6 * spread, y + h * 0.6 + n, 1.0, 0.5, col, 3)
        F.limb(x + h * 0.5, y + h * 0.7, x + h * 0.5 + 1.6 * spread, y + h * 0.7 + n, 1.0, 0.5, col, 3)
    return add


def demon_parts(F):
    horns(0x3a2a2a, 4.5, 1.3)(F)
    sy, w, h = F.shoulder
    for s, z in ((-1, -3), (1, -3.4)):
        for k in range(5):
            F.limb(-1, sy, -6 - k * 1.6 if s < 0 else 6 + k * 1.4, sy + 7 - k * 3.2, 0.9, 0.5, 0x7a1a18 if k % 2 else 0x5a1412, z)
        for k in range(12):
            F.e((-3 - k * 0.7) * (1 if s < 0 else -0.9), sy + 4.5 - k * 0.45, 2.4, 2.8 - k * 0.12, 0x6a1614, z - 0.5)
    F.limb(-w * 0.8, sy * 0.5, -w - 5, sy * 0.5 - 4, 0.9, 0.7, 0xa01c18, -1)
    F.e(-w - 5.6, sy * 0.5 - 3, 1.3, 1.5, 0x3a2a2a, 0)


def skeleton(f):
    F = Form(34, 40, (15, 36))
    bone, dark = 0xeee8d4, 0xc8bfa6
    st = 1.6 if f else -0.3
    for x, s, z in ((-1.6, -st, -2), (1.6, st, 1)):
        F.limb(x, 8.5, x + s * 0.4, 5, 0.9, 1.0, dark if z < 0 else bone, z)
        F.limb(x + s * 0.4, 5, x + s, 1, 0.8, 0.9, dark if z < 0 else bone, z)
        F.e(x + s + 0.8, 0.9, 1.6, 0.9, dark if z < 0 else bone, z)
    F.limb(0, 9, 0, 17, 0.9, 0.9, dark, 0)
    F.e(0, 9.2, 2.6, 1.4, bone, 0.5)
    for k in range(3):
        F.e(0.2, 12.2 + k * 1.9, 3.2 - abs(k - 1) * 0.3, 0.75, bone, 1.4)
    F.limb(-3, 16.4, -5 - st * 0.5, 9.5, 0.8, 0.8, dark, -2)
    F.limb(3, 16.4, 6 + st * 0.5, 11, 0.8, 0.8, bone, 3)
    F.limb(6 + st * 0.5, 9.5, 8 + st, 20, 0.8, 0.6, 0x9aa0a8, 3.4)
    F.e(0.6, 21, 3.3, 3.2, bone, 2)
    F.e(1.4, 18.6, 2.0, 1.4, bone, 1.8)
    for x in (1, 3):
        F.dot(x, 21.4, 0x2a2024)
        F.dot(x, 20.6, 0x5a1a1a)
    F.dot(1, 18.4, 0x6a6050)
    F.dot(3, 18.4, 0x6a6050)
    return F.done()


def crab(f):
    F = Form(28, 18)
    for k in range(3):
        for s in (-1, 1):
            F.limb(s * (3 + k), 4, s * (6.5 + k * 1.1) + (0.7 if (k + f) % 2 else 0), 0.7, 0.8, 0.6, 0xb03c22, -1)
    F.e(0, 5, 6, 3.5, 0xe25a34, 0)
    for s in (-1, 1):
        F.limb(s * 5, 6, s * 8, 9 + f, 1.1, 1.0, 0xd84c2a, 1)
        F.e(s * 8.4, 10.6 + f, 2.0, 1.9, 0xee6c40, 2)
        F.limb(s * 1.6, 8, s * 1.8, 10, 0.6, 0.6, 0xb03c22, 1)
        F.dot(s * 1.8, 10.4, 0x1c1618)
    return F.done()


def frog(f):
    F = Form(22, 16)
    h = 1.6 if f else 0
    F.limb(-3.5, 3 + h, -5.6, 0.9, 1.8, 1.2, 0x3e8a38, 1)
    F.limb(3, 3, 3.8, 0.8, 1.0, 0.8, 0x3e8a38, 1.4)
    F.e(0, 4 + h, 5, 3.2, 0x58b048, 0, 0.12)
    F.e(1.6, 2.8 + h, 3.2, 1.6, 0xcfe09a, 0.9)
    F.e(2.8, 7.2 + h, 1.5, 1.5, 0x6cc45a, 2)
    F.e(0.0, 7.0 + h, 1.4, 1.4, 0x58b048, 1)
    F.dot(3.2, 7.4 + h, 0x1c1618)
    return F.done()


def fish(f):
    F = Form(26, 14)
    F.e(0, 5, 6, 2.8, 0x7ab8dc, 0, 0, "scale")
    F.e(0.6, 3.6, 4.6, 1.3, 0xdcecf0, 0.8)
    w = 1.2 if f else -0.8
    F.limb(-5.5, 5, -8.4, 7 + w, 1.0, 1.4, 0x5a94c0, -0.4)
    F.limb(-5.5, 5, -8.4, 3 + w, 1.0, 1.2, 0x5a94c0, -0.4)
    F.limb(-0.6, 7.2, -2, 8.8, 1.2, 0.6, 0x5a94c0, 0.2)
    F.dot(3.8, 5.6, 0x1c1618)
    return F.done((26, 50, 78))


def slime(f):
    F = Form(28, 22)
    F.e(0, 5 - f, 8 + f, 6 - f, 0x58c456, 0)
    F.e(-2.6, 8 - f * 1.6, 2.4, 1.7, 0xb8f2a4, 3)
    F.e(1.5, 3.6, 2.6, 1.6, 0x3c9a48, 3.4)
    for x in (1, 4):
        F.dot(x, 6 - f, 0x16301a)
        F.dot(x, 7 - f, 0x16301a)
    return F.done((22, 66, 34))


def turtle(f):
    F = Form(28, 18)
    st = 0.8 if f else 0
    for x, z in ((-4, -1), (4, -1), (-3, 2), (5, 2)):
        F.limb(x, 3, x + st * (1 if z > 0 else -1), 0.8, 1.4, 1.1, 0x6a9a4a, z)
    F.e(0, 5.4, 6.4, 4.6, 0x5a7a3a, 1, 0, "scale")
    for k in range(3):
        F.e(-3 + k * 3, 6.6 + (k == 1) * 1.2, 1.6, 1.3, 0x86a24e, 4)
    F.e(0, 2.6, 6.8, 1.2, 0xc0a860, 2.2)
    F.limb(6, 4.4, 9, 6 + st * 0.6, 1.4, 1.8, 0x7aac56, 1)
    F.dot(9.6, 6.6 + st * 0.6, 0x1c1618)
    return F.done()


def snail(f):
    F = Form(28, 20)
    F.limb(-7, 1.2, 6 + f, 1.4, 1.2, 1.6, 0xd8b088, 0)
    F.limb(6 + f, 1.6, 8 + f, 5.5, 1.5, 1.2, 0xe0bc94, 0.4)
    for s in (-0.4, 1.4):
        F.limb(8 + f + s, 6, 8.6 + f + s * 1.4, 9.4, 0.5, 0.5, 0xd8b088, 1)
        F.dot(8.6 + f + s * 1.4, 9.8, 0x1c1618)
    F.e(-1.4, 7, 5.6, 5.4, 0xb8743e, 2)
    for k in range(22):
        a, r = k * 0.55, 4.6 - k * 0.2
        F.e(-1.4 + math.cos(a) * r, 7 + math.sin(a) * r, 0.7, 0.7, 0x7a4424, 5)
    return F.done()


def lizard(f):
    F = Form(36, 14)
    st = 1.0 if f else -0.4
    for x, z in ((-4, -1), (4, -1), (-3, 2), (5, 2)):
        F.limb(x, 3, x + 1.6 + st * (1 if z > 0 else -1), 0.7, 0.9, 0.7, 0xb8883e, z)
    F.limb(-5, 3, -14, 2 + st, 1.7, 0.6, 0xc89a48, 0)
    F.e(0, 3.4, 6.4, 2.3, 0xd8aa54, 0.6, 0, "scale")
    F.e(8, 4.6, 2.8, 1.8, 0xdcb05a, 1.2)
    F.dot(9, 5.2, 0x1c1618)
    return F.done()


def squirrel(f):
    F = Form(28, 24)
    h = 1 if f else 0
    for k in range(9):
        a = -0.6 + k * 0.42
        F.e(-6 + math.cos(a + 2.2) * 3.4, 8 + math.sin(a + 2.2) * -5.4 + 1.5, 2.2, 2.2, 0xc4682e, -1 + k * 0.02, 0, "fur")
    F.limb(-1, 2, 1.5, 0.8, 1.6, 1.0, 0xa85426, 2)
    F.e(0, 5 + h, 3.8, 3.8, 0xcc7034, 0, 0.3, "fur")
    F.e(1.6, 4.6 + h, 1.8, 2.4, 0xf0dcc0, 2.2)
    F.e(3.2, 9.4 + h, 2.6, 2.4, 0xd07838, 2)
    F.limb(2, 11.2 + h, 1.6, 13 + h, 0.8, 0.5, 0xa85426, 2.4)
    F.limb(1.8, 6.4 + h, 4.4, 6.2 + h, 0.8, 0.7, 0xa85426, 3)
    F.e(5, 6.6 + h, 1.2, 1.4, 0x8a5a30, 3.4)
    F.dot(4.2, 10 + h, 0x1c1618)
    return F.done()


def penguin(f):
    F = Form(24, 26)
    t = 0.9 if f else -0.5
    for x in (-1.6, 2):
        F.e(x + t * 0.5, 0.9, 1.9, 0.9, 0xeea030, 1)
    F.e(0, 7, 4.4, 6.4, 0x2c3444, 0, t * 0.06)
    F.e(1.4, 6.4, 3.0, 5.0, 0xf6f6f2, 2)
    F.limb(-3.6, 10, -5 - t, 4.6, 1.3, 0.9, 0x232a38, 1)
    F.limb(3.8, 10, 5 + t, 5, 1.0, 0.8, 0x232a38, 3.4)
    F.e(0.6, 14, 3.2, 3.0, 0x2c3444, 2.4)
    F.e(2.2, 13.2, 1.4, 1.2, 0xf6f6f2, 4)
    F.limb(3.4, 13.8, 5.6, 13.4, 0.9, 0.5, 0xeea030, 4)
    F.dot(1.8, 14.8, 0xf6f6f2)
    F.dot(2.2, 14.8, 0x101418)
    return F.done()


def monkey(f):
    F = Form(34, 30)
    st = 1.4 if f else -0.3
    for k in range(10):
        a = k * 0.42
        F.e(-5 - 3.4 * math.sin(a * 0.75), 6 + k * 1.1, 0.8, 0.8, 0x7a5230, -2)
    for x, s, z in ((-1.8, -st, -1), (1.8, st, 1)):
        F.limb(x, 6, x + s, 1, 1.4, 1.1, 0x8a5e38, z, "fur")
        F.e(x + s + 0.8, 0.9, 1.8, 0.9, 0xd8b088, z + 0.4)
    F.e(0.4, 9, 3.6, 4.4, 0x8a5e38, 0, 0, "fur")
    F.e(1.4, 8.8, 2.1, 3.2, 0xd8b894, 2.4)
    F.limb(-3, 11.6, -4.4 - st, 5.4, 1.2, 1.0, 0x7a5230, -2)
    F.limb(3.4, 11.6, 6 + st, 6.4, 1.2, 1.0, 0x8a5e38, 3, "fur")
    F.e(1, 16, 3.7, 3.4, 0x8a5e38, 2, 0, "fur")
    F.e(-2.6, 16, 1.3, 1.3, 0xd8b088, 2.4)
    F.e(2.2, 15.6, 2.5, 2.6, 0xe4c49c, 4)
    F.dot(2, 16.6, 0x1c1618)
    F.dot(4, 16.6, 0x1c1618)
    F.dot(3, 14.6, 0x7a4a34)
    return F.done()


# ------------------------------------------------------------ the great

def golem(f):
    F = Form(48, 52, (22, 47))
    st = 1.2 if f else -0.4
    g = 0x9a948a
    for x, s, z in ((-5, -st, -2), (5, st, 1)):
        F.e(x + s, 4, 3.8, 4.4, shade(rgb(g), 0.85) if z < 0 else g, z, 0, "rock")
    F.e(0, 17, 10.5, 9.5, g, 0, 0, "rock")
    F.e(-2, 23, 9, 5.5, 0xa49e94, 1, 0, "rock")
    F.limb(-10, 22, -13 - st, 10, 4.4, 3.8, 0x8a847a, -2, "rock")
    F.limb(10, 22, 14 + st, 10, 4.6, 4.2, g, 3, "rock")
    F.e(-6, 27.5, 5, 1.8, 0x7aa04a, 6)
    F.e(2, 31, 5, 4.4, 0xa49e94, 3, 0, "rock")
    for x in (3, 6):
        F.dot(x, 31.6, 0xffb040, True)
        F.dot(x + 1, 31.6, 0xffd880, True)
    for (x, y) in ((0, 18), (1, 17), (2, 18), (1, 19), (1, 20), (0, 16), (2, 15)):
        F.dot(x, y, 0xffa038, True)
    return F.done()


def titan(f):
    """older than the peoples: a hill that walks"""
    F = Form(60, 68, (28, 63))
    st = 1.4 if f else -0.4
    s1, s2 = 0x86828e, 0x9a96a2
    for x, s, z in ((-6, -st, -2), (6, st, 1)):
        F.limb(x, 17, x + s, 5, 5.0, 4.2, shade(rgb(s1), 0.85) if z < 0 else s1, z, "rock")
        F.e(x + s + 1, 2.6, 5.4, 2.8, s1, z + 0.4, 0, "rock")
    F.e(0, 27, 11.5, 11, s1, 0, 0, "rock")
    F.e(0, 35, 14, 6.5, s2, 1, 0, "rock")
    F.limb(-13, 34, -17 - st, 16, 4.8, 4.2, 0x74707c, -2, "rock")
    F.limb(13, 34, 18 + st, 16, 5.0, 4.8, s2, 3, "rock")
    for x, r in ((-13, 5.4), (13, 5.8)):               # crags on its shoulders, grown over
        F.e(x, 39, r, 4.2, s2, 4, 0, "rock")
        F.e(x - 0.6, 42, r * 0.85, 1.6, 0x6e9a48, 8)
        F.limb(x - 1, 42, x - 1.5, 47, 0.8, 0.6, 0x6a4a30, 7)
        F.e(x - 1.5, 49, 3, 2.6, 0x5a9a48, 9, 0, "wool")
    F.e(1.6, 45.5, 6, 5.6, s2, 3, 0, "rock")
    F.e(0.6, 50.4, 5.2, 1.8, 0x6e9a48, 9)
    F.e(3.2, 44.6, 4.6, 1.1, 0x4a4654, 8)
    for x in (2, 3, 6, 7):
        F.dot(x, 45.4, 0xffd860, True)
        F.dot(x, 46.4, 0xfff4b0, True)
    for k in range(9):                                 # signs cut in its chest
        a = k * 0.7
        F.dot(1 + math.cos(a) * (1.5 + k * 0.45), 29 + math.sin(a) * (1.5 + k * 0.45), 0xffc850, True)
    return F.done()


def treant(f):
    F = Form(50, 62, (24, 57))
    b = 0x7e5636
    st = 1 if f else -0.3
    for x, s, z in ((-5, -st, -2), (5, st, 1)):
        F.limb(x * 0.7, 13, x + s, 2, 3.4, 2.4, shade(rgb(b), 0.82) if z < 0 else b, z, "bark")
        for k in (-2, 0, 2):
            F.limb(x + s, 2, x + s + k * 1.4, 0.8, 1.2, 0.8, b, z, "bark")
    F.limb(0, 11, 0, 28, 6.4, 5.4, b, 0, "bark")
    F.limb(-5, 25, -14 - st, 17, 2.4, 1.5, 0x6a4a2e, -2, "bark")
    F.limb(6, 25, 15 + st, 19, 2.4, 1.6, b, 3, "bark")
    for k in (-1, 0, 1):
        F.limb(15 + st, 19, 18 + st, 19 + k * 2.4, 0.9, 0.6, b, 3)
    F.e(2.4, 21, 2.6, 1.2, 0x3a2618, 6)
    for x in (0, 1, 5, 6):
        F.dot(x, 25, 0xe8ff90, True)
    for (x, y, r, z) in ((-9, 34, 8, 1), (9, 34, 8, 1), (0, 38, 10, 2), (-4, 32, 7, 3), (6, 31, 6.5, 4), (0, 45, 7, 1.5)):
        F.e(x, y, r, r * 0.82, 0x4c9444 if z != 2 else 0x5aa84e, z, 0, "wool")
    return F.done((32, 48, 30))


def dragon(f):
    F = Form(100, 78, (46, 70))
    g, d, bl = 0xc8402e, 0x8e2620, 0xe8b468
    st = 1.6 if f else -0.5
    up = 1 if f == 0 else -0.25
    for z, c2 in ((-6, 0x8a2a24), (5, 0xa83428)):      # wings: fingers and the skin between
        rx, ry = -2 + (3 if z < 0 else 0), 28
        ex, ey = rx - 6, ry + 20 * up + 6
        tips = [(ex - 24 + k * 9 + (4 if z < 0 else 0), ey - 5 - k * 4 - (6 if up < 0 else 0) * 0) for k in range(4)]
        for k in range(3):
            (x0, y0), (x1, y1) = tips[k], tips[k + 1]
            for q in range(9):
                t = q / 8
                mx, my = x0 + (x1 - x0) * t, y0 + (y1 - y0) * t + 3.5 * math.sin(t * math.pi) * up
                F.limb(ex, ey, mx, my, 1.0, 1.0, shade(rgb(0xd87a48), 0.86 if z < 0 else 1.0), z - 0.6)
        F.limb(rx, ry, ex, ey, 2.2, 1.6, c2, z + 0.4, "scale")
        for (x, y) in tips:
            F.limb(ex, ey, x, y, 1.1, 0.7, c2, z + 0.3)
    F.limb(-11, 20, -24, 13, 5.0, 3.0, g, 0, "scale")
    F.limb(-24, 13, -38, 18 + st, 3.0, 1.2, g, 0, "scale")
    F.e(-40, 19 + st, 3, 2, d, 0.5)
    for x, s, z in ((-9, -st, -3), (9, st, -3), (-6, st, 4), (12, -st, 4)):
        c2 = shade(rgb(g), 0.8) if z < 0 else g
        F.limb(x, 16, x + 2 + s, 8, 3.8, 2.4, c2, z, "scale")
        F.limb(x + 2 + s, 8, x + s, 2, 2.2, 1.8, c2, z, "scale")
        for k in (0, 2, 4):
            F.limb(x + s, 1.6, x + s + k, 0.8, 1.0, 0.6, 0xf0e4c8, z + 0.5)
    F.e(0, 20, 14, 8.5, g, 0, 0.05, "scale")
    F.e(3, 14.5, 11, 4.0, bl, 2.4, 0.05)
    F.limb(12, 24, 22, 37, 5.0, 3.4, g, 1, "scale")
    F.limb(14, 21, 24, 35, 2.4, 1.8, bl, 2.6)
    F.e(26, 40, 5.6, 4.2, g, 3, 0, "scale")
    F.e(32, 38.4, 4.8, 2.6, g, 3.4, 0.1, "scale")
    F.e(31, 36, 4.4, 1.3, d, 3.2)
    F.limb(24, 43, 18, 48, 1.3, 0.6, 0xf0e4c8, 4)
    F.limb(26, 43.5, 21, 50, 1.2, 0.5, 0xd8c8a4, 2.6)
    for k in range(9):                                 # a crest down its back
        t = k / 8
        x, y = 20 - t * 38, 38 - t * 12 - (4 if k > 3 else 0) - max(0, k - 5) * 2
        F.limb(x, y - 1, x - 1.5, y + 2.4, 1.0, 0.5, d, 4)
    F.dot(28, 41, 0xffe860, True)
    F.dot(29, 41, 0xffe860, True)
    F.dot(35, 39.4, 0x3a1410)
    return F.done()


def serpent(f):
    F = Form(74, 40, (34, 34))
    g = 0x3a948e
    for k in range(38):
        x = -28 + k * 1.35
        y = 6 + 5.5 * math.sin((k + f * 5) * 0.42)
        F.e(x, y, 3.4 - abs(k - 22) * 0.05, 3.4 - abs(k - 22) * 0.05, g, 0.02 * k, 0, "scale")
        if k % 3 == 0:
            F.limb(x, y + 3, x - 1, y + 6, 1.0, 0.5, 0xe88a5a, 1.4)
    hy = 13 + 2 * f
    F.limb(22, 9 + 5.5 * math.sin((37 + f * 5) * 0.42) * 0.4, 26, hy, 3.4, 3.6, g, 2, "scale")
    F.e(28, hy + 1, 5, 3.8, 0x46a49a, 3, 0, "scale")
    F.e(32.5, hy, 3, 2.2, 0x46a49a, 3.4)
    F.limb(26, hy + 4, 22, hy + 9, 1.2, 0.6, 0xe88a5a, 4)
    F.dot(30, hy + 2, 0xffe860, True)
    F.dot(31, hy + 2, 0xffe860, True)
    return F.done((16, 44, 50))


def sandworm(f):
    F = Form(48, 50, (22, 45))
    for k in range(8):
        t = k / 7
        x = math.sin(k * 0.55 + f * 0.8) * 3.4
        F.e(x, 3 + k * 4.3, 9.6 - t * 1.8, 4.4, 0xd0a058 if k % 2 else 0xba8a48, k * 0.4, 0, "rock")
    x = math.sin(8 * 0.55 + f * 0.8) * 3.4
    F.e(x + 1, 36, 8.4, 5.2, 0xc8984e, 4)
    F.e(x + 1.6, 37, 5.8, 3.6, 0x6e2420, 9)
    F.e(x + 1.8, 37, 3, 1.8, 0x2e1012, 12)
    for k in range(10):
        a = k * 0.628
        F.dot(x + 1.6 + math.cos(a) * 5, 37 + math.sin(a) * 3, 0xf4ead0)
    return F.done()


def phoenix(f):
    c, foot = raptor(f, 0xff7a28, 0xffa838, 0xffe070, 1.25, 0xffc040, 0xfff0a0)
    c.a[:, :, 3][c.a[:, :, 3] > 0] = 254
    return c, foot


def visitor(f):
    F = Form(60, 36, (28, 31))
    F.e(0, 14, 10, 8.5, 0xb8ecf6, -1)
    F.e(-3, 18, 3, 2.4, 0xf4ffff, 6)
    F.e(1, 14.5, 2.4, 3, 0x6ac46a, 5)
    F.dot(0, 15, 0x101418)
    F.dot(2, 15, 0x101418)
    F.e(0, 9, 23, 5.4, 0xb4bcc8, 7)
    F.e(0, 6.4, 15, 3.2, 0x7e8898, 8)
    for k in range(7):
        F.dot(-18 + k * 6, 9 - (abs(k - 3) < 2), 0x8effb0 if (k + f) % 2 else 0xffd060, True)
    return F.done()


def caravan(f):
    F = Form(74, 44, (40, 39))
    w = 0x9a6a3c
    for x in (2, 20):
        for k in range(16):
            a = k * 0.3927
            F.e(x + math.cos(a) * 5, 5.8 + math.sin(a) * 5, 1.1, 1.1, 0x6a4628, 6)
        for k in range(4):
            a = k * 0.785 + f * 0.4
            F.limb(x - math.cos(a) * 5, 5.8 - math.sin(a) * 5, x + math.cos(a) * 5, 5.8 + math.sin(a) * 5, 0.6, 0.6, 0x8a5e36, 5)
        F.e(x, 5.8, 1.6, 1.6, 0x4a3020, 7)
    for y in range(3):
        F.limb(-5, 11 + y * 1.8, 27, 11 + y * 1.8, 1.3, 1.3, w if y % 2 else 0xb07c48, 3)
    for k in range(17):
        F.limb(-4 + k * 1.9, 16, -4 + k * 1.9 + 0.6, 17 + 11 * math.sin(min(1, 0.55 + 0.45 * math.sin((k + 1) / 18 * math.pi)) * 1.57), 1.7, 1.6, 0xf2e6c8 if k % 4 else 0xd8c8a0, 1 + 0.02 * k)
    ox = -21
    for x, s, z in ((-5, 1, -3), (4, -1, -3), (-3, -1, 3), (6, 1, 3)):
        F.limb(ox + x, 8, ox + x + s * (1.2 if f else -0.3), 1, 1.8, 1.3, 0x7a5638 if z > 0 else 0x5e4028, z)
    F.e(ox, 11.5, 9, 5, 0x9a6e48, 0, 0, "fur")
    F.limb(ox - 7, 13, ox - 12, 13, 3.4, 2.6, 0x9a6e48, 1, "fur")
    F.e(ox - 14, 12, 3.2, 2.6, 0xa87a52, 2)
    F.limb(ox - 12, 15, ox - 10, 18, 0.9, 0.5, 0xf0e4c8, 3)
    F.limb(ox - 13, 15, ox - 15, 18, 0.9, 0.5, 0xf0e4c8, 3)
    F.dot(ox - 14, 13, 0x1c1618)
    F.limb(ox + 6, 13, -5, 12, 0.7, 0.7, 0x6a4628, 4)
    return F.done()


def hooded(f, cloak, face, eye, glow=True, s=1.0, legs=False, rents=None):
    """a robe with something in it that has no feet"""
    F = Form(int(34 * s), int(44 * s), (int(15 * s), int(40 * s)))
    sw = 1.2 if f else -0.8
    for k in range(9):
        t = k / 8
        F.e(-sw * (1 - t) * 1.6, (3 + k * 2.3) * s, (5.4 - t * 1.6 + (0.6 if k == 0 else 0)) * s, 2.6 * s, cloak, 0.05 * k)
    for x in range(-2, 3):                             # its hem in rags
        F.limb((x * 2.2 - sw) * s, 4 * s, (x * 2.4 - sw * 2) * s, (1.4 - abs(x) * 0.3) * s, 1.3 * s, 0.6, shade(rgb(cloak), 0.8), 0.6)
    F.limb(-4 * s, 19 * s, (-7 - sw) * s, 11 * s, 2.0 * s, 1.6 * s, shade(rgb(cloak), 0.85), -1)
    F.limb(4 * s, 19 * s, (9 + sw) * s, 13 * s, 2.0 * s, 1.7 * s, cloak, 2)
    F.e((9.6 + sw) * s, 12 * s, 1.4 * s, 1.4 * s, face, 2.6)
    F.e(0.5 * s, 25 * s, 4.8 * s, 5.0 * s, cloak, 2)
    F.limb(-1 * s, 29 * s, -4 * s, 30.5 * s, 1.8 * s, 0.7, cloak, 2)
    F.e(2.2 * s, 24.4 * s, 2.7 * s, 3.2 * s, 0x181420, 6)
    for x in (1.6, 3.8):
        F.dot(x * s, 25 * s, eye, glow)
        if s > 1.1:
            F.dot(x * s + 1, 25 * s, eye, glow)
    if rents:
        for k in range(14):
            F.dot(-4 * s + hsh(k, 3) % int(9 * s), 4 * s + hsh(k, 4) % int(16 * s), rents, True)
    return F.done()


def draw(sheet):
    W = 0xf4f0e6
    kinds = {
        "sheep": lambda f: beast(f, W, 7.5, 5.4, 4, (1.5, 1.2), (2.6, 2.6), (1.6, 1.4), tail=("bob", W), ears=(0.6, 0x4a4040), tex="wool", legs=0x4a4040, face=0x544a4a, lr=1.0).done(),
        "deer": lambda f: beast(f, 0xc0844c, 8, 3.9, 8, (3.4, 6), (2.8, 2.4), (2.2, 1.4), tail=("bob", 0xf4ecd8), ears=(2.2, 0xa86c3c), horns=("antler", 0xd8c094), belly=0xf0e0c4, lr=0.95).done(),
        "wolf": lambda f: beast(f, 0x8e929e, 8.4, 3.8, 6, (3.2, 2.2), (3.0, 2.5), (2.6, 1.4), tail=("brush", 0x7e828e), ears=(2.0, 0x6e727e), belly=0xd8d8d8, lr=1.1, stripe=0x6a6e7a).done(),
        "bear": lambda f: beast(f, 0x7e5232, 11, 6.6, 5, (3.0, 1.0), (4.2, 3.7), (2.8, 2.0), tail=("bob", 0x6a4428), ears=(0.9, 0x6a4428), lr=2.0, snout=0xb88a60).done(),
        "rabbit": lambda f: beast(f, 0xd0bca0, 4.4, 3.0, 2.2, (1.0, 1.4), (2.0, 1.9), (1.0, 0.9), tail=("bob", 0xfaf6ee), ears=(3.4, 0xc0a888), lr=0.9, hoof=0xb09a7c).done(),
        "fox": lambda f: beast(f, 0xe07e34, 6.6, 3.0, 4.6, (2.4, 1.6), (2.5, 2.1), (2.2, 1.0), tail=("brush", 0xe07e34), tuft=0xfaf4ea, ears=(1.8, 0x4a2c20), belly=0xfaf0e0, legs=0x5a3424, lr=0.9).done(),
        "boar": lambda f: beast(f, 0x7a563c, 8.6, 5.0, 4, (2.4, -0.4), (3.6, 3.1), (2.6, 1.8), tail=("long", 0x5e4030), ears=(1.2, 0x5e4030), horns=("tusk", 0xfaf4e4), mane=0x4a3226, lr=1.2, snout=0xb08468).done(),
        "cow": lambda f: beast(f, W, 11, 6.0, 6, (3.0, 1.6), (3.5, 3.0), (2.6, 2.1), tail=("long", 0xd8cfc0), tuft=0x3a2c28, ears=(1.0, 0x4a3a34), horns=("up", 0xe4d6b4), patch=0x4a3a36, snout=0xf0bcae, lr=1.5).done(),
        "camel": lambda f: beast(f, 0xd2a868, 10, 5.4, 10, (5.0, 7.4), (3.2, 2.5), (2.6, 1.8), tail=("long", 0xb88e52), ears=(1.0, 0xb88e52), hump=4.6, lr=1.5, hoof=0xa8844e).done(),
        "horse": lambda f: beast(f, 0xa86238, 10.4, 5.0, 9, (4.6, 5.6), (3.3, 2.5), (3.0, 1.9), tail=("hair", 0x4a2a1c), ears=(1.7, 0x8a4c2a), mane=0x4a2a1c, lr=1.35).done(),
        "goat": lambda f: beast(f, 0xe4dccc, 7.0, 4.2, 5, (2.4, 2.8), (2.6, 2.3), (1.8, 1.4), tail=("bob", 0xd0c6b2), ears=(0.9, 0xb0a48e), horns=("back", 0x8e7c60), lr=1.0).done(),
        "elk": lambda f: beast(f, 0x9a6c48, 11, 6.0, 8.5, (4.0, 5.6), (3.5, 2.8), (3.0, 1.9), tail=("bob", 0xe8d8bc), ears=(1.8, 0x6e4a30), horns=("antler", 0xe0c89c), mane=0x5e402a, legs=0x6a4a34, lr=1.4).done(),
        "chicken": lambda f: fowl(f, 0xfaf4ea, 0xdccfb8, tailc=0xe8dcc8, s=0.72),
        "eagle": lambda f: raptor(f, 0x7e5836, 0x6e4a2c, 0x4a3220, 0.86, 0xf4efe2),
        "harpy": lambda f: raptor(f, 0xc8987c, 0x9a68a0, 0x6a4478, 1.0, person=0xe8bc9c),
        "phoenix": phoenix,
        "penguin": penguin, "monkey": monkey, "crab": crab, "fish": fish, "frog": frog, "slime": slime, "turtle": turtle, "snail": snail, "lizard": lizard, "squirrel": squirrel,
        "skeleton": skeleton,
        "zombie": lambda f: standing(f, 0x92ae74, 0x64704a, 16, 4.0, 3.5, (0xe0, 0x50, 0x38), True, reach=4.5, hunch=0.8, legc=0x5a4c3e),
        "demon": lambda f: standing(f, 0xe04a34, 0xb82c22, 19, 5.0, 3.7, (255, 232, 96), True, tex="scale", ctex="scale", extra=demon_parts, arms=1.8, legs=2.0),
        "rime": lambda f: standing(f, 0xc4ecfa, 0x86c4e6, 21, 5.4, 4.0, (255, 255, 255), True, tex="rock", ctex="rock", extra=horns(0xe8faff, 6, 0.6), arms=2.0, legs=2.2, outline=(40, 70, 110)),
        "troll": lambda f: standing(f, 0x82a070, 0x7a5e44, 25, 7.0, 4.6, (255, 200, 80), True, tex="rock", hunch=2.4, arms=2.7, legs=2.9, legc=0x7a9468, extra=horns(0xf0e6c8, 2.4, 0.2)),
        "wraith": lambda f: hooded(f, 0x5e628e, 0xa8c4e8, 0xa0ecff),
        "forsaken": lambda f: hooded(f, 0x4a3650, 0xb0a4c0, 0xd868ff, s=1.45, rents=0xa050d8),
        "golem": golem, "titan": titan, "treant": treant, "dragon": dragon, "serpent": serpent, "sandworm": sandworm, "visitor": visitor, "caravan": caravan,
    }
    for name, fn in kinds.items():
        for f in range(2):
            c, foot = fn(f)
            sheet.add(f"creature_{name}{f}", c, foot)
