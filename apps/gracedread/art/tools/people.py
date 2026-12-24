"""
Grace & Dread art: people (people.png), facing right (the game flips them).

Each of the eight peoples is drawn in every outfit, in five frames: it
stands, is at the top of a hop, has landed, raises its tool, brings it
down (children only the first three). Colours the game fills in for each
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


PEOPLES = ["folk", "sylvan", "stout", "grim", "orc", "ogre", "sky", "mer"]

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


# what tells the peoples apart, before any clothes: legs, torso and head
# (heights), tw (half the torso, less one), hw (half the head), belly, and
# what else they have
BODY = {
    "folk": dict(legs=4, torso=5, head=6, tw=2, hw=2),
    "sylvan": dict(legs=6, torso=5, head=5, tw=1, hw=2, longhair=True, ear=(3, -2), cloak=True),
    "stout": dict(legs=2, torso=5, head=5, tw=4, hw=3, beard=True, brow=True),
    "grim": dict(legs=2, torso=4, head=6, tw=1, hw=3, ear=(5, -1), bald=True, eye=(255, 216, 60), hunch=1, nose=2),
    "orc": dict(legs=4, torso=6, head=5, tw=3, hw=2, tusks=True, knot=True, bare=True, arms=2, eye=(220, 60, 30), hunch=1),
    "ogre": dict(legs=4, torso=10, head=6, tw=6, hw=3, belly=2, tusks=True, bald=True, bare=True, arms=2, small=True),
    "sky": dict(legs=4, torso=5, head=5, tw=1, hw=2, wings=True, crest=True),
    "mer": dict(legs=3, torso=5, head=5, tw=2, hw=2, fins=True, tail=True, bald=True, scales=True, eye=(16, 24, 40)),
}
FRAMES = 5      # stands; in the air; has landed; tool raised; tool down


def person(people, outfit, frame, child=False):
    """one of a people in an outfit. Frame 1 is the top of a hop: legs
    flung out, an arm up; frame 2 the landing, a little squat"""
    o, B = OUTFITS[outfit], dict(BODY[people])
    W, H = 46, 48
    c = Canvas(W, H)
    fx, fy = 20, H - 4
    legs, torso, head, tw, hw = B["legs"], B["torso"], B["head"], B["tw"], B["hw"]
    if child:
        legs, torso, tw = max(2, legs // 2), max(3, torso * 3 // 5), max(1, tw - 1)
        head = max(4, head - 1)
        if people == "ogre":
            hw, tw = 3, 4
    air, land = frame == 1, frame == 2
    if land:
        legs = max(1, legs - 1)
    has = lambda k: o.get(k) and not child
    tunic = TEAM(200) if o.get("tunic") is None else shade_rgb(o["tunic"])
    tunic_d = TEAM(140) if o.get("tunic") is None else shade(shade_rgb(o["tunic"]), 0.72)
    tunic_l = TEAM(240) if o.get("tunic") is None else shade(shade_rgb(o["tunic"]), 1.2)
    legc = shade_rgb(o["legs"]) if o.get("legs") else tunic_d
    robe = o.get("robe")
    lean = B.get("hunch", 0)
    top = fy - legs - torso                      # the row above the torso
    big = people in ("ogre", "orc", "stout")

    # --- behind the body
    if B.get("wings"):
        # folded, a cloak of feathers; in the air, open
        for side in (-1, 1):
            n = 9 if air else 7
            for k in range(n):
                span = (4 - abs(k - 3) // 2) if air else 3
                for j in range(span):
                    if air:
                        x, y = fx + side * (tw + 1 + k), top + 2 - k // 2 + j + (k // 3)
                    else:
                        x, y = fx + side * (tw + 1 + (k > 1) + j // 2), top + k + j // 2
                    v = 252 - 22 * j - (18 if side > 0 else 0)
                    c.put(x, y, (v, v, min(255, v + 6)) if j < span - 1 else (150, 176, 214))
    if B.get("cloak") and not child and not has("cape") and not has("pack") and not robe:
        for y in range(top + 1, fy - 1):
            w2 = tw + 1 + (y - top) // 5
            c.hline(fx - w2, fx - tw, y, (64, 104, 58) if y % 3 else (52, 88, 48))
    if B.get("tail"):
        for k in range(6):
            c.put(fx - tw - 1 - k // 2, fy - 2 - (k if air else k // 3), (40, 150, 150))
            c.put(fx - tw - 1 - k // 2, fy - 1 - (k if air else k // 3), (30, 116, 124))
        for d in (-1, 0, 1):
            c.put(fx - tw - 4, fy - 2 - (5 if air else 1) + d, (110, 220, 200))
    if has("cape"):
        for y in range(top + 1, fy - 1):
            s = (y - top) // 3 if air else 0
            c.hline(fx - tw - 2 - s, fx + tw, y, TEAM(150) if y % 3 else TEAM(120))
    if has("pack"):
        c.rect(fx - tw - 4, top + 1, fx - tw - 1, top + 5, (130, 90, 50))
        c.hline(fx - tw - 4, fx - tw - 1, top + 1, (176, 130, 80))
        c.vline(fx - tw - 3, top + 1, top + 5, (96, 64, 36))

    # --- legs
    lw = 2 if big else 1
    foot, foot_d = (54, 38, 26), (38, 26, 18)
    if people == "mer":
        legc = (44, 156, 152)
        foot, foot_d = (110, 220, 200), (70, 180, 170)
    if robe:
        for y in range(fy - legs + 1, fy + 1 - (1 if air else 0)):
            half = tw + 1 + (y - (fy - legs)) // 2 + (1 if air else 0)
            for x in range(fx - half, fx + half + 1):
                c.put(x, y, tunic_l if x < fx - half + 2 else tunic_d if x > fx + half - 2 else tunic)
        if not air:
            c.put(fx - 1, fy + 1, foot)
            c.put(fx + 1, fy + 1, foot_d)
    elif air:
        # flung out to both sides, the feet at the ends
        y = fy - legs + 1
        for side in (-1, 1):
            n = max(2, legs // 2 + 1)
            for k in range(n):
                for t in range(2 if big else 1):
                    c.put(fx + side * (tw + k), y + t + (k > 1), legc if side < 0 else shade(legc, 0.8))
            c.put(fx + side * (tw + n), y + 1, foot if side < 0 else foot_d)
            c.put(fx + side * (tw + n), y + 2, foot if side < 0 else foot_d)
        for x in range(fx - tw, fx + tw + 1):
            c.put(x, y, legc)
    else:
        gap = max(1, tw - (1 if big else 0))
        for side in (-1, 1):
            for y in range(fy - legs + 1, fy + 1):
                for t in range(lw):
                    c.put(fx + side * gap - side * t, y, legc if side < 0 else shade(legc, 0.8))
            c.put(fx + side * gap, fy + 1, foot if side < 0 else foot_d)
            c.put(fx + side * gap + 1, fy + 1, foot if side < 0 else foot_d)
            if big:
                c.put(fx + side * gap - 1, fy + 1, foot if side < 0 else foot_d)

    # --- the torso, lit from the left
    skin_chest = B.get("bare") and not has("armour") and not robe and outfit not in ("smith", "trader", "ruler")
    for y in range(top + 1, fy - legs + 1):
        bel = B.get("belly", 0) if y > top + torso * 2 // 5 else 0
        row = y - top
        cut = 1 if big and row == 1 else 0
        for x in range(fx - tw + cut, fx + tw + 1 - cut + bel):
            col = tunic_l if x == fx - tw else tunic_d if x >= fx + tw + bel - (1 if big else 0) else tunic
            if skin_chest and row <= torso * 3 // 5:
                col = SKIN(228 if x <= fx - tw + 1 else 168 if x >= fx + tw + bel - 1 else 200)
                # a strap across the chest, in the kingdom's colour
                if (x - fx) - (row - 2) in (0, 1) and people == "orc":
                    col = TEAM(200) if (x - fx) == (row - 2) else TEAM(150)
                if people == "ogre" and row == torso * 3 // 5 and x == fx + 2:
                    col = SKIN(130)                   # a navel
            if B.get("scales") and not robe and not has("armour") and (x + y * 2) % 4 == 0:
                col = (120, 226, 206)
            if o.get("check") and (x + y) % 2 and col[0] not in (5, 255):
                col = shade(col, 0.75)
            if has("armour"):
                col = METAL(230 if x == fx - tw else 140 if x >= fx + tw else 190)
                if row == 3:
                    col = METAL(120)
            if o.get("apron") and row > 2:
                col = (90, 60, 36) if x < fx + tw else (70, 46, 28)
            c.put(x, y, col)
    if not robe and not has("armour"):
        c.hline(fx - tw, fx + tw + B.get("belly", 0), fy - legs, (70, 46, 26))
        c.put(fx, fy - legs, (200, 170, 80))
    if o.get("stole"):
        c.vline(fx - 1, top + 1, fy - 2, (1, 210, 1))
        c.vline(fx + 1, top + 1, fy - 2, (1, 160, 1))
    if o.get("tunic") is not None and not robe and not has("armour") and not skin_chest:
        c.put(fx, top + 1, TEAM(220))
        c.put(fx + 1, top + 1, TEAM(170))

    # --- arms
    aw = B.get("arms", 1)
    long = torso - 1 + (2 if people == "orc" else 0)
    sleeve_l = SKIN(214) if skin_chest else METAL(200) if has("armour") else tunic_l
    sleeve_d = SKIN(170) if skin_chest else METAL(160) if has("armour") else tunic_d
    if people == "mer" and not robe:
        sleeve_l, sleeve_d = SKIN(214), SKIN(170)
    bx = fx - tw - 1                              # the back arm
    if air:
        for k in range(max(2, long - 1)):         # out and up
            c.put(bx - k, top + 2 - k // 2, sleeve_l)
            if aw > 1:
                c.put(bx - k, top + 3 - k // 2, sleeve_l)
        c.put(bx - max(2, long - 1), top + 2 - max(2, long - 1) // 2, SKIN(200))
    else:
        for y in range(top + 1, top + long):
            for t in range(aw):
                c.put(bx - t, y, sleeve_l)
        for t in range(aw):
            c.put(bx - t, top + long, SKIN(190))
    # the front arm and the hand that holds things
    hx = fx + tw + 1 + B.get("belly", 0)
    if frame == 3:
        hy = top - 1
        for y in range(hy + 1, top + 3):
            for t in range(aw):
                c.put(hx + t, y, sleeve_d)
    elif frame == 4:
        hy = top + long + 1
        for k in range(long):
            for t in range(aw):
                c.put(hx + k // 3, top + 1 + k + t, sleeve_d)
        hx += long // 3
    elif air:
        hy = top + 2
        for k in range(2):
            c.put(hx + k, top + 2, sleeve_d)
            if aw > 1:
                c.put(hx + k, top + 3, sleeve_d)
        hx += 2
    else:
        hy = top + long
        for y in range(top + 1, hy):
            for t in range(aw):
                c.put(hx + t, y, sleeve_d)
    for t in range(aw):
        c.put(hx + t, hy, SKIN(176))
    if has("shield"):
        sx = fx - tw - 2 - (aw - 1)
        for y in range(top + 1, top + 6):
            c.put(sx, y, TEAM(220))
            c.put(sx - 1, y, TEAM(160))
        c.put(sx, top + 3, METAL(230))
        c.vline(sx - 2, top + 2, top + 4, TEAM(120))

    # --- the head
    hx0 = fx + lean
    hy0 = top - head + 1 + (1 if people in ("orc", "ogre") else 0) + (1 if land else 0)
    bot = hy0 + head - 1
    for y in range(hy0, bot + 1):
        for x in range(hx0 - hw, hx0 + hw + 2):
            if y == hy0 and x in (hx0 - hw, hx0 + hw + 1):
                continue
            c.put(x, y, SKIN(230) if x <= hx0 - hw + 1 else SKIN(170) if x >= hx0 + hw + 1 else SKIN(204))
    ey = hy0 + (3 if head >= 6 else 2)
    eye = B.get("eye", (30, 26, 30))
    e1, e2 = hx0 + 1, hx0 + hw + 1
    if people == "grim":                          # great round eyes
        for e in (hx0, hx0 + hw):
            c.put(e, ey, eye)
            c.put(e, ey - 1, eye)
            c.put(e + 1, ey, (30, 20, 20))
            c.put(e + 1, ey - 1, eye)
    else:
        c.put(e1, ey, eye)
        c.put(e2, ey, eye)
    if not B.get("bald") and not child:
        c.put(e1, ey - 1, HAIR(110))
        c.put(e2, ey - 1, HAIR(110))
    for k in range(B.get("nose", 1)):
        c.put(hx0 + hw + 2 + k, ey + 1, SKIN(176 if k == 0 else 150))
    if B.get("brow"):
        c.hline(e1 - 1, e2, ey - 1, HAIR(150))
    # hair
    if not B.get("bald"):
        for x in range(hx0 - hw, hx0 + hw + 2):
            c.put(x, hy0 - 1, HAIR(210 if x < hx0 else 170))
            c.put(x, hy0, HAIR(190 if x < hx0 + 1 else 150))
        c.vline(hx0 - hw, hy0, hy0 + 2, HAIR(150))
        c.put(hx0 - hw - 1, hy0 + 1, HAIR(130))
    if B.get("longhair"):
        blow = 2 if air else 0
        for y in range(hy0, top + 4):
            x = hx0 - hw - 1 - (blow if y > hy0 + 2 else 0)
            c.put(x, y, HAIR(180))
            c.put(x + 1, y, HAIR(210))
    if B.get("knot"):                             # a topknot, bound
        c.put(hx0 - 1, hy0 - 2, (150, 40, 30))
        c.put(hx0, hy0 - 2, (150, 40, 30))
        for k in range(3):
            c.put(hx0 - 1 - k - (1 if air else 0), hy0 - 3 - (k == 0), HAIR(200))
            c.put(hx0 - 1 - k, hy0 - 3 + (k > 1), HAIR(160))
    if B.get("crest"):                            # head feathers, swept back
        for k in range(4):
            c.put(hx0 - hw - k, hy0 - 1 - k // 2 + (0 if not air else 1), (250, 250, 255))
            c.put(hx0 - hw + 2 - k, hy0 - 2 - k // 2, (120, 170, 230))
    if B.get("fins"):
        for k in range(4):
            c.put(hx0 - k + 1, hy0 - 1 - (k in (1, 2)), (110, 226, 204))
            c.put(hx0 - k + 1, hy0 - 2 - (k in (1, 2)), (60, 180, 176))
        for d in (-1, 0, 1):
            c.put(hx0 - hw - 1, ey + d, (90, 210, 196))
            c.put(hx0 - hw - 2, ey + d - 1, (60, 170, 170))
    if B.get("beard") and not child:
        n = 0 if o.get("robe") else 1
        for y in range(ey + 2, top + torso - 1 + n):
            w2 = hw - max(0, y - top) // 2
            for x in range(hx0 - w2 + 1, hx0 + w2 + 2):
                c.put(x, y, HAIR(205 if x < hx0 + 1 else 150) if (x + y) % 4 else HAIR(120))
    if "ear" in B:
        n, dy = B["ear"]
        for k in range(n):
            c.put(hx0 + hw + 2 + k if people == "sylvan" else hx0 - hw - 1 - k, ey - 1 + (dy * k) // max(1, n - 1), SKIN(210 - 10 * k))
            if people == "grim":
                c.put(hx0 - hw - 1 - k, ey + (dy * k) // max(1, n - 1), SKIN(150))
                if k < 3:
                    c.put(hx0 + hw + 2 + k, ey - 2 - k // 2, SKIN(180))
    if B.get("tusks") and not child:
        for x in (hx0, hx0 + hw + 1):
            c.put(x, bot, (244, 240, 220))
            c.put(x, bot - 1, (244, 240, 220))

    # --- on the head
    hat = None if child else o.get("hat")
    l, r = hx0 - hw, hx0 + hw + 1
    if hat == "straw":
        c.hline(l - 2, r + 2, hy0, (216, 184, 80))
        c.hline(l, r, hy0 - 1, (232, 200, 96))
        c.hline(l + 1, r - 1, hy0 - 2, (200, 168, 72))
    elif hat == "lamp":
        c.hline(l, r, hy0 - 1, (138, 106, 48))
        c.hline(l - 1, r + 1, hy0, (122, 90, 40))
        c.put(r, hy0 - 1, (255, 240, 160), 254)
    elif hat == "cap":
        c.hline(l, r, hy0 - 1, (74, 106, 154))
        c.hline(l, r + 2, hy0, (60, 90, 140))
    elif hat in ("hood", "mask"):
        hood = shade_rgb(o["tunic"])
        c.hline(l - 1, r, hy0 - 1, shade(hood, 0.9))
        c.vline(l - 1, hy0, bot, shade(hood, 0.8))
        c.hline(l, r - 1, hy0, shade(hood, 1.1))
        if hat == "mask":
            c.hline(hx0, r, ey + 1, (40, 34, 30))
            c.hline(hx0, r, ey + 2, (40, 34, 30))
    elif hat in ("helm", "plume"):
        for x in range(l - 1, r + 1):
            c.put(x, hy0 - 1, METAL(220 if x < hx0 else 150))
            c.put(x, hy0, METAL(200 if x < hx0 else 130))
            c.put(x, hy0 + 1, METAL(170 if x < hx0 else 110))
        c.hline(l, r - 1, hy0 - 2, METAL(240))
        c.vline(r, hy0 + 1, ey + 1, METAL(120))
        if people in ("orc", "grim", "ogre"):
            for k in range(3):                    # horns on it
                c.put(l - 2 - k // 2, hy0 - k, (232, 224, 200))
                c.put(r + 1 + k // 2, hy0 - k, (200, 190, 160))
        if hat == "plume":
            for i in range(4):
                c.put(hx0 - 1 - i // 2, hy0 - 3 - i, (210, 48, 32) if i % 2 else (240, 70, 50))
    elif hat == "crown":
        c.hline(l, r, hy0 - 1, (232, 184, 48))
        for x in range(l, r + 1, 2):
            c.put(x, hy0 - 2, (255, 216, 72))
        c.put(hx0, hy0 - 1, (208, 32, 48))
    if o.get("halo"):
        c.hline(l - 1, r + 1, hy0 - 4, (255, 236, 150))
        for x in range(l - 1, r + 2):
            c.put(x, hy0 - 4, (255, 236, 150), 254)
    if o.get("tool") and not child:
        held(c, o["tool"], hx + aw - 1, hy)
    finish(c, top, fy - legs, fy)
    c.outline(OUT)
    return c, (fx, fy + 1)


def finish(c, top, waist, foot):
    """the light on a finished figure: from the upper left, dark under the
    chin and the belt, darkest at its right edge; boots and folds"""
    src = c.a.copy()
    for y in range(c.h):
        xs = [x for x in range(c.w) if src[y, x, 3]]
        if not xs:
            continue
        a, b = xs[0], xs[-1]
        for x in xs:
            if src[y, x, 3] == 254:
                continue
            col = tuple(int(v) for v in src[y, x, :3])
            key = col[0] == col[2] and col[0] in (1, 3, 4, 5) and col[1] > 5
            if not key and sum(col) < 110:             # eyes and lines stay as they are
                continue
            f = 1.10 - 0.26 * ((x - a) / max(1, b - a))
            if y == top + 1:
                f *= 0.86                              # under the chin
            if waist < y <= waist + 1:
                f *= 0.84                              # under the belt
            if y > foot - 1:
                f *= 0.9
            if top + 2 < y < waist and (x * 2 + y) % 7 == 0:
                f *= 0.90                              # folds in the cloth
            above = y > 0 and src[y - 1, x, 3]
            if not above and y < waist:
                f *= 1.12                              # what faces the sky
            f = max(0.55, min(1.32, f))
            if key:                                    # a stand-in colour carries its light in G alone
                c.put(x, y, (col[0], max(8, min(248, int(col[1] * f))), col[2]))
            else:
                c.put(x, y, shade(col, f))


def shade_rgb(h):
    return ((h >> 16) & 255, (h >> 8) & 255, h & 255)


def draw(sheet):
    for p in PEOPLES:
        for name in OUTFITS:
            for f in range(FRAMES):
                c, foot = person(p, name, f)
                sheet.add(f"person_{p}_{name}{f}", c, foot)
        for f in range(3):
            c, foot = person(p, "plain", f, child=True)
            sheet.add(f"person_{p}_child{f}", c, foot)
