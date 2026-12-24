"""
Grace & Dread art: the letters of the title page, the gods' page and the other
pages (font.png), drawn small from DejaVu fonts, one cell a letter as wide
as its advance. DejaVu is free to embed (art/tools/DEJAVU-LICENSE.txt).

Copyright (c) 2026 Techniix
SPDX-License-Identifier: MIT
"""
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from pixel import Canvas

DIR = "/usr/share/fonts/truetype/dejavu"
FACES = (("DejaVuSansCondensed.ttf", 11), ("DejaVuSansCondensed-Bold.ttf", 11), ("DejaVuSerifCondensed-Bold.ttf", 17),
         ("DejaVuSerifCondensed-Bold.ttf", 38))


def draw(sheet):
    for n, (name, size) in enumerate(FACES):
        f = ImageFont.truetype(os.path.join(DIR, name), size)
        asc, desc = f.getmetrics()
        for ch in range(32, 127):
            adv = max(1, round(f.getlength(chr(ch))))
            im = Image.new("L", (adv + 2, asc + desc), 0)
            ImageDraw.Draw(im).text((0, 0), chr(ch), font=f, fill=255)
            c = Canvas(adv, asc + desc)
            c.a[:, :, :3] = 255
            c.a[:, :, 3] = np.asarray(im)[:, :adv]
            sheet.add(f"f{n}_{ch}", c, (0, asc), trim=False)
