#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draws Firmament's Finder icon (icon.png): a world seen from above, an
island under a ray of light. Needs Pillow; uses the SDK samples' helpers.

  python3 apps/firmament/make_icon.py
"""
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "sdk", "samples"))
from make_icons import S, Image, ImageDraw, chip  # noqa: E402


def main():
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    # the sea
    d.ellipse([40, 40, 472, 472], fill=(30, 70, 150), outline=(15, 25, 60), width=10)
    # an island, blocky like the game's pixels
    cell = 24
    for gy in range(18):
        for gx in range(18):
            x, y = 40 + gx * cell, 40 + gy * cell
            cx, cy = x + cell / 2 - 256, y + cell / 2 - 256
            r = math.hypot(cx, cy)
            wob = 120 + 40 * math.sin(math.atan2(cy, cx) * 3) + 20 * math.cos(math.atan2(cy, cx) * 5)
            if r < 205 and r < wob:
                col = (95, 174, 71) if r < wob - 24 else (230, 214, 144)
                if r < wob - 70:
                    col = (47, 122, 50)
                if r < 40:
                    col = (138, 129, 120)
                d.rectangle([x, y, x + cell - 1, y + cell - 1], fill=col)
    # houses of a village
    for hx, hy in ((210, 300), (250, 320), (230, 270)):
        d.polygon([(hx, hy), (hx + 14, hy - 14), (hx + 28, hy)], fill=(168, 64, 44))
        d.rectangle([hx + 4, hy, hx + 24, hy + 16], fill=(232, 220, 192))
    # the ray of light from above
    d.polygon([(330, 0), (400, 0), (300, 250), (270, 250)], fill=(255, 230, 120, 150))
    chip(d, 300, 380, 180, 100, "x64")
    img.resize((256, 256), Image.LANCZOS).save(os.path.join(HERE, "icon.png"))


if __name__ == "__main__":
    main()
