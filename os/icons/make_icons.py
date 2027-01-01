#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Draws the Finder icons of EncoreOS's own Mac programs (os/icons/*.png)
in a Mac OS 9 spirit: solid shapes, a dark outline, Platinum greys with a
little colour, readable at 32 and 16 pixels. All original artwork, drawn
here so it can be redrawn and changed. The image build adds them to the
programs with encoreos.addicon and icons.txt (owner remark 2026-12-20:
every program needs its own icon).

  python3 os/icons/make_icons.py
"""
import math
import os

from PIL import Image, ImageDraw, ImageFont

S = 512
HERE = os.path.dirname(os.path.abspath(__file__))
INK = (24, 24, 28)
GREY = (214, 214, 220)
DARK = (150, 150, 160)
BLUE = (60, 90, 200)
PURPLE = (110, 80, 190)
W = 14          # outline width at 512 px (about 1 px at 32)


def font(size):
    for f in ("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
              "/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf"):
        if os.path.exists(f):
            return ImageFont.truetype(f, size)
    return ImageFont.load_default()


def new():
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    return img, ImageDraw.Draw(img)


def save(img, name):
    img.resize((256, 256), Image.LANCZOS).save(os.path.join(HERE, name + ".png"))


def text(d, xy, s, size, fill=INK, anchor="mm"):
    d.text(xy, s, font=font(size), fill=fill, anchor=anchor)


def screen(d, box, fill=(70, 110, 210)):
    """A Platinum-era monitor."""
    x0, y0, x1, y1 = box
    d.rounded_rectangle(box, radius=30, fill=GREY, outline=INK, width=W)
    d.rectangle([x0 + 40, y0 + 36, x1 - 40, y1 - 70], fill=fill, outline=INK, width=W // 2)
    d.rectangle([(x0 + x1) / 2 - 70, y1, (x0 + x1) / 2 + 70, y1 + 40], fill=DARK, outline=INK, width=W // 2)
    d.rounded_rectangle([(x0 + x1) / 2 - 130, y1 + 36, (x0 + x1) / 2 + 130, y1 + 66], radius=10, fill=GREY,
                        outline=INK, width=W // 2)


def e_badge(d, cx, cy, r, fill=PURPLE):
    """EncoreOS's mark: a rounded square with an E."""
    d.rounded_rectangle([cx - r, cy - r, cx + r, cy + r], radius=r // 3, fill=fill, outline=INK, width=W)
    text(d, (cx, cy + 4), "E", int(r * 1.45), fill=(255, 255, 255))


def about():
    img, d = new()
    screen(d, (60, 60, 452, 380), fill=(235, 235, 240))
    e_badge(d, 256, 190, 90)
    save(img, "about-encoreos")


def pc_monitor():
    img, d = new()
    screen(d, (60, 60, 452, 380), fill=(20, 30, 40))
    for i, h in enumerate((90, 150, 70, 120)):
        d.rectangle([118 + i * 72, 300 - h, 160 + i * 72, 300], fill=(240, 190, 60))
    pts = [(110, 230), (160, 200), (200, 215), (240, 120), (285, 180), (330, 110), (370, 150), (400, 120)]
    d.line(pts, fill=(80, 230, 120), width=16, joint="curve")
    save(img, "pc-monitor")


def backstage():
    """A half-drawn curtain, and behind it the machine: a gear."""
    img, d = new()
    d.rectangle([50, 70, 462, 440], fill=(40, 42, 60), outline=INK, width=W)
    cx, cy = 318, 262
    for k in range(8):
        a = k * math.pi / 4
        x, y = cx + 92 * math.cos(a), cy + 92 * math.sin(a)
        d.ellipse([x - 26, y - 26, x + 26, y + 26], fill=(240, 190, 60))
    d.ellipse([cx - 92, cy - 92, cx + 92, cy + 92], fill=(240, 190, 60))
    d.ellipse([cx - 38, cy - 38, cx + 38, cy + 38], fill=(40, 42, 60))
    # the curtain, gathered to the left, and its rail
    d.polygon([(50, 90), (250, 90), (222, 200), (170, 300), (190, 440), (50, 440)], fill=(200, 50, 60), outline=INK)
    d.line([(250, 90), (222, 200), (170, 300), (190, 440)], fill=INK, width=W)
    for x in (100, 148):
        d.line([(x, 100), (x - 6, 300), (x + 4, 430)], fill=(140, 25, 40), width=14)
    d.rounded_rectangle([30, 50, 482, 96], radius=20, fill=GREY, outline=INK, width=12)
    save(img, "backstage")


def network_shares():
    img, d = new()
    d.polygon([(70, 150), (200, 150), (230, 120), (440, 120), (440, 390), (70, 390)], fill=(140, 150, 230), outline=INK)
    d.line([(70, 150), (200, 150), (230, 120), (440, 120), (440, 390), (70, 390), (70, 150)], fill=INK, width=W)
    d.rectangle([70, 180, 440, 390], fill=(170, 180, 245), outline=INK, width=W)
    # cable to a second computer
    d.line([(256, 390), (256, 450), (420, 450)], fill=INK, width=18)
    d.rounded_rectangle([380, 420, 470, 480], radius=10, fill=GREY, outline=INK, width=10)
    d.ellipse([226, 420, 286, 480], fill=(240, 190, 60), outline=INK, width=10)
    save(img, "network-shares")


def pc_network():
    """A PC's screen over an Ethernet plug."""
    img, d = new()
    screen(d, (110, 30, 402, 200), fill=(150, 170, 245))
    d.line([(256, 285), (256, 330)], fill=INK, width=22)
    # the plug, contacts at the top, its clip below
    d.polygon([(166, 320), (346, 320), (346, 440), (306, 440), (306, 475), (206, 475), (206, 440), (166, 440)],
              fill=(240, 190, 60))
    d.line([(166, 320), (346, 320), (346, 440), (306, 440), (306, 475), (206, 475), (206, 440), (166, 440), (166, 320)],
           fill=INK, width=W)
    for x in range(196, 330, 30):
        d.line([(x, 340), (x, 385)], fill=INK, width=12)
    save(img, "pc-network")


def software_library():
    img, d = new()
    colours = [(200, 70, 70), (70, 130, 200), (230, 180, 60), (90, 170, 100), (140, 90, 190)]
    x = 70
    for i, c in enumerate(colours):
        h = [300, 340, 280, 320, 300][i]
        d.rectangle([x, 440 - h, x + 66, 440], fill=c, outline=INK, width=W // 2 + 2)
        d.line([x + 10, 440 - h + 40, x + 56, 440 - h + 40], fill=(255, 255, 255), width=8)
        x += 74
    d.rectangle([50, 440, 462, 470], fill=DARK, outline=INK, width=W // 2)
    save(img, "software-library")


def update():
    img, d = new()
    d.rounded_rectangle([90, 150, 422, 450], radius=20, fill=(200, 170, 120), outline=INK, width=W)
    d.polygon([(90, 150), (150, 80), (362, 80), (422, 150)], fill=(225, 200, 150), outline=INK)
    d.line([(90, 150), (150, 80), (362, 80), (422, 150)], fill=INK, width=W)
    # circular arrow
    cx, cy, r = 256, 300, 95
    d.arc([cx - r, cy - r, cx + r, cy + r], 200, 520, fill=BLUE, width=34)
    a = math.radians(160)
    ax, ay = cx + r * math.cos(a), cy + r * math.sin(a)
    d.polygon([(ax - 48, ay - 6), (ax + 30, ay - 30), (ax + 10, ay + 52)], fill=BLUE)
    e_badge(d, 400, 410, 52)
    save(img, "encoreos-update")


def restore_points():
    """A disk with a clock that runs backwards."""
    img, d = new()
    d.rounded_rectangle([60, 210, 452, 420], radius=34, fill=GREY, outline=INK, width=W)
    d.line([(80, 254), (432, 254)], fill=(255, 255, 255), width=12)
    d.rectangle([96, 366, 300, 384], fill=DARK)
    d.ellipse([388, 356, 416, 384], fill=(80, 200, 110), outline=INK, width=6)
    cx, cy, r = 256, 190, 120
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(255, 255, 255), outline=INK, width=W)
    d.line([(cx, cy), (cx, cy - 74)], fill=INK, width=18)
    d.line([(cx, cy), (cx - 52, cy + 26)], fill=INK, width=18)
    d.arc([cx - r + 24, cy - r + 24, cx + r - 24, cy + r - 24], 185, 262, fill=BLUE, width=22)
    d.polygon([(cx - 124, cy - 16), (cx - 62, cy - 16), (cx - 93, cy + 26)], fill=BLUE)
    save(img, "restore-points")


def prompter():
    """A terminal: a dark screen with a prompt and a cursor."""
    img, d = new()
    screen(d, (50, 60, 462, 390), fill=(24, 30, 36))
    d.line([(120, 150), (178, 196), (120, 242)], fill=(90, 230, 130), width=26, joint="curve")
    d.rectangle([206, 226, 296, 250], fill=(240, 240, 240))
    save(img, "prompter")


def web_browser():
    img, d = new()
    cx, cy, r = 256, 256, 190
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(90, 150, 230), outline=INK, width=W)
    d.ellipse([cx - 80, cy - r, cx + 80, cy + r], outline=INK, width=8)
    d.line([(cx, cy - r), (cx, cy + r)], fill=INK, width=8)
    for dy in (-110, 0, 110):
        hw = math.sqrt(max(r * r - dy * dy, 0))
        d.line([(cx - hw, cy + dy), (cx + hw, cy + dy)], fill=INK, width=8)
    d.polygon([(150, 140), (230, 120), (250, 190), (190, 230), (130, 200)], fill=(90, 180, 100))
    d.polygon([(280, 260), (360, 240), (380, 330), (300, 380), (270, 320)], fill=(90, 180, 100))
    save(img, "web-browser")


def control_panel():
    img, d = new()
    d.rounded_rectangle([60, 80, 452, 432], radius=30, fill=GREY, outline=INK, width=W)
    for i, v in enumerate((0.3, 0.7, 0.5)):
        x = 140 + i * 110
        d.line([(x, 130), (x, 380)], fill=INK, width=12)
        y = 380 - v * 250
        d.rounded_rectangle([x - 34, y - 20, x + 34, y + 20], radius=8, fill=PURPLE, outline=INK, width=10)
    e_badge(d, 410, 410, 55)
    save(img, "encoreos-panel")


def game_controllers():
    img, d = new()
    d.rounded_rectangle([50, 170, 462, 360], radius=90, fill=GREY, outline=INK, width=W)
    d.ellipse([40, 250, 200, 430], fill=GREY, outline=INK, width=W)
    d.ellipse([312, 250, 472, 430], fill=GREY, outline=INK, width=W)
    d.rectangle([70, 200, 440, 330], fill=GREY)
    d.rounded_rectangle([50, 170, 462, 360], radius=90, outline=INK, width=W)
    # d-pad and buttons
    d.rectangle([110, 240, 190, 270], fill=INK)
    d.rectangle([135, 215, 165, 295], fill=INK)
    for (x, y, c) in ((360, 225, (90, 170, 100)), (400, 260, (200, 70, 70)), (320, 260, (70, 130, 200)),
                      (360, 295, (230, 180, 60))):
        d.ellipse([x - 22, y - 22, x + 22, y + 22], fill=c, outline=INK, width=8)
    save(img, "game-controllers")


def real_hardware():
    """A round serial plug, as on the back of a Mac, and its cable."""
    img, d = new()
    for w, c in ((74, INK), (46, GREY)):
        d.line([(256, 300), (256, 420), (150, 420), (150, 512)], fill=c, width=w, joint="curve")
    d.ellipse([76, 28, 436, 388], fill=GREY, outline=INK, width=W)
    d.ellipse([124, 76, 388, 340], fill=(84, 84, 96), outline=INK, width=W // 2)
    for x, y in ((196, 148), (256, 136), (316, 148), (182, 210), (330, 210), (214, 274), (298, 274)):
        d.ellipse([x - 17, y - 17, x + 17, y + 17], fill=(250, 210, 90), outline=INK, width=W // 2)
    d.rectangle([238, 190, 274, 232], fill=GREY, outline=INK, width=W // 2)
    save(img, "real-hardware")


def startup_system():
    img, d = new()
    d.rounded_rectangle([70, 150, 442, 380], radius=24, fill=GREY, outline=INK, width=W)
    d.rectangle([110, 300, 400, 330], fill=DARK, outline=INK, width=8)
    d.ellipse([360, 190, 400, 230], fill=(80, 200, 110), outline=INK, width=8)
    # power symbol
    cx, cy, r = 200, 235, 55
    d.arc([cx - r, cy - r, cx + r, cy + r], 300, 600, fill=BLUE, width=22)
    d.line([(cx, cy - r - 10), (cx, cy)], fill=BLUE, width=22)
    save(img, "startup-system")


def wifi():
    img, d = new()
    cx, cy = 256, 400
    for r in (300, 210, 120):
        d.arc([cx - r, cy - r, cx + r, cy + r], 225, 315, fill=INK, width=60)
        d.arc([cx - r + 14, cy - r + 14, cx + r - 14, cy + r - 14], 228, 312, fill=BLUE, width=32)
    d.ellipse([cx - 40, cy - 40, cx + 40, cy + 40], fill=BLUE, outline=INK, width=W)
    save(img, "wi-fi")


def linux_windows():
    img, d = new()
    d.rectangle([60, 70, 452, 400], fill=(240, 240, 240), outline=INK, width=W)
    d.rectangle([60, 70, 452, 130], fill=GREY, outline=INK, width=W)
    for i in range(4):
        d.line([(150, 88 + i * 10), (430, 88 + i * 10)], fill=DARK, width=3)
    # a penguin
    cx, cy = 256, 300
    d.ellipse([cx - 90, cy - 120, cx + 90, cy + 130], fill=INK)
    d.ellipse([cx - 60, cy - 50, cx + 60, cy + 120], fill=(250, 250, 250))
    d.ellipse([cx - 40, cy - 95, cx - 12, cy - 67], fill=(250, 250, 250))
    d.ellipse([cx + 12, cy - 95, cx + 40, cy - 67], fill=(250, 250, 250))
    d.polygon([(cx - 22, cy - 55), (cx + 22, cy - 55), (cx, cy - 30)], fill=(240, 180, 40))
    d.ellipse([cx - 90, cy + 110, cx - 20, cy + 145], fill=(240, 180, 40))
    d.ellipse([cx + 20, cy + 110, cx + 90, cy + 145], fill=(240, 180, 40))
    save(img, "linux-windows")


def document(name, symbol):
    """A document Linux Windows opens: a page with a folded corner and a
    symbol for its kind (host/encored/src/kinds.txt)."""
    img, d = new()
    d.polygon([(90, 30), (310, 30), (422, 142), (422, 482), (90, 482)], fill=(252, 252, 252))
    symbol(d)
    d.line([(90, 30), (310, 30), (422, 142), (422, 482), (90, 482), (90, 30)], fill=INK, width=W, joint="curve")
    d.polygon([(310, 30), (310, 142), (422, 142)], fill=GREY, outline=INK, width=W)
    save(img, "doc-" + name)


def doc_text(d):
    for i, x in enumerate((370, 340, 370, 360, 290)):
        d.rectangle([142, 190 + i * 52, x, 210 + i * 52], fill=BLUE if i == 0 else DARK)


def doc_table(d):
    d.rectangle([136, 190, 376, 238], fill=(90, 170, 90))
    for y in (190, 238, 292, 346, 400):
        d.line([(136, y), (376, y)], fill=INK, width=W // 2)
    for x in (136, 216, 296, 376):
        d.line([(x, 190), (x, 400)], fill=INK, width=W // 2)


def doc_slides(d):
    d.rectangle([130, 190, 382, 360], fill=(240, 160, 60), outline=INK, width=W)
    d.rectangle([166, 290, 206, 334], fill=(252, 252, 252))
    d.rectangle([236, 256, 276, 334], fill=(252, 252, 252))
    d.rectangle([306, 222, 346, 334], fill=(252, 252, 252))
    d.line([(256, 360), (200, 436)], fill=INK, width=W)
    d.line([(256, 360), (312, 436)], fill=INK, width=W)


def doc_picture(d):
    d.rectangle([130, 190, 382, 410], fill=(150, 200, 250), outline=INK, width=W)
    d.ellipse([310, 214, 354, 258], fill=(250, 210, 60))
    d.polygon([(137, 403), (220, 280), (280, 350), (316, 310), (375, 403)], fill=(70, 150, 80))


def doc_sound(d):
    d.line([(210, 396), (210, 220), (346, 190), (346, 366)], fill=PURPLE, width=26, joint="curve")
    d.ellipse([146, 360, 222, 424], fill=PURPLE)
    d.ellipse([282, 330, 358, 394], fill=PURPLE)


def doc_movie(d):
    d.rectangle([130, 190, 382, 410], fill=(60, 60, 70), outline=INK, width=W)
    for x in range(150, 370, 48):
        d.rectangle([x, 206, x + 24, 228], fill=(252, 252, 252))
        d.rectangle([x, 372, x + 24, 394], fill=(252, 252, 252))
    d.polygon([(222, 248), (222, 352), (312, 300)], fill=(252, 252, 252))


def doc_archive(d):
    for i in range(7):
        x = 226 if i % 2 else 256
        d.rectangle([x, 50 + i * 32, x + 30, 82 + i * 32], fill=DARK)
    d.rounded_rectangle([212, 280, 300, 400], radius=16, fill=(240, 180, 40), outline=INK, width=W)
    d.rectangle([242, 340, 270, 376], fill=INK)


def extension(name, symbol):
    """An extension: the classic puzzle-piece outline with a symbol."""
    img, d = new()
    d.rectangle([90, 140, 420, 420], fill=GREY, outline=INK, width=W)
    d.ellipse([200, 70, 310, 180], fill=GREY, outline=INK, width=W)
    d.rectangle([214, 140, 296, 170], fill=GREY)
    d.ellipse([370, 225, 480, 335], fill=GREY, outline=INK, width=W)
    d.rectangle([400, 239, 420, 321], fill=GREY)
    symbol(d)
    save(img, name)


def sym_disks(d):
    d.rounded_rectangle([150, 220, 360, 360], radius=16, fill=(150, 160, 230), outline=INK, width=10)
    d.rectangle([180, 320, 330, 340], fill=INK)
    d.ellipse([310, 240, 340, 270], fill=(80, 200, 110))


def sym_display(d):
    d.rectangle([150, 210, 360, 340], fill=(70, 110, 210), outline=INK, width=10)
    d.rectangle([220, 340, 290, 380], fill=DARK, outline=INK, width=8)


def sym_proxy(d):
    cx, cy, r = 255, 285, 85
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(90, 150, 230), outline=INK, width=10)
    d.line([(cx - r, cy), (cx + r, cy)], fill=INK, width=6)
    d.ellipse([cx - 35, cy - r, cx + 35, cy + r], outline=INK, width=6)


def sym_power(d):
    cx, cy, r = 255, 295, 70
    d.arc([cx - r, cy - r, cx + r, cy + r], 305, 595, fill=INK, width=34)
    d.arc([cx - r + 8, cy - r + 8, cx + r - 8, cy + r - 8], 308, 592, fill=BLUE, width=18)
    d.line([(cx, cy - r - 14), (cx, cy - 4)], fill=INK, width=34)
    d.line([(cx, cy - r - 8), (cx, cy - 10)], fill=BLUE, width=18)


def sym_wifi(d):
    cx, cy = 255, 365
    for r in (150, 95):
        d.arc([cx - r, cy - r, cx + r, cy + r], 225, 315, fill=INK, width=36)
        d.arc([cx - r + 8, cy - r + 8, cx + r - 8, cy + r - 8], 228, 312, fill=BLUE, width=20)
    d.ellipse([cx - 24, cy - 24, cx + 24, cy + 24], fill=BLUE, outline=INK, width=8)


def sym_battery(d):
    d.rectangle([165, 240, 335, 340], fill=(250, 250, 250), outline=INK, width=12)
    d.rectangle([335, 268, 355, 312], fill=INK)
    d.rectangle([180, 255, 285, 325], fill=(80, 200, 110))


def sym_brightness(d):
    import math
    cx, cy = 255, 290
    for k in range(8):
        a = k * math.pi / 4
        d.line([(cx + 62 * math.cos(a), cy + 62 * math.sin(a)),
                (cx + 98 * math.cos(a), cy + 98 * math.sin(a))], fill=INK, width=18)
    d.ellipse([cx - 45, cy - 45, cx + 45, cy + 45], fill=(255, 205, 60), outline=INK, width=12)


def sym_moon(d):
    d.ellipse([195, 225, 325, 355], fill=(255, 215, 90), outline=INK, width=12)
    d.ellipse([238, 205, 352, 319], fill=GREY, outline=INK, width=12)
    d.rectangle([330, 215, 360, 330], fill=GREY)


def sym_headphones(d):
    d.arc([175, 215, 335, 375], 180, 360, fill=INK, width=24)
    for x in (165, 305):
        d.rounded_rectangle([x, 290, x + 40, 365], radius=12, fill=BLUE, outline=INK, width=8)


def sym_radio_key(d):
    # a key cap with radio waves (as the control panel's icon, not the mark)
    d.rounded_rectangle([190, 320, 322, 378], radius=14, fill=(250, 250, 250), outline=INK, width=10)
    for r in (100, 58):
        d.arc([256 - r, 312 - r, 256 + r, 312 + r], 225, 315, fill=INK, width=26)
        d.arc([256 - r + 6, 312 - r + 6, 256 + r - 6, 312 + r - 6], 228, 312, fill=BLUE, width=13)


def bluetooth():
    # a keyboard with radio waves (our own drawing, not the Bluetooth mark)
    img, d = new()
    d.rounded_rectangle([60, 270, 452, 420], radius=20, fill=GREY, outline=INK, width=W)
    for row in range(2):
        for k in range(7):
            x, y = 92 + k * 48, 296 + row * 40
            d.rectangle([x, y, x + 34, y + 26], fill=(250, 250, 250), outline=DARK, width=5)
    d.rectangle([150, 378, 362, 398], fill=(250, 250, 250), outline=DARK, width=5)
    for r in (150, 95):
        d.arc([256 - r, 235 - r, 256 + r, 235 + r], 225, 315, fill=INK, width=36)
        d.arc([256 - r + 8, 235 - r + 8, 256 + r - 8, 235 + r - 8], 228, 312, fill=BLUE, width=20)
    d.ellipse([232, 196, 280, 244], fill=BLUE, outline=INK, width=8)
    save(img, "bluetooth")


def power_key():
    img, d = new()
    d.rounded_rectangle([96, 96, 416, 416], radius=60, fill=GREY, outline=INK, width=W)
    d.rounded_rectangle([130, 122, 382, 372], radius=44, fill=(245, 245, 245), outline=DARK, width=8)
    cx, cy, r = 256, 256, 72
    d.arc([cx - r, cy - r, cx + r, cy + r], 305, 595, fill=BLUE, width=28)
    d.line([(cx, cy - r - 14), (cx, cy)], fill=BLUE, width=28)
    save(img, "power-key")


def printer():
    """The desktop printer EncoreOS Disks makes (os/pcdisks/printer.c)."""
    img, d = new()
    d.polygon([(150, 230), (180, 60), (380, 60), (360, 230)], fill=(255, 255, 255), outline=INK, width=W)
    for i in range(4):
        d.line([(200 - i * 5, 100 + i * 30), (345 - i * 4, 100 + i * 30)], fill=DARK, width=10)
    d.rounded_rectangle([60, 210, 452, 390], radius=26, fill=GREY, outline=INK, width=W)
    d.line([(76, 250), (436, 250)], fill=(255, 255, 255), width=12)
    d.rectangle([120, 330, 392, 356], fill=INK)
    d.polygon([(130, 356), (382, 356), (412, 456), (100, 456)], fill=(255, 255, 255), outline=INK, width=W)
    d.ellipse([388, 272, 416, 300], fill=(80, 200, 110), outline=INK, width=6)
    save(img, "printer")


def drive(d, y=0):
    """A hard disk seen from the front and a little from above."""
    d.polygon([(96, 210 + y), (416, 210 + y), (476, 290 + y), (36, 290 + y)], fill=(236, 236, 240), outline=INK, width=W)
    d.rounded_rectangle([36, 284 + y, 476, 420 + y], radius=16, fill=GREY, outline=INK, width=W)
    d.line([(56, 304 + y), (456, 304 + y)], fill=(255, 255, 255), width=10)
    d.line([(60, 402 + y), (456, 402 + y)], fill=DARK, width=10)
    d.ellipse([410, 338 + y, 440, 368 + y], fill=(80, 200, 110), outline=INK, width=6)


def volume_pc():
    img, d = new()
    drive(d)
    d.rounded_rectangle([70, 322, 226, 390], radius=10, fill=BLUE, outline=INK, width=W // 2)
    text(d, (148, 357), "PC", 58, fill=(255, 255, 255))
    save(img, "volume-pc")


def volume_home():
    img, d = new()
    drive(d, 40)
    d.rectangle([176, 150, 336, 296], fill=(255, 250, 230), outline=INK, width=W)
    d.polygon([(256, 40), (376, 166), (136, 166)], fill=(214, 90, 70), outline=INK, width=W)
    d.rectangle([228, 206, 284, 296], fill=(120, 84, 60), outline=INK, width=W // 2)
    save(img, "volume-home")


def volume_usb():
    img, d = new()
    d.rectangle([330, 190, 470, 322], fill=(236, 236, 240), outline=INK, width=W)
    d.rectangle([384, 218, 420, 244], fill=INK)
    d.rectangle([384, 268, 420, 294], fill=INK)
    d.rounded_rectangle([42, 160, 340, 352], radius=40, fill=BLUE, outline=INK, width=W)
    d.line([(80, 192), (300, 192)], fill=(150, 170, 240), width=12)
    text(d, (180, 262), "PC", 92, fill=(255, 255, 255))
    save(img, "volume-usb")


def volume_net():
    img, d = new()
    drive(d, -90)
    d.rectangle([236, 326, 276, 420], fill=DARK, outline=INK, width=W // 2)
    d.rounded_rectangle([20, 410, 492, 450], radius=16, fill=(240, 190, 60), outline=INK, width=W)
    d.rounded_rectangle([196, 394, 316, 466], radius=14, fill=GREY, outline=INK, width=W)
    save(img, "volume-net")


# icns resources of EncoreOS Disks (os/pcdisks/pcdisks.c, Dress)
VOLUMES = {400: "volume-pc", 401: "volume-home", 402: "volume-usb", 403: "volume-net"}


def volumes_rez():
    """Their icons as 'icns' resources (os/pcdisks/volume-icons.r)."""
    import sys
    sys.path.insert(0, os.path.join(HERE, "../../tools"))
    from encoreos.icons.convert import convert
    out = ["/* Written by os/icons/make_icons.py from volume-*.png: icons of the PC's disks */"]
    for rid, name in VOLUMES.items():
        data = convert(Image.open(os.path.join(HERE, name + ".png")), classic=False).encode()
        out.append(f"data 'icns' ({rid}, \"{name}\", purgeable) {{")
        out += [f'    $"{data[i:i + 32].hex().upper()}"' for i in range(0, len(data), 32)]
        out.append("};")
    with open(os.path.join(HERE, "../pcdisks/volume-icons.r"), "w") as f:
        f.write("\n".join(out) + "\n")


def printer_rez():
    """Its icon as resources 300 (os/pcdisks/printer-icon.r)."""
    import sys
    sys.path.insert(0, os.path.join(HERE, "../../tools"))
    from encoreos.nativepack import icon_resources
    out = ["/* Written by os/icons/make_icons.py from printer.png: the desktop printer's icon */"]
    for t, _, _, data in icon_resources(os.path.join(HERE, "printer.png"), b"EnDk", b"appe", "x"):
        t = t if isinstance(t, str) else t.decode("mac_roman")
        if t in ("ICN#", "icl4", "icl8", "ics#", "ics4", "ics8"):
            out.append(f"data '{t}' (300) {{")
            out += [f'    $"{data[i:i + 32].hex().upper()}"' for i in range(0, len(data), 32)]
            out.append("};")
    with open(os.path.join(HERE, "../pcdisks/printer-icon.r"), "w") as f:
        f.write("\n".join(out) + "\n")


if __name__ == "__main__":
    printer()
    printer_rez()
    volume_pc()
    volume_home()
    volume_usb()
    volume_net()
    volumes_rez()
    about()
    pc_monitor()
    backstage()
    network_shares()
    pc_network()
    software_library()
    update()
    restore_points()
    prompter()
    web_browser()
    control_panel()
    game_controllers()
    real_hardware()
    startup_system()
    wifi()
    linux_windows()
    extension("encoreos-disks", sym_disks)
    extension("encoreos-display", sym_display)
    extension("encoreos-web-proxy", sym_proxy)
    extension("strip-power", sym_power)
    extension("strip-wi-fi", sym_wifi)
    extension("strip-battery", sym_battery)
    extension("strip-brightness", sym_brightness)
    power_key()
    extension("sleep", sym_moon)
    bluetooth()
    extension("strip-sound", sym_headphones)
    extension("strip-bluetooth", sym_radio_key)
    for name, symbol in (("text", doc_text), ("table", doc_table), ("slides", doc_slides), ("picture", doc_picture),
                         ("sound", doc_sound), ("movie", doc_movie), ("archive", doc_archive)):
        document(name, symbol)
