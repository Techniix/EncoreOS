#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draws the SDK samples' Finder icons (icon.png in each sample), so the
artwork is reproducible and plainly EncoreOS's own. Needs Pillow.

  python3 sdk/samples/make_icons.py
"""
import math
import os

from PIL import Image, ImageDraw, ImageFilter, ImageFont

S = 512          # drawn at 512, saved at 256 (supersampling for smooth edges)
HERE = os.path.dirname(os.path.abspath(__file__))


def font(size):
    for f in ("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
              "/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf"):
        if os.path.exists(f):
            return ImageFont.truetype(f, size)
    return ImageFont.load_default()


def save(img, name):
    path = os.path.join(HERE, name, "icon.png")
    img.resize((256, 256), Image.LANCZOS).save(path)
    print(path)


def chip(d, x, y, w, h, label):
    """An x86-64 processor: the badge every native sample carries."""
    pins = 7
    for i in range(pins):
        px = x + w * (i + 1) / (pins + 1)
        d.rectangle([px - 6, y - 16, px + 6, y], fill=(150, 150, 160))
        d.rectangle([px - 6, y + h, px + 6, y + h + 16], fill=(150, 150, 160))
    d.rounded_rectangle([x, y, x + w, y + h], radius=14, fill=(40, 44, 56), outline=(20, 20, 24), width=4)
    d.rounded_rectangle([x + 10, y + 10, x + w - 10, y + h - 10], radius=8, outline=(90, 96, 112), width=3)
    f = font(int(h * 0.32))
    tw = d.textlength(label, font=f)
    d.text((x + (w - tw) / 2, y + h * 0.32), label, font=f, fill=(235, 235, 240))


def platinum_window(d, box, title_h=56):
    x0, y0, x1, y1 = box
    d.rectangle(box, fill=(238, 238, 238), outline=(30, 30, 30), width=6)
    d.rectangle([x0, y0, x1, y0 + title_h], fill=(204, 204, 204), outline=(30, 30, 30), width=6)
    for i in range(6):
        yy = y0 + 14 + i * 6
        d.line([x0 + 70, yy, x1 - 20, yy], fill=(150, 150, 150), width=2)
    d.rectangle([x0 + 18, y0 + 14, x0 + 46, y0 + 42], fill=(220, 220, 220), outline=(40, 40, 40), width=3)


def hello():
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    platinum_window(d, (40, 40, 472, 340))
    f = font(92)
    d.text((88, 150), "Hello", font=f, fill=(40, 70, 160))
    chip(d, 176, 340, 220, 130, "x86-64")
    save(img, "hello")


def callbench():
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    cx, cy, r = 256, 286, 190
    d.rectangle([226, 46, 286, 96], fill=(120, 120, 130), outline=(30, 30, 30), width=5)
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(232, 232, 236), outline=(30, 30, 30), width=10)
    d.ellipse([cx - r + 26, cy - r + 26, cx + r - 26, cy + r - 26], fill=(250, 250, 250), outline=(120, 120, 130), width=4)
    for i in range(12):
        a = i * math.pi / 6
        d.line([cx + (r - 50) * math.sin(a), cy - (r - 50) * math.cos(a),
                cx + (r - 30) * math.sin(a), cy - (r - 30) * math.cos(a)], fill=(40, 40, 40), width=8)
    a = math.radians(50)
    d.line([cx, cy, cx + 120 * math.sin(a), cy - 120 * math.cos(a)], fill=(200, 40, 40), width=12)
    d.ellipse([cx - 16, cy - 16, cx + 16, cy + 16], fill=(30, 30, 30))
    chip(d, 300, 380, 180, 100, "x64")
    save(img, "callbench")


def fractals():
    n = 360
    pic = Image.new("RGB", (n, n))
    px = pic.load()
    cx, cy, scale = -0.6, 0.0, 2.8 / n
    for y in range(n):
        for x in range(n):
            cr, ci = cx + (x - n / 2) * scale, cy + (y - n / 2) * scale
            zr = zi = 0.0
            k = 0
            while k < 80 and zr * zr + zi * zi <= 16:
                zr, zi = zr * zr - zi * zi + cr, 2 * zr * zi + ci
                k += 1
            if k == 80:
                px[x, y] = (8, 8, 20)
            else:
                t = (k / 80.0) ** 0.5     # deep blue far out, gold at the edge
                px[x, y] = (int(255 * min(1, 9 * (1 - t) * t ** 3 * 2.2)),
                            int(255 * min(1, 15 * (1 - t) ** 2 * t ** 2 * 1.1)),
                            int(255 * min(1, 8.5 * (1 - t) ** 3 * t * 1.6 + 0.12)))
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([56, 56, 456, 456], radius=24, fill=(204, 204, 204), outline=(30, 30, 30), width=8)
    img.paste(pic.resize((360, 360), Image.LANCZOS), (76, 76))
    d.rectangle([76, 76, 436, 436], outline=(60, 60, 60), width=4)
    chip(d, 300, 380, 180, 100, "x64")
    save(img, "fractals")


def colormixer():
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    platinum_window(d, (36, 56, 476, 400))
    # three scroll bars, each tinted by its channel, and the mixed swatch
    for i, col in enumerate(((210, 40, 40), (40, 170, 60), (50, 80, 210))):
        y = 140 + i * 72
        d.rectangle([64, y, 300, y + 34], fill=(225, 225, 225), outline=(40, 40, 40), width=4)
        x = 64 + [150, 90, 200][i]
        d.rectangle([x, y + 3, x + 36, y + 31], fill=col, outline=(30, 30, 30), width=3)
    d.rectangle([328, 132, 452, 318], fill=(120, 90, 200), outline=(30, 30, 30), width=6)
    chip(d, 300, 380, 180, 100, "x64")
    save(img, "colormixer")


def wordcount():
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    # a page with a folded corner and lines of text
    d.polygon([(110, 40), (330, 40), (400, 110), (400, 440), (110, 440)], fill=(252, 252, 252),
              outline=(30, 30, 30), width=8)
    d.polygon([(330, 40), (330, 110), (400, 110)], fill=(210, 210, 210), outline=(30, 30, 30), width=6)
    for i in range(7):
        y = 150 + i * 36
        d.line([150, y, 360 - (i % 3) * 40, y], fill=(110, 110, 120), width=10)
    # the count
    d.rounded_rectangle([40, 250, 260, 360], radius=18, fill=(40, 70, 160), outline=(20, 20, 40), width=6)
    f = font(78)
    tw = d.textlength("123", font=f)
    d.text((150 - tw / 2, 262), "123", font=f, fill=(255, 255, 255))
    chip(d, 300, 380, 180, 100, "x64")
    save(img, "wordcount")


def life():
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([40, 40, 472, 400], radius=20, fill=(16, 32, 48), outline=(30, 30, 30), width=8)
    # a glider and a blinker on the grid
    cell = 40
    live = {(2, 1), (3, 2), (1, 3), (2, 3), (3, 3), (7, 2), (8, 2), (9, 2), (6, 6), (7, 6), (6, 7), (7, 7)}
    for gx in range(10):
        for gy in range(8):
            x, y = 56 + gx * cell, 60 + gy * cell
            if (gx, gy) in live:
                d.rectangle([x + 3, y + 3, x + cell - 3, y + cell - 3], fill=(255, 208, 64))
            else:
                d.rectangle([x + 3, y + 3, x + cell - 3, y + cell - 3], outline=(40, 64, 88), width=2)
    chip(d, 300, 380, 180, 100, "C++")
    save(img, "life")


def plasma():
    n = 320
    pic = Image.new("RGB", (n, n))
    px = pic.load()
    for y in range(n):
        for x in range(n):
            qx, qy = x / n * 6, y / n * 6
            v = (math.sin(qx + 1) + math.sin(qy * 1.3 + 2) + math.sin((qx + qy) * 0.7) +
                 math.sin(math.hypot(qx - 3, qy - 3) * 1.8))
            px[x, y] = tuple(int(255 * (0.5 + 0.5 * math.sin(v * math.pi + o))) for o in (0, 2.1, 4.2))
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    platinum_window(d, (36, 56, 476, 420))
    img.paste(pic.resize((404, 300)), (54, 112))
    d.rectangle([54, 112, 458, 412], outline=(40, 40, 40), width=4)
    chip(d, 300, 380, 180, 100, "GPU")
    save(img, "plasma")


if __name__ == "__main__":
    plasma()
    life()
    wordcount()
    colormixer()
    hello()
    callbench()
    fractals()
