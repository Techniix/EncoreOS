"""
The title's own art (title.png): the name, Grace in gold, Dread in the violet
of a storm, and between them an ampersand of light: the rift in the sky.

The letters are cut from letters.png, a mask set in Cinzel Decorative Black
(Natanael Gama, SIL Open Font License 1.1; a picture set in a font is not
under its licence; letters.py makes it). Everything else is worked out here: a bevel from how far
each point is from the edge, light from the upper left, a horizon across the
middle as on polished metal, and few enough colours that it stays pixel art.

Copyright (c) 2026 Techniix
SPDX-License-Identifier: MIT
"""
import os

import numpy as np
from PIL import Image
from pixel import Canvas

HERE = os.path.dirname(os.path.abspath(__file__))
GOLD = [(58, 26, 18), (104, 48, 24), (150, 78, 30), (196, 118, 42), (228, 160, 62), (248, 200, 96), (255, 230, 150), (255, 248, 214)]
STORM = [(16, 8, 34), (38, 20, 74), (66, 38, 118), (98, 62, 164), (134, 96, 204), (174, 142, 236), (212, 192, 252), (244, 238, 255)]
LIGHT = [(60, 40, 90), (128, 92, 150), (190, 150, 190), (226, 196, 214), (244, 224, 226), (252, 242, 236), (255, 252, 246), (255, 255, 255)]
BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16 - 0.47


def _far(inside, most):
    """how far each point lies from the edge, up to most"""
    d = np.full(inside.shape, float(most))
    pad = np.pad(~inside, most)
    h, w = inside.shape
    for dy in range(-most, most + 1):
        for dx in range(-most, most + 1):
            r = (dx * dx + dy * dy) ** 0.5
            if r <= most:
                out = pad[most + dy: most + dy + h, most + dx: most + dx + w]
                d[out] = np.minimum(d[out], r)
    return d


def letters(mask, tones):
    a = np.asarray(mask, float) / 255
    a = np.pad(a, ((4, 10), (6, 10)))
    inside = a > 0.5
    h, w = a.shape
    ys = np.nonzero(inside.any(1))[0]
    top, low = ys[0], ys[-1]
    d = _far(inside, 6)
    s = np.pad(np.minimum(d, 4.0), 1, mode="edge")
    # smoothed a little, so that the slopes of the bevel are even
    for _ in range(3):
        s[1:-1, 1:-1] = (s[1:-1, 1:-1] * 2 + s[:-2, 1:-1] + s[2:, 1:-1] + s[1:-1, :-2] + s[1:-1, 2:]) / 6
    gx, gy = (s[1:-1, 2:] - s[1:-1, :-2]) / 2, (s[2:, 1:-1] - s[:-2, 1:-1]) / 2
    light = (gx * 0.5 + gy * 0.85) * 1.25
    y = (np.arange(h)[:, None] - top) / (low - top)
    x = np.arange(w)[None, :]
    line = 0.56 + 0.025 * np.sin(x * 0.045) + 0.012 * np.sin(x * 0.13 + 1)            # far hills, reflected
    face = np.where(y < line, 0.98 - (y / line) * 0.42, 0.24 + (y - line) / (1 - line) * 0.46)
    v = np.clip(face + light, 0.02, 1.0) * (len(tones) - 1)
    v = v + np.tile(BAYER, (h // 4 + 1, w // 4 + 1))[:h, :w] * 0.75
    v = np.clip(np.round(v), 0, len(tones) - 1).astype(int)
    out = np.zeros((h, w, 4), np.uint8)
    pal = np.array(tones, np.uint8)
    # its thickness, down and to the right, then a dark edge round all of it
    solid = inside.copy()
    for k in range(1, 6):
        body = np.zeros_like(inside)
        body[k:, (k + 1) // 2:] = inside[:-k, : w - (k + 1) // 2]
        new = body & ~solid
        out[new] = (*tones[2 if k < 2 else 1 if k < 4 else 0], 255)
        solid |= body
    out[inside, :3] = pal[v][inside]
    out[inside, 3] = 255
    p = np.pad(solid, 1)
    rim = (p[:-2, 1:-1] | p[2:, 1:-1] | p[1:-1, :-2] | p[1:-1, 2:]) & ~solid
    out[rim] = (22, 10, 22, 255)
    return Image.fromarray(out)


def draw(sheet):
    im = None
    for part, tones in zip(Image.open(os.path.join(HERE, "letters.png")).split(), (GOLD, LIGHT, STORM)):
        one = letters(part, tones)
        im = one if im is None else Image.alpha_composite(im, one)
    c = Canvas(im.width, im.height)
    c.a[:] = np.asarray(im)
    sheet.add("title_name", c, (im.width // 2, 0))
