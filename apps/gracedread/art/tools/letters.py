"""
The mask of the name on the title screen (letters.png), set in Cinzel
Decorative Black (Natanael Gama, SIL Open Font License 1.1, from Google
Fonts). Red: "GRACE", green: "&", blue: "DREAD". Needed only to change it:

  python3 letters.py CinzelDecorative-Black.ttf

Copyright (c) 2026 Techniix
SPDX-License-Identifier: MIT
"""
import os
import sys

from PIL import Image, ImageDraw, ImageFont

PARTS = [("GRACE", 60, 0), ("&", 82, 8), ("DREAD", 60, -12)]      # what, how large, how far from the last
FOOT, HEIGHT = 74, 96

x, masks = 4, []
for k, (text, size, gap) in enumerate(PARTS):
    font = ImageFont.truetype(sys.argv[1], size)
    x += gap
    m = Image.new("L", (900, HEIGHT))
    ImageDraw.Draw(m).text((x, FOOT + (6 if text == "&" else 0)), text, 255, font, anchor="ls")
    masks.append(m)
    x = m.getbbox()[2]
im = Image.merge("RGB", masks)
box = im.getbbox()
im = im.crop((0, box[1], x + 4, box[3]))
im.save(os.path.join(os.path.dirname(os.path.abspath(__file__)), "letters.png"), optimize=True)
g = im.split()[1].getbbox()
print(im.size, "the & at", (g[0] + g[2]) / 2 - im.width / 2, "from the middle")
