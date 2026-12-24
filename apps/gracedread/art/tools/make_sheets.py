#!/usr/bin/env python3
"""
Grace & Dread: draws the high-definition art (art/*.png) and its index
(art/sheets.txt). The PNGs are the art itself and are kept in the
repository, so they can be repainted by hand; run this again only to
redraw them from these scripts (it overwrites them).

    python3 art/tools/make_sheets.py

Needs Python 3 with numpy and Pillow.

Copyright (c) 2026 Techniix
SPDX-License-Identifier: MIT
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from pixel import Sheet  # noqa: E402
import buildings  # noqa: E402
import nature  # noqa: E402
import people  # noqa: E402
import creatures  # noqa: E402
import pantheon  # noqa: E402
import living  # noqa: E402
import towns  # noqa: E402
import scenery  # noqa: E402
import plants  # noqa: E402
import beasts  # noqa: E402
import mountains  # noqa: E402
import title  # noqa: E402
import fonts  # noqa: E402

ART = os.path.dirname(HERE)


def main():
    lines = ["# Grace & Dread sprite sheets: name sheet x y w h foot_x foot_y",
             "# (drawn by art/tools/make_sheets.py; 16 pixels make one tile)"]
    todo = ((buildings, "buildings", 320), (nature, "nature", 256), (people, "people", 512),
                             (creatures, "creatures", 512), (pantheon, "pantheon", 512), (living, "living", 512), (towns, "towns", 768), (scenery, "scenery", 512), (plants, "plants", 768), (beasts, "beasts", 768), (mountains, "mountains", 768), (title, "title", 768), (fonts, "font", 512))
    sheets = []
    for mod, name, width in todo:
        s = Sheet(name, width)
        mod.draw(s)
        sheets.append((name, s))
    last = {}                                          # a name drawn again takes the place of the first
    for name, s in sheets:
        for it in s.items:
            last[it[0]] = name
    for name, s in sheets:
        seen = set()
        s.items = [it for it in s.items if last[it[0]] == name and not (it[0] in seen or seen.add(it[0]))]
        s.write(os.path.join(ART, name + ".png"), lines)
    with open(os.path.join(ART, "sheets.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print(f"{len(lines) - 2} sprites")


if __name__ == "__main__":
    main()
