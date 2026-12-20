"""
Firmament art: people (people.png), facing right (the game flips them).

Each of the four peoples is drawn in every outfit, in three frames
(standing, and two steps of a walk). Colours the game fills in for each
person:
  SKIN(v)   R=5, B=5   skin of the person, at brightness v
  HAIR(v)   R=4, B=4   hair (grey with age)
  METAL(v)  R=3, B=3   the material of a weapon or armour
  TEAM(v)              the kingdom's colour (tabards, sashes, capes)

Sprites are named person_<people>_<outfit><frame>, for example
person_folk_farmer0; children are person_<people>_child<frame>.

Copyright (c) 2026 Techniix
SPDX-License-Identifier: MIT
"""
from pixel import Canvas, ramp, shade, TEAM

OUT = (44, 30, 26)


def SKIN(v=200):
    return (5, v, 5)


def HAIR(v=200):
    return (4, v, 4)


def METAL(v=200):
    return (3, v, 3)


PEOPLES = ["folk", "sylvan", "stout", "grim"]

# what each outfit wears: tunic colour (None: the kingdom's), trousers,
# a hat, a held thing, extras
OUTFITS = {
    "plain": dict(tunic=None, legs=0x5a4632),
    "farmer": dict(tunic=0x8a7a4a, legs=0x5a4a32, hat="straw", tool="hoe"),
    "woodcutter": dict(tunic=0xa04030, legs=0x4a4038, tool="axe", check=True),
    "miner": dict(tunic=0x6a5a4a, legs=0x4a3a2a, hat="lamp", tool="pick"),
    "builder": dict(tunic=0xb08a50, legs=0x5a4632, tool="hammer"),
    "smith": dict(tunic=0x5a5a62, legs=0x3a3430, apron=True, tool="hammer"),
    "priest": dict(tunic=0xe8e0d0, legs=None, robe=True, stole=True, tool="staff"),
    "scholar": dict(tunic=0x3a4a8a, legs=None, robe=True, tool="book"),
    "trader": dict(tunic=0x8a5a8a, legs=0x4a3a2a, pack=True),
    "fisher": dict(tunic=0x4a7a9a, legs=0x4a4038, hat="cap", tool="rod"),
    "hunter": dict(tunic=0x4a6a32, legs=0x4a3a2a, hat="hood", tool="bow"),
    "outlaw": dict(tunic=0x5a4632, legs=0x3a2e22, hat="mask", tool="club"),
    "prophet": dict(tunic=0xf4eee0, legs=None, robe=True, stole=True, tool="staff", halo=True),
    "ruler": dict(tunic=None, legs=0x4a3a5a, hat="crown", cape=True, tool="sword"),
}
WEAPONS = ["spear", "sword", "axe", "bow", "club", "hammer"]
for wpn in WEAPONS:
    OUTFITS["soldier_" + wpn] = dict(tunic=None, legs=0x4a4038, tool=wpn, shield=wpn not in ("bow", "spear"))
    OUTFITS["guard_" + wpn] = dict(tunic=None, legs=0x4a4038, tool=wpn, armour=True, hat="helm",
                                   shield=wpn not in ("bow", "spear"))
OUTFITS["captain"] = dict(tunic=None, legs=0x4a4038, tool="sword", armour=True, hat="plume", shield=True, cape=True)


def held(c, tool, hx, hy):
    """the thing in the right hand, held at (hx, hy)"""
    wood = ramp(0x7a5232, 3)
    if tool == "spear":
        c.vline(hx + 1, hy - 12, hy + 3, wood[1])
        c.put(hx + 1, hy - 14, METAL(240))
        c.put(hx + 1, hy - 13, METAL(200))
        c.put(hx, hy - 12, METAL(150))
        c.put(hx + 2, hy - 12, METAL(150))
    elif tool == "sword":
        c.vline(hx + 1, hy - 9, hy - 2, METAL(230))
        c.vline(hx + 2, hy - 8, hy - 2, METAL(160))
        c.put(hx + 1, hy - 10, METAL(255))
        c.hline(hx, hx + 3, hy - 1, (110, 80, 40))
        c.put(hx + 1, hy, (80, 56, 30))
    elif tool == "axe":
        c.vline(hx + 1, hy - 8, hy + 1, wood[1])
        for y in range(hy - 8, hy - 4):
            c.put(hx + 2, y, METAL(220))
            c.put(hx + 3, y, METAL(170 if y > hy - 8 and y < hy - 5 else 130))
    elif tool == "hammer":
        c.vline(hx + 1, hy - 6, hy + 1, wood[1])
        c.hline(hx, hx + 3, hy - 7, METAL(200))
        c.hline(hx, hx + 3, hy - 6, METAL(150))
    elif tool == "club":
        c.vline(hx + 1, hy - 5, hy + 1, wood[1])
        c.rect(hx, hy - 8, hx + 2, hy - 6, wood[2])
        c.put(hx + 2, hy - 6, wood[0])
    elif tool == "bow":
        for y in range(-8, 4):
            d = 3 - abs(y + 2) * 3 // 6
            c.put(hx + 1 + max(0, d), hy + y, wood[2] if y < -2 else wood[1])
            if -8 < y < 3:
                c.put(hx + 1, hy + y, (220, 214, 196))
    elif tool == "staff":
        c.vline(hx + 1, hy - 12, hy + 6, wood[1])
        c.put(hx + 1, hy - 13, (1, 255, 1), 254)
        c.put(hx, hy - 13, (1, 170, 1), 254)
        c.put(hx + 2, hy - 13, (1, 170, 1), 254)
        c.put(hx + 1, hy - 14, (1, 170, 1), 254)
    elif tool == "hoe":
        c.vline(hx + 1, hy - 10, hy + 3, wood[1])
        c.hline(hx - 1, hx + 1, hy - 11, METAL(160))
    elif tool == "pick":
        c.vline(hx + 1, hy - 7, hy + 1, wood[1])
        for i, (dx, dy) in enumerate([(-2, -7), (-1, -8), (0, -8), (1, -8), (2, -8), (3, -8), (4, -7)]):
            c.put(hx + dx, hy + dy, METAL(200 if i < 4 else 150))
    elif tool == "rod":
        for i in range(10):
            c.put(hx + 1 + i // 2, hy - i, (140, 110, 60))
        c.vline(hx + 6, hy - 9, hy - 6, (220, 220, 220))
    elif tool == "book":
        c.rect(hx - 1, hy - 2, hx + 1, hy, (52, 64, 150))
        c.put(hx, hy - 2, (232, 224, 200))


def person(people, outfit, frame, child=False):
    o = OUTFITS[outfit]
    stout, grim, sylvan = people == "stout", people == "grim", people == "sylvan"
    W, H = 22, 30
    c = Canvas(W, H)
    fx, fy = 10, H - 3
    if child:
        legs, torso, head = 3, 4, 5
    else:
        legs, torso, head = (3 if stout else 4), 5, 6
    tw = 2 if not stout else 3          # half the torso, less one
    if sylvan and not child:
        legs += 1
    walk = frame                         # 0 stand, 1 and 2 steps
    tunic = TEAM(200) if o.get("tunic") is None else shade_rgb(o["tunic"])
    tunic_d = TEAM(140) if o.get("tunic") is None else shade(shade_rgb(o["tunic"]), 0.72)
    tunic_l = TEAM(240) if o.get("tunic") is None else shade(shade_rgb(o["tunic"]), 1.2)
    legc = shade_rgb(o["legs"]) if o.get("legs") else None
    robe = o.get("robe")

    top_body = fy - legs - torso
    # a cape behind
    if o.get("cape") and not child:
        for y in range(top_body + 1, fy - 1):
            c.hline(fx - tw - 2, fx + tw, y, TEAM(150) if y % 3 else TEAM(120))
    # a trader's pack behind
    if o.get("pack") and not child:
        c.rect(fx - tw - 3, top_body + 1, fx - tw - 1, top_body + 4, (130, 90, 50))
        c.hline(fx - tw - 3, fx - tw - 1, top_body + 1, (160, 116, 70))
    # legs and feet: a stride
    offs = [(0, 0), (-1, 1), (1, -1)][walk]
    for side, (dx, col) in enumerate(((-1, legc), (1, legc))):
        step = offs[side]
        for y in range(fy - legs + 1, fy + 1):
            x = fx + (dx * (1 if not stout else 2)) + (step if y > fy - legs + 1 else 0)
            if robe:
                continue
            c.put(x, y, col if side == 0 else shade(col, 0.8))
            if stout:
                c.put(x + (1 if dx > 0 else -1) * 0, y, col if side == 0 else shade(col, 0.8))
        c.put(fx + dx * (1 if not stout else 2) + step + (1 if dx > 0 else 0), fy + 1, (40, 28, 20))
        c.put(fx + dx * (1 if not stout else 2) + step, fy + 1, (54, 38, 26))
    if robe:
        for y in range(fy - legs + 1, fy + 1):
            half = tw + (y - (fy - legs)) // 3
            for x in range(fx - half, fx + half + 1):
                c.put(x, y, tunic_l if x < fx - half + 2 else tunic_d if x > fx + half - 2 else tunic)
        c.put(fx + 1 + offs[1], fy + 1, (54, 38, 26))
    # the torso, lit from the left
    for y in range(top_body + 1, fy - legs + 1):
        for x in range(fx - tw, fx + tw + 1):
            col = tunic_l if x == fx - tw else tunic_d if x == fx + tw else tunic
            if o.get("check") and (x + y) % 2:
                col = shade(col, 0.75) if isinstance(col[0], int) and col[0] not in (255,) else col
            if o.get("armour"):
                col = METAL(230 if x == fx - tw else 140 if x == fx + tw else 190)
                if y == top_body + 3:
                    col = METAL(120)
            if o.get("apron") and y > top_body + 2:
                col = (90, 60, 36) if x < fx + tw else (70, 46, 28)
            c.put(x, y, col)
    # a belt or a sash
    if not robe and not o.get("armour"):
        c.hline(fx - tw, fx + tw, fy - legs, (70, 46, 26))
        c.put(fx, fy - legs, (200, 170, 80))
    if o.get("stole"):
        c.vline(fx - 1, top_body + 1, fy - 2, (1, 210, 1))
        c.vline(fx + 1, top_body + 1, fy - 2, (1, 160, 1))
    if o.get("tunic") is not None and not robe and not o.get("armour"):
        c.put(fx, top_body + 1, TEAM(220))           # the kingdom's colour at the collar
        c.put(fx + 1, top_body + 1, TEAM(170))
    # arms: the back one first, the front one holding the tool
    swing = [0, 1, -1][walk]
    for y in range(top_body + 1, top_body + torso - 1):
        c.put(fx - tw - 1, y + max(0, swing), tunic_l)
    c.put(fx - tw - 1, top_body + torso - 1 + max(0, swing), SKIN(190))
    hx, hy = fx + tw + 1, top_body + torso - 1
    for y in range(top_body + 1, hy):
        c.put(hx, y, METAL(170) if o.get("armour") else tunic_d)
    c.put(hx, hy, SKIN(170))
    if o.get("shield") and not child:
        sx = fx - tw - 2
        for y in range(top_body + 1, top_body + 6):
            c.put(sx, y, TEAM(220))
            c.put(sx - 1, y, TEAM(160))
        c.put(sx, top_body + 3, METAL(230))
        c.vline(sx - 2, top_body + 2, top_body + 4, TEAM(120))
    # the head: skin lit from the left, eyes looking right
    hy0 = top_body - head + 1
    hw = 2 if not stout else 3
    for y in range(hy0, top_body + 1):
        for x in range(fx - hw, fx + hw + 2):
            if y == hy0 and x in (fx - hw, fx + hw + 1):
                continue
            col = SKIN(230) if x <= fx - hw + 1 else SKIN(170) if x >= fx + hw + 1 else SKIN(200)
            c.put(x, y, col)
    ey = hy0 + 3 if not child else hy0 + 2
    eye = (200, 30, 20) if grim else (30, 26, 30)
    c.put(fx + 1, ey, eye)
    c.put(fx + hw + 1, ey, eye)
    c.put(fx + 1, ey - 1, HAIR(110))
    c.put(fx + hw + 1, ey - 1, HAIR(110))
    c.put(fx + hw + 2, ey + 1, SKIN(170))                # the nose
    # hair, by people
    for x in range(fx - hw, fx + hw + 2):
        c.put(x, hy0 - 1, HAIR(210 if x < fx else 170))
        c.put(x, hy0, HAIR(190 if x < fx + 1 else 150))
    c.vline(fx - hw, hy0, hy0 + 2, HAIR(150))
    c.put(fx - hw - 1, hy0 + 1, HAIR(130))
    if sylvan:
        c.vline(fx - hw - 1, hy0, top_body + 2, HAIR(170))
        c.vline(fx - hw, hy0, top_body + 1, HAIR(200))
        c.put(fx + hw + 2, ey - 2, SKIN(200))           # a long ear
        c.put(fx + hw + 3, ey - 3, SKIN(170))
    if stout and not child:
        for y in range(ey + 2, top_body + 3):
            for x in range(fx - hw + 1, fx + hw + 2):
                c.put(x, y, HAIR(200 if x < fx + 1 else 150))
    if grim:
        c.vline(fx, hy0 - 3, hy0 - 1, HAIR(160))
        c.vline(fx - 1, hy0 - 2, hy0 - 1, HAIR(200))
        c.put(fx + 1, ey + 2, (240, 240, 224))           # tusks
        c.put(fx + hw + 1, ey + 2, (240, 240, 224))
    # what it wears on its head
    hat = o.get("hat")
    if child:
        hat = None
    if hat == "straw":
        c.hline(fx - hw - 2, fx + hw + 3, hy0, (216, 184, 80))
        c.hline(fx - hw, fx + hw + 1, hy0 - 1, (232, 200, 96))
        c.hline(fx - hw + 1, fx + hw, hy0 - 2, (200, 168, 72))
    elif hat == "lamp":
        c.hline(fx - hw, fx + hw + 1, hy0 - 1, (138, 106, 48))
        c.hline(fx - hw - 1, fx + hw + 2, hy0, (122, 90, 40))
        c.put(fx + hw + 1, hy0 - 1, (255, 240, 160), 254)
    elif hat == "cap":
        c.hline(fx - hw, fx + hw + 1, hy0 - 1, (74, 106, 154))
        c.hline(fx - hw, fx + hw + 3, hy0, (60, 90, 140))
    elif hat in ("hood", "mask"):
        hood = shade_rgb(o["tunic"])
        c.hline(fx - hw - 1, fx + hw + 1, hy0 - 1, shade(hood, 0.9))
        c.vline(fx - hw - 1, hy0, top_body, shade(hood, 0.8))
        c.hline(fx - hw, fx + hw, hy0, shade(hood, 1.1))
        if hat == "mask":
            c.hline(fx, fx + hw + 1, ey + 2, (40, 34, 30))
            c.hline(fx, fx + hw + 1, ey + 3, (40, 34, 30))
    elif hat in ("helm", "plume"):
        for x in range(fx - hw - 1, fx + hw + 2):
            c.put(x, hy0 - 1, METAL(220 if x < fx else 150))
            c.put(x, hy0, METAL(200 if x < fx else 130))
            c.put(x, hy0 + 1, METAL(170 if x < fx else 110))
        c.hline(fx - hw, fx + hw, hy0 - 2, METAL(240))
        c.vline(fx + hw + 1, hy0 + 1, ey + 1, METAL(120))
        if hat == "plume":
            for i in range(4):
                c.put(fx - 1 - i // 2, hy0 - 3 - i, (210, 48, 32) if i % 2 else (240, 70, 50))
    elif hat == "crown":
        c.hline(fx - hw, fx + hw + 1, hy0 - 1, (232, 184, 48))
        for x in range(fx - hw, fx + hw + 2, 2):
            c.put(x, hy0 - 2, (255, 216, 72))
        c.put(fx, hy0 - 1, (208, 32, 48))
    if o.get("halo"):
        for x in range(fx - hw - 1, fx + hw + 3):
            c.put(x, hy0 - 3, (255, 236, 150), 254)
    if o.get("tool") and not child:
        held(c, o["tool"], hx, hy)
    c.outline(OUT)
    return c, (fx, fy + 1)


def shade_rgb(h):
    return ((h >> 16) & 255, (h >> 8) & 255, h & 255)


def draw(sheet):
    for p in PEOPLES:
        for name in OUTFITS:
            for f in range(3):
                c, foot = person(p, name, f)
                sheet.add(f"person_{p}_{name}{f}", c, foot)
        for f in range(3):
            c, foot = person(p, "plain", f, child=True)
            sheet.add(f"person_{p}_child{f}", c, foot)
