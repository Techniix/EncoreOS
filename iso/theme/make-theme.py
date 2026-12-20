#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""EncoreOS boot loader theme for GRUB, in the Mac OS 9 Platinum style.

    iso/theme/make-theme.py OUT_DIR

Everything is drawn here from the Platinum look as published in Apple's
Mac OS 8/9 Human Interface Guidelines (colours, pinstriped title bar,
bevels, list highlight); no Apple artwork or font is used. The window is
a "Startup Disk" chooser: a list of disks with classic drive icons, the
EncoreOS counterpart of the Option-key Startup Manager.

Writes theme.txt, background.png (desktop + window frame), the list's
9-slice pieces, the selection highlight, icons/<class>.png and the fonts
(converted from Fira Sans, SIL OFL, with grub-mkfont) into OUT_DIR.
"""

import os
import subprocess
import sys

from PIL import Image, ImageDraw, ImageFont

W, H = 1024, 768
DESKTOP = (0x66, 0x66, 0x99)          # Mac OS 9's solid default desktop colour
PLAT = (0xDD, 0xDD, 0xDD)             # Platinum window body
PLAT_LIGHT = (0xFF, 0xFF, 0xFF)
PLAT_DARK = (0x88, 0x88, 0x88)
PLAT_MID = (0xBB, 0xBB, 0xBB)
HILITE = (0xCC, 0xCC, 0xFF)           # Platinum list highlight (lavender)
BLACK = (0, 0, 0)

# window and list placement, in percent of the screen (GRUB scales the
# background to the screen, so the theme uses the same percentages)
WIN = (25, 22, 50, 52)                # left, top, width, height
LIST = (28, 33, 44, 30)

HERE = os.path.dirname(os.path.abspath(__file__))
FONT_TTF = os.path.join(HERE, "fonts", "FiraSans-Bold.ttf")
FONT_TTF_REG = os.path.join(HERE, "fonts", "FiraSans-Regular.ttf")


def px(box):
    l, t, w, h = box
    return (W * l // 100, H * t // 100, W * (l + w) // 100, H * (t + h) // 100)


def bevel(d, x0, y0, x1, y1, raised=True):
    a, b = (PLAT_LIGHT, PLAT_DARK) if raised else (PLAT_DARK, PLAT_LIGHT)
    d.line((x0, y0, x1, y0), fill=a)
    d.line((x0, y0, x0, y1), fill=a)
    d.line((x1, y0, x1, y1), fill=b)
    d.line((x0, y1, x1, y1), fill=b)


def background(out, font):
    im = Image.new("RGB", (W, H), DESKTOP)
    d = ImageDraw.Draw(im)
    x0, y0, x1, y1 = px(WIN)
    # drop shadow, frame, body
    d.rectangle((x0 + 3, y0 + 3, x1 + 3, y1 + 3), fill=(0x33, 0x33, 0x55))
    d.rectangle((x0, y0, x1, y1), fill=PLAT, outline=BLACK)
    bevel(d, x0 + 1, y0 + 1, x1 - 1, y1 - 1)
    # title bar with Platinum pinstripes, title centred in a clear band
    tb = 22
    for y in range(y0 + 4, y0 + tb - 2, 2):
        d.line((x0 + 6, y, x1 - 6, y), fill=PLAT_MID)
        d.line((x0 + 6, y + 1, x1 - 6, y + 1), fill=PLAT_LIGHT)
    title = "Startup Disk"
    tw = d.textlength(title, font=font)
    cx = (x0 + x1) // 2
    d.rectangle((cx - tw / 2 - 8, y0 + 3, cx + tw / 2 + 8, y0 + tb - 2), fill=PLAT)
    d.text((cx - tw / 2, y0 + 3), title, font=font, fill=BLACK)
    # close box (left) and collapse box (right), bevelled squares
    for bx in (x0 + 8, x1 - 20):
        d.rectangle((bx, y0 + 5, bx + 11, y0 + 16), fill=PLAT, outline=BLACK)
        bevel(d, bx + 1, y0 + 6, bx + 10, y0 + 15)
    d.line((x0 + 2, y0 + tb, x1 - 2, y0 + tb), fill=PLAT_DARK)
    # prompt above the list
    small = ImageFont.truetype(FONT_TTF_REG, 13)
    lx0, ly0, lx1, ly1 = px(LIST)
    d.text((lx0, ly0 - 22), "Select the disk you want to start up from:", font=small, fill=BLACK)
    # sunken frame around the list
    bevel(d, lx0 - 2, ly0 - 2, lx1 + 1, ly1 + 1, raised=False)
    # hint under the list
    hint = "Use \u2191 and \u2193 to choose, then press Return."
    d.text((lx0, ly1 + 10), hint, font=small, fill=(0x44, 0x44, 0x44))
    # push buttons, bottom right: Restart and the default Start Up (with
    # the Platinum default-button ring). They show the keys: Return
    # starts up, Ctrl-Alt-Del restarts.
    def button(bx1, by0, label, default=False):
        bw, bh = d.textlength(label, font=small) + 30, 22
        bx0 = bx1 - bw
        if default:
            d.rounded_rectangle((bx0 - 4, by0 - 4, bx1 + 4, by0 + bh + 4), 6, outline=BLACK, width=3)
        d.rounded_rectangle((bx0, by0, bx1, by0 + bh), 4, fill=PLAT, outline=BLACK)
        bevel(d, bx0 + 2, by0 + 2, bx1 - 2, by0 + bh - 2)
        d.text((bx0 + 15, by0 + 3), label, font=small, fill=BLACK)
        return bx0
    by = y1 - 40
    left = button(lx1, by, "Start Up", default=True)
    button(left - 16, by, "Restart")
    im.save(os.path.join(out, "background.png"))
    # the same picture as raw pixels for the Linux-side chooser
    # (chooser/chooser.c): B, G, R, A bytes per pixel
    with open(os.path.join(out, "chooser.bgra"), "wb") as f:
        f.write(im.convert("RGBA").tobytes("raw", "BGRA"))


def list_pieces(out):
    # the list box: white with a 1-pixel black border, as 9-slice pieces
    for name, size in (("nw", (1, 1)), ("n", (1, 1)), ("ne", (1, 1)), ("w", (1, 1)),
                       ("c", (1, 1)), ("e", (1, 1)), ("sw", (1, 1)), ("s", (1, 1)),
                       ("se", (1, 1))):
        colour = (255, 255, 255) if name == "c" else BLACK
        Image.new("RGB", size, colour).save(os.path.join(out, f"list_{name}.png"))
    # selected row: lavender, no border
    for name in ("nw", "n", "ne", "w", "c", "e", "sw", "s", "se"):
        Image.new("RGB", (1, 1), HILITE).save(os.path.join(out, f"select_{name}.png"))


def chip_icon(path, size=32):
    """The PC's firmware settings: a chip with legs, our own drawing."""
    s = size * 4
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    for k in range(5):
        y = s * (.26 + k * .12)
        d.rectangle((s * .12, y, s * .26, y + s * .05), fill=(0x88, 0x88, 0x88), outline=BLACK)
        d.rectangle((s * .74, y, s * .88, y + s * .05), fill=(0x88, 0x88, 0x88), outline=BLACK)
    d.rectangle((s * .24, s * .18, s * .76, s * .86), fill=(0x44, 0x44, 0x55), outline=BLACK, width=4)
    d.ellipse((s * .30, s * .24, s * .38, s * .32), fill=(0x99, 0x99, 0xAA))
    small = im.resize((size, size), Image.LANCZOS)
    small.save(path)
    with open(path[:-4] + ".bgra", "wb") as f:
        f.write(small.tobytes("raw", "BGRA"))


def drive_icon(path, size=32, cd=False, badge=None):
    """An original classic-style drive icon: a bevelled grey case seen
    slightly from above, with a status light; or a disc for CDs."""
    s = size * 4
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    if cd:
        d.ellipse((s * .08, s * .08, s * .92, s * .92), fill=(0xE8, 0xE8, 0xF0), outline=BLACK, width=4)
        d.ellipse((s * .2, s * .2, s * .8, s * .8), outline=(0xAA, 0xAA, 0xCC), width=6)
        d.ellipse((s * .42, s * .42, s * .58, s * .58), fill=(0xFF, 0xFF, 0xFF), outline=BLACK, width=4)
    else:
        top = [(s * .10, s * .40), (s * .30, s * .22), (s * .92, s * .22), (s * .72, s * .40)]
        d.polygon(top, fill=(0xEE, 0xEE, 0xEE), outline=BLACK)
        d.rectangle((s * .10, s * .40, s * .72, s * .72), fill=(0xCC, 0xCC, 0xCC), outline=BLACK, width=4)
        d.polygon([(s * .72, s * .40), (s * .92, s * .22), (s * .92, s * .54), (s * .72, s * .72)],
                  fill=(0x99, 0x99, 0x99), outline=BLACK)
        d.rectangle((s * .16, s * .58, s * .24, s * .64), fill=(0x22, 0xAA, 0x22))
        for k in range(4):
            x = s * (.34 + k * .08)
            d.line((x, s * .5, x, s * .66), fill=(0x88, 0x88, 0x88), width=4)
        if badge:
            # EncoreOS's own disk: a round badge in EncoreOS's colour with
            # a smile, standing for "this one starts the Mac"
            d.ellipse((s * .52, s * .02, s * .98, s * .48), fill=badge, outline=BLACK, width=4)
            d.arc((s * .62, s * .14, s * .88, s * .38), 20, 160, fill=(0xFF, 0xFF, 0xFF), width=6)
            d.ellipse((s * .65, s * .14, s * .70, s * .20), fill=(0xFF, 0xFF, 0xFF))
            d.ellipse((s * .80, s * .14, s * .85, s * .20), fill=(0xFF, 0xFF, 0xFF))
    small = im.resize((size, size), Image.LANCZOS)
    small.save(path)
    with open(path[:-4] + ".bgra", "wb") as f:
        f.write(small.tobytes("raw", "BGRA"))


def theme_txt(out):
    l, t, w, h = LIST
    text = f"""# EncoreOS boot loader theme (generated by iso/theme/make-theme.py)
title-text: ""
desktop-image: "background.png"
desktop-image-scale-method: "stretch"
desktop-color: "#666699"
terminal-font: "EncoreOS Regular 13"

+ boot_menu {{
    left = {l}%
    top = {t}%
    width = {w}%
    height = {h}%
    menu_pixmap_style = "list_*.png"
    selected_item_pixmap_style = "select_*.png"
    item_font = "EncoreOS Bold 14"
    selected_item_font = "EncoreOS Bold 14"
    item_color = "#000000"
    selected_item_color = "#000000"
    icon_width = 32
    icon_height = 32
    item_icon_space = 10
    item_height = 38
    item_padding = 4
    item_spacing = 2
    scrollbar = false
}}
"""
    with open(os.path.join(out, "theme.txt"), "w") as f:
        f.write(text)


def fonts(out):
    for ttf, name in ((FONT_TTF, "Bold"), (FONT_TTF_REG, "Regular")):
        for size in (13, 14):
            subprocess.run(["grub-mkfont", "-n", "EncoreOS", "-s", str(size),
                            "-o", os.path.join(out, f"encoreos-{name.lower()}-{size}.pf2"),
                            ttf], check=True)


def main():
    out = sys.argv[1]
    os.makedirs(os.path.join(out, "icons"), exist_ok=True)
    font = ImageFont.truetype(FONT_TTF, 14)
    background(out, font)
    list_pieces(out)
    drive_icon(os.path.join(out, "icons", "encoreos.png"), badge=(0x66, 0x66, 0xCC))
    # other systems are disks, named the way the person knows them, as the
    # Mac's Startup Disk shows every system as a disk (no brand logos)
    for cls in ("harddisk", "windows", "linux"):
        drive_icon(os.path.join(out, "icons", f"{cls}.png"))
    chip_icon(os.path.join(out, "icons", "firmware.png"))
    drive_icon(os.path.join(out, "icons", "cd.png"), cd=True)
    theme_txt(out)
    fonts(out)


if __name__ == "__main__":
    main()
