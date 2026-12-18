# SPDX-License-Identifier: GPL-2.0-or-later
"""EncoreOS's own generic classic icons (linux-integration-extras.md,
section 1, step 3): used for a Linux app that ships no usable icon, and
as the stand-in while an app's icon is being converted, so an app's
original icon is never shown.

All drawing is original, in the spirit of classic Mac icons (top-left
light, crisp outline, flat colours), not copies of Apple's: the generic
application is a small Platinum window with a gear, the generic document
a page with a folded corner and text lines, the folder a classic tab
folder in EncoreOS lavender. Each is drawn large and passed through the
same converter as app icons, so every size and depth is produced.
"""

from __future__ import annotations

import math

from PIL import Image, ImageDraw

from .convert import IconFamily, convert

S = 256
OUTLINE = (0, 0, 0, 255)


def _application() -> Image.Image:
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    # a Platinum window
    d.rectangle((24, 40, 232, 216), fill=(0xDD, 0xDD, 0xDD, 255), outline=OUTLINE, width=8)
    d.rectangle((28, 44, 228, 76), fill=(0xBB, 0xBB, 0xBB, 255))
    for y in range(50, 72, 8):
        d.line((36, y, 220, y), fill=(0xFF, 0xFF, 0xFF, 255), width=3)
    d.line((24, 78, 232, 78), fill=OUTLINE, width=6)
    # a gear: what an application does
    cx, cy, r = 128, 148, 46
    for k in range(8):
        a = k * math.pi / 4
        x, y = cx + math.cos(a) * (r + 6), cy + math.sin(a) * (r + 6)
        d.rectangle((x - 13, y - 13, x + 13, y + 13), fill=(0x66, 0x66, 0x99, 255), outline=OUTLINE, width=5)
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(0x88, 0x88, 0xCC, 255), outline=OUTLINE, width=7)
    d.ellipse((cx - 16, cy - 16, cx + 16, cy + 16), fill=(0xDD, 0xDD, 0xDD, 255), outline=OUTLINE, width=6)
    return im


def _document() -> Image.Image:
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    fold = 56
    page = [(56, 16), (200 - fold, 16), (200, 16 + fold), (200, 240), (56, 240)]
    d.polygon(page, fill=(0xFF, 0xFF, 0xFF, 255), outline=OUTLINE, width=8)
    d.polygon([(200 - fold, 16), (200 - fold, 16 + fold), (200, 16 + fold)],
              fill=(0xCC, 0xCC, 0xFF, 255), outline=OUTLINE, width=7)
    for k, y in enumerate(range(100, 220, 22)):
        d.line((80, y, 176 - (k % 3) * 18, y), fill=(0x88, 0x88, 0x88, 255), width=7)
    return im


def _folder() -> Image.Image:
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.polygon([(16, 70), (24, 50), (100, 50), (112, 70)], fill=(0xAA, 0xAA, 0xEE, 255),
              outline=OUTLINE, width=7)
    d.rectangle((16, 70, 240, 208), fill=(0xBB, 0xBB, 0xFF, 255), outline=OUTLINE, width=8)
    d.line((22, 80, 234, 80), fill=(0xEE, 0xEE, 0xFF, 255), width=6)
    return im


GENERIC = {"application": _application, "document": _document, "folder": _folder}


def generic(kind: str) -> IconFamily:
    return convert(GENERIC[kind]())
