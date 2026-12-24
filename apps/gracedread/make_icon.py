#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draws Grace & Dread's Finder icons from the game's own art: icon.png (a
mountain and a castle under a sky of eight stars, in a ring of gold) and
icon-world.png (the same world on a page: the icon of a saved world).
Needs Pillow.

  python3 apps/gracedread/make_icon.py
"""
import math
import os

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
N = 128                                   # drawn at 128 art pixels, shown at twice that


def sprites():
    s = {}
    with open(os.path.join(HERE, "art", "sheets.txt"), encoding="utf-8") as f:
        for line in f:
            if line.startswith("#") or not line.strip():
                continue
            name, sheet, x, y, w, h = line.split()[:6]
            s[name] = (sheet, int(x), int(y), int(w), int(h))
    return s


def sprite(s, name, team=(200, 50, 45)):
    sheet, x, y, w, h = s[name]
    im = Image.open(os.path.join(HERE, "art", sheet + ".png")).convert("RGBA").crop((x, y, x + w, y + h))
    px = im.load()
    for j in range(h):
        for i in range(w):
            r, g, b, a = px[i, j]
            if a < 128:
                px[i, j] = (0, 0, 0, 0)
            elif r == 255 and b == 255:   # the kingdom's colour
                px[i, j] = tuple(min(255, c * g // 200) for c in team) + (255,)
            elif (r, g, b) == (2, 2, 2):  # a window
                px[i, j] = (255, 216, 112, 255)
            else:
                px[i, j] = (r, g, b, 255)
    return im


def scene(s, w, h):
    """the world: sky, sun, mountains, green land, a castle"""
    im = Image.new("RGBA", (w, h))
    px = im.load()
    top, low = (26, 34, 104), (238, 150, 120)
    for y in range(h):
        t = min(1.0, y / (h * 0.62))
        for x in range(w):
            px[x, y] = tuple(int(a + (b - a) * t ** 1.4) for a, b in zip(top, low)) + (255,)
    d = ImageDraw.Draw(im)
    for k in range(8):                    # one star for each god
        a = math.pi * (0.13 + 0.74 * k / 7)
        x, y = w / 2 - math.cos(a) * w * 0.36, h * 0.36 - math.sin(a) * h * 0.25
        d.rectangle([x - 1, y - 1, x + 1, y + 1], fill=(255, 250, 220, 255))
        d.point([(x - 2, y), (x + 2, y), (x, y - 2), (x, y + 2)], fill=(200, 210, 255, 255))
    for name, x, y, z in (("range1", 0.16, 0.75, 0.52), ("range2", 0.86, 0.75, 0.48), ("range0", 0.52, 0.72, 0.6)):
        m = sprite(s, name)
        m = m.resize((int(m.width * z), int(m.height * z)), Image.LANCZOS)
        layer = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        layer.paste(m, (int(w * x - m.width / 2), int(h * y - m.height)))
        im.alpha_composite(layer)
    d.ellipse([-w * 0.3, h * 0.62, w * 1.3, h * 1.7], fill=(106, 172, 62, 255), outline=(52, 104, 44, 255), width=2)
    for name, x, y, z in (("tree_boreal0", 0.17, 0.83, 1), ("tree_boreal1", 0.83, 0.82, 1), ("keep_folk_0", 0.5, 0.90, 1)):
        m = sprite(s, name)
        im.alpha_composite(m, (int(w * x - m.width / 2), int(h * y - m.height)))
    return im


def main():
    s = sprites()
    big = scene(s, N, N)
    mask = Image.new("L", (N * 4, N * 4), 0)
    ImageDraw.Draw(mask).ellipse([18, 18, N * 4 - 19, N * 4 - 19], fill=255)
    mask = mask.resize((N, N), Image.LANCZOS)
    out = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    out.paste(big, (0, 0), mask)
    ring = Image.new("RGBA", (N * 4, N * 4), (0, 0, 0, 0))
    d = ImageDraw.Draw(ring)
    d.ellipse([6, 6, N * 4 - 7, N * 4 - 7], outline=(58, 30, 14, 255), width=32)
    d.ellipse([12, 12, N * 4 - 13, N * 4 - 13], outline=(222, 160, 58, 255), width=20)
    d.arc([12, 12, N * 4 - 13, N * 4 - 13], 180, 290, fill=(255, 226, 138, 255), width=10)
    d.arc([14, 14, N * 4 - 15, N * 4 - 15], 10, 110, fill=(150, 88, 28, 255), width=10)
    out.alpha_composite(ring.resize((N, N), Image.LANCZOS))
    out.resize((256, 256), Image.NEAREST).save(os.path.join(HERE, "icon.png"))

    page = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    d = ImageDraw.Draw(page)
    x0, y0, x1, y1, f = 18, 2, 109, 125, 24
    d.polygon([(x0, y0), (x1 - f, y0), (x1, y0 + f), (x1, y1), (x0, y1)], fill=(252, 248, 236, 255), outline=(20, 16, 12, 255))
    d.line([(x0, y0), (x1 - f, y0), (x1, y0 + f), (x1, y1), (x0, y1), (x0, y0)], fill=(20, 16, 12, 255), width=3)
    d.polygon([(x1 - f, y0), (x1 - f, y0 + f), (x1, y0 + f)], fill=(214, 204, 182, 255), outline=(20, 16, 12, 255))
    small = out.crop((0, 0, N, N)).resize((78, 78), Image.LANCZOS)
    page.alpha_composite(small, (25, 36))
    page.resize((256, 256), Image.NEAREST).save(os.path.join(HERE, "icon-world.png"))


if __name__ == "__main__":
    main()
