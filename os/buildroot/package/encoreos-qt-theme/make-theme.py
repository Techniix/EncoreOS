#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The Platinum look for Qt applications: a theme for Kvantum (tsujan/Kvantum,
GPL-3.0), the style engine for Qt 5 and 6, drawn here from scratch.

    make-theme.py OUT_DIR      writes EncoreOS-Platinum.svg and .kvconfig

Kvantum takes each part of a control from the SVG by its name: a frame as
eight pieces ("button-normal-topleft", ...), its inside ("button-normal"),
arrows and marks. Everything is made of whole pixels, as Mac OS 9 drew.
"""
import sys
from pathlib import Path

NAME = "EncoreOS-Platinum"
FACE, WHITE, BLACK = "#dddddd", "#ffffff", "#000000"
SHADE, MID, LIGHT, DARK = "#888888", "#bbbbbb", "#eeeeee", "#555555"
ACCENT, ACCENT_LIGHT, SELECT = "#9999cc", "#ccccff", "#333399"
GAP = 4                                     # between pieces in the picture
LONG = 24                                   # length of an edge piece

out: list[str] = []
row = [0]                                   # y of the next element


def rect(x, y, w, h, color):
    if color is None:
        return ""
    return f'<rect x="{x}" y="{y}" width="{w}" height="{h}" fill="{color}"/>'


def group(name, body, x, y, w, h):
    # an unseen rectangle gives the piece its exact size
    out.append(f'<g id="{name}"><rect x="{x}" y="{y}" width="{w}" height="{h}" fill="#000" fill-opacity="0"/>{body}</g>')


def frame(name, rings, fill, round_=False):
    """A frame of one-pixel rings, outermost first; each is (top and left,
    bottom and right). round_ leaves out the outermost corner pixels."""
    n, y0 = len(rings), row[0]
    size = 2 * n + LONG
    xs = {"l": 0, "m": n + GAP, "r": n + GAP + LONG + GAP}
    ys = {"t": y0, "m": y0 + n + GAP, "b": y0 + n + GAP + LONG + GAP}
    pix = {k: "" for k in ("tl", "t", "tr", "l", "r", "bl", "b", "br")}
    for i, (tl, br) in enumerate(rings):
        far = n - 1 - i
        pix["t"] += rect(xs["m"], ys["t"] + i, LONG, 1, tl)
        pix["l"] += rect(xs["l"] + i, ys["m"], 1, LONG, tl)
        pix["b"] += rect(xs["m"], ys["b"] + far, LONG, 1, br)
        pix["r"] += rect(xs["r"] + far, ys["m"], 1, LONG, br)
        cut = 1 if round_ and i == 0 else 0
        pix["tl"] += rect(xs["l"] + i + cut, ys["t"] + i, n - i - cut, 1, tl) + \
            rect(xs["l"] + i, ys["t"] + i + 1, 1, n - i - 1, tl)
        pix["br"] += rect(xs["r"], ys["b"] + far, n - i - cut, 1, br) + \
            rect(xs["r"] + far, ys["b"], 1, n - i - 1, br)
        pix["tr"] += rect(xs["r"], ys["t"] + i, n - i - cut, 1, tl) + \
            rect(xs["r"] + far, ys["t"] + i + 1, 1, n - i - 1, br)
        pix["bl"] += rect(xs["l"] + i, ys["b"], 1, n - i - 1, tl) + \
            rect(xs["l"] + i + cut, ys["b"] + far, n - i - cut, 1, br)
    where = {"tl": ("topleft", "l", "t", n, n), "t": ("top", "m", "t", LONG, n), "tr": ("topright", "r", "t", n, n),
             "l": ("left", "l", "m", n, LONG), "r": ("right", "r", "m", n, LONG),
             "bl": ("bottomleft", "l", "b", n, n), "b": ("bottom", "m", "b", LONG, n), "br": ("bottomright", "r", "b", n, n)}
    for k, (part, cx, cy, w, h) in where.items():
        group(f"{name}-{part}", pix[k], xs[cx], ys[cy], w, h)
    if fill:
        group(name, rect(xs["m"], ys["m"], LONG, LONG, fill), xs["m"], ys["m"], LONG, LONG)
    row[0] += size + 3 * GAP


def picture(name, lines, colors):
    """A small picture, one character a pixel; '.' is nothing."""
    y0, body = row[0], ""
    for y, line in enumerate(lines):
        x = 0
        while x < len(line):
            c = line[x]
            n = 1
            while x + n < len(line) and line[x + n] == c:
                n += 1
            if c != ".":
                body += rect(x, y0 + y, n, 1, colors[c])
            x += n
    group(name, body, 0, y0, len(lines[0]), len(lines))
    row[0] += len(lines) + GAP


def states(name, lines, normal, pressed=None, disabled=None):
    for state, c in (("normal", normal), ("focused", normal), ("pressed", pressed or normal),
                     ("disabled", disabled or normal)):
        picture(f"{name}-{state}", lines, c)


DOWN = ["...........", "...........", "...........", ".#########.", "..#######..", "...#####...", "....###....",
        ".....#.....", "...........", "...........", "..........."]
UP = DOWN[::-1]
RIGHT = ["".join(DOWN[x][y] for x in range(11)) for y in range(11)]
LEFT = [r[::-1] for r in RIGHT]
# what is folded in a list: Mac OS 9's triangles for the usual + and -
PLUS, MINUS = RIGHT, DOWN
CLOSE = ["...........", "...........", "..##...##..", "...##.##...", "....###....", "...##.##...", "..##...##..",
         "...........", "...........", "...........", "..........."]

BOX = ["############", "#wwwwwwwwww#", "#wffffffffs#", "#wffffffffs#", "#wffffffffs#", "#wffffffffs#",
       "#wffffffffs#", "#wffffffffs#", "#wffffffffs#", "#wffffffffs#", "#wsssssssss#", "############"]
TICK = ["............", ".........kk.", "........kkk.", ".......kkk..", ".kk...kkk...", ".kkk.kkk....", "..kkkkk.....",
        "...kkk......", "....k.......", "............", "............", "............"]
DASH = ["............"] * 5 + ["...kkkkkk...", "...kkkkkk..."] + ["............"] * 5
ROUND = ["....####....", "..##wwww##..", ".#wwffffff#.", ".#wfffffff#.", "#wffffffffs#", "#wffffffffs#",
         "#wffffffffs#", "#wffffffffs#", ".#ffffffss#.", ".#fffffsss#.", "..##ssss##..", "....####...."]
DOT = ["............"] * 4 + ["....kkkk....", "....kkkk....", "....kkkk....", "....kkkk...."] + ["............"] * 4


def over(base, mark):
    return ["".join(m if m != "." else b for b, m in zip(bl, ml)) for bl, ml in zip(base, mark)]


def draw():
    line = (BLACK, BLACK)
    raised = [line, (WHITE, SHADE), (LIGHT, MID)]
    pushed = [line, (DARK, "#999999"), ("#666666", "#888888")]
    on = [line, (SHADE, LIGHT), ("#999999", MID)]
    for n in ("button", "header"):
        frame(f"{n}-normal", raised, FACE, n == "button")
        frame(f"{n}-focused", raised, FACE, n == "button")      # Mac OS 9 does not light up what the mouse passes
        frame(f"{n}-pressed", pushed, "#777777", n == "button")
        frame(f"{n}-toggled", on, MID, n == "button")
    # the default button's name is bold; Kvantum's extra mark on it is left empty
    picture("button-default-indicator", ["......."] * 7, {})
    sunken = [("#aaaaaa", WHITE), line]
    for n in ("lineedit", "tlineedit", "itemlist", "common"):
        frame(f"{n}-normal", sunken, WHITE if n != "common" else FACE)
        frame(f"{n}-focused", [(ACCENT, ACCENT), line], WHITE if n != "common" else FACE)
    for state, fill, edge in (("normal", None, None), ("focused", None, None), ("pressed", SELECT, SELECT), ("toggled", SELECT, SELECT)):
        frame(f"itemview-{state}", [(edge, edge)], fill)
    frame("group-normal", [("#aaaaaa", WHITE), (WHITE, "#aaaaaa")], None)
    frame("tabframe-normal", raised, FACE)
    # tabs: the one in front is of the pane's colour and open towards it
    for state, fill, light in (("normal", MID, LIGHT), ("focused", MID, LIGHT), ("toggled", FACE, WHITE)):
        frame(f"tab-{state}", [line, (light, SHADE), (fill, fill)], fill, True)
        frame(f"floating-tab-{state}", [line, (light, SHADE), (fill, fill)], fill, True)
    frame("menu-normal", [line, (WHITE, SHADE)], FACE)
    for n in ("menuitem", "menubaritem"):
        for state in ("normal", "focused", "pressed", "toggled"):
            frame(f"{n}-{state}", [(SELECT, SELECT)], SELECT)
    frame("menubar-normal", [(WHITE, SHADE)], FACE)
    frame("toolbar-normal", [(WHITE, SHADE)], FACE)
    frame("dock-normal", [("#aaaaaa", WHITE)], FACE)
    frame("dialog-normal", [(FACE, FACE)], FACE)
    frame("window-normal", [(FACE, FACE)], FACE)
    frame("tooltip-normal", [line], "#ffffcc")
    # scroll bars: a dark groove, a thumb in the accent colour
    frame("scrollbargroove-normal", [line, (SHADE, "#cccccc")], "#aaaaaa")
    thumb = [line, (ACCENT_LIGHT, "#666699")]
    for state, fill in (("normal", ACCENT), ("focused", ACCENT), ("pressed", "#666699")):
        frame(f"scrollbarslider-{state}", thumb, fill)
    for state in ("normal", "focused", "pressed"):
        picture(f"scrollbarslider-indicator-{state}", ["ld.ld.ld"] * 6, {"l": ACCENT_LIGHT, "d": "#666699"})
    # progress and sliders
    frame("progress-normal", [("#aaaaaa", WHITE), line], "#cccccc")
    for state in ("normal", "disabled"):
        frame(f"progress-pattern-{state}", [(ACCENT_LIGHT, "#666699")], ACCENT)
    frame("slider-normal", [line, (SHADE, WHITE)], "#aaaaaa")
    frame("slider-toggled", [line, (ACCENT_LIGHT, "#666699")], ACCENT)
    knob = ["##############"] + ["#wwwwwwwwwwww#"] + ["#wffldldldffs#"] * 8 + ["#wfffffffffss#", ".#wffffffffs#.", "..#wffffffs#..", "...#wffffs#...",
            "....#wffs#....", ".....####....."]
    states("slidercursor", knob, {"#": BLACK, "w": WHITE, "f": ACCENT, "s": "#666699", "l": ACCENT_LIGHT, "d": "#666699"},
           {"#": BLACK, "w": "#666699", "f": "#666699", "s": ACCENT, "l": ACCENT, "d": SELECT})
    states("slidercursor-tickless", knob[:10] + ["#wsssssssssss#", "##############"],
           {"#": BLACK, "w": WHITE, "f": ACCENT, "s": "#666699", "l": ACCENT_LIGHT, "d": "#666699"})
    picture("slider-tick-normal", ["#"] * 6, {"#": BLACK})
    # marks
    for pre in ("", "menu-", "item-"):
        for what, base, mark in (("checkbox", BOX, TICK), ("radio", ROUND, DOT)):
            for st, dim in (("normal", False), ("focused", False), ("pressed", True), ("disabled", False)):
                c = {"#": BLACK, "w": "#666666" if dim else WHITE, "f": SHADE if dim else FACE, "s": MID if dim else SHADE, "k": BLACK}
                # a menu shows the mark alone, as Mac OS does; but Kvantum
                # (1.0.10) takes a menu's radio button for a window's, too
                if pre == "menu-" and what == "checkbox":
                    blank = ["............"] * 12
                    c = {"k": WHITE if st in ("focused", "pressed") else BLACK}
                    picture(f"{pre}{what}-{st}", blank, c)
                    picture(f"{pre}{what}-checked-{st}", mark, c)
                    continue
                picture(f"{pre}{what}-{st}", base, c)
                picture(f"{pre}{what}-checked-{st}", over(base, mark), c)
        if pre != "menu-":
            for st in ("normal", "focused", "pressed", "disabled"):
                picture(f"{pre}checkbox-tristate-{st}", over(BOX, DASH), {"#": BLACK, "w": WHITE, "f": FACE, "s": SHADE, "k": BLACK})
    for pre in ("", "b-", "s-", "flat-b-", "flat-s-", "flat-"):
        for d, pic in (("up", UP), ("down", DOWN), ("left", LEFT), ("right", RIGHT), ("plus", PLUS), ("minus", MINUS)):
            states(f"{pre}arrow-{d}", pic, {"#": BLACK}, {"#": WHITE if pre in ("b-", "s-") else BLACK}, {"#": SHADE})
    states("tab-close", CLOSE, {"#": BLACK}, {"#": WHITE}, {"#": SHADE})
    for n in ("close", "maximize", "minimize", "restore", "shade", "menu"):
        states(f"mdi-{n}", over(["###########"] + ["#.........#"] * 9 + ["###########"], ["..........."] * 11), {"#": BLACK})
    # small things to hold on to
    ridge = {"w": WHITE, "s": SHADE}
    for st in ("normal", "focused", "pressed"):
        picture(f"splitter-grip-{st}", ["wws.", "wss.", "....", "wws.", "wss.", "....", "wws.", "wss."], ridge)
    picture("toolbar-handle", ["ws.ws"] * 12, ridge)
    picture("toolbar-separator", ["sw"] * 16, ridge)
    picture("header-separator", ["sw"] * 16, ridge)
    picture("resize-grip-normal", ["...........w", "..........ws", ".........ws.", "........ws.w", ".......ws.ws", "......ws.ws.",
                                   ".....ws.ws.w", "....ws.ws.ws", "...ws.ws.ws.", "..ws.ws.ws.w", ".ws.ws.ws.ws", "ws.ws.ws.ws."], ridge)
    frame("focus", [(ACCENT, ACCENT)], None)
    frame("tfocus", [(ACCENT, ACCENT)], None)


CONFIG = """[%General]
author=Techniix
comment=EncoreOS Platinum: Qt applications among Mac OS 9 windows
x11drag=none
alt_mnemonic=true
left_tabs=true
attach_active_tab=true
group_toolbar_buttons=false
spread_progressbar=true
progressbar_thickness=0
composite=false
menu_shadow_depth=0
tooltip_shadow_depth=0
splitter_width=8
scroll_width=16
scroll_min_extent=20
scroll_arrows=true
transient_scrollbar=false
slider_width=6
slider_handle_width=16
slider_handle_length=14
tickless_slider_handle_size=14
center_toolbar_handle=true
toolbar_interior_spacing=2
check_size=12
menubar_mouse_tracking=true
toolbutton_style=0
click_behavior=0
translucent_windows=false
blurring=false
popup_blurring=false
vertical_spin_indicators=true
fill_rubberband=false
merge_menubar_with_toolbar=false
small_icon_size=16
large_icon_size=32
button_icon_size=16
toolbar_icon_size=16
animate_states=false
combo_as_lineedit=false
combo_menu=true
combo_focus_rect=false
hide_combo_checkboxes=true
groupbox_top_label=true
inline_spin_indicators=false
joined_inactive_tabs=false
layout_spacing=6
layout_margin=10
scrollbar_in_view=false
submenu_overlap=2
submenu_delay=100
tooltip_delay=-1
drag_from_buttons=false
no_window_pattern=true
no_inactiveness=true

[GeneralColors]
window.color=#dddddd
base.color=#ffffff
alt.base.color=#eeeeee
button.color=#dddddd
light.color=#ffffff
mid.light.color=#eeeeee
dark.color=#888888
mid.color=#bbbbbb
highlight.color=#333399
inactive.highlight.color=#9999cc
text.color=black
window.text.color=black
button.text.color=black
disabled.text.color=#888888
tooltip.text.color=black
highlight.text.color=white
link.color=#0000cc
link.visited.color=#663399
progress.indicator.text.color=black

[Hacks]
transparent_ktitle_label=true
transparent_dolphin_view=false
transparent_menutitle=false
respect_darkness=false
force_size_grip=true
normal_default_pushbutton=false
tint_on_mouseover=0
transparent_arrow_button=false
no_selection_tint=true
"""


def section(name, inherits=None, **kw):
    s = f"\n[{name}]\n" + (f"inherits={inherits}\n" if inherits else "")
    for k, v in kw.items():
        k = k.replace("__", ".")
        if k == "frame_px":
            s += "".join(f"frame.{e}={v}\n" for e in ("top", "bottom", "left", "right"))
        elif k == "pad":
            h, w = v
            s += f"text.margin.top={h}\ntext.margin.bottom={h}\ntext.margin.left={w}\ntext.margin.right={w}\n"
        else:
            s += f"{k}={str(v).lower() if isinstance(v, bool) else v}\n"
    return s


def config() -> str:
    c = CONFIG
    P = "PanelButtonCommand"

    def el(e):
        return {"frame__element": e, "interior__element": e}
    c += section(P, frame=True, interior=True, **el("button"), frame_px=3, indicator__size=11, indicator__element="b-arrow",
                 text__normal__color="black", text__focus__color="black", text__press__color="white", text__toggle__color="black",
                 text__shadow=0, text__margin=1, text__iconspacing=4, pad=(1, 8), frame__expansion=0, min_width="+0.5font", min_height="+0.2font")
    c += section("PanelButtonTool", P, pad=(1, 2), min_width=0)
    c += section("ToolbarButton", P, pad=(1, 2), min_width=0)
    c += section("ToolbarComboBox", P)
    c += section("ComboBox", P, pad=(1, 5))
    c += section("DropDownButton", P, indicator__element="b-arrow-down")
    c += section("IndicatorSpinBox", P, indicator__element="s-arrow", frame_px=2, indicator__size=9, pad=(1, 2))
    c += section("LineEdit", P, **el("lineedit"), frame_px=2, pad=(1, 3))
    c += section("ToolbarLineEdit", "LineEdit", **el("tlineedit"))
    c += section("CheckBox", P, frame=False, interior__element="checkbox", text__press__color="black", pad=(1, 3))
    c += section("RadioButton", P, frame=False, interior__element="radio", text__press__color="black", pad=(1, 3))
    c += section("GenericFrame", P, interior=False, **el("common"), frame_px=2)
    c += section("GroupBox", "GenericFrame", **el("group"), frame_px=2, text__press__color="black", pad=(2, 3))
    c += section("Tab", P, **el("tab"), indicator__element="tab", indicator__size=11, text__toggle__color="black", pad=(1, 8), min_height=0)
    c += section("TabFrame", P, **el("tabframe"), interior=True)
    c += section("TabBarFrame", "GenericFrame", frame=False, interior=False)
    c += section("ToolboxTab", P, text__press__color="black")
    c += section("Dock", P, **el("dock"), frame_px=1)
    c += section("DockTitle", P, frame=False, interior=False)
    c += section("IndicatorArrow", P, indicator__element="arrow", indicator__size=11)
    c += section("TreeExpander", P, frame=False, interior=False, indicator__element="arrow", indicator__size=11)
    c += section("HeaderSection", P, **el("header"), pad=(1, 3), min_width=0, min_height=0)
    c += section("SizeGrip", P, frame=False, interior=False, indicator__element="resize-grip", indicator__size=12)
    c += section("Toolbar", P, **el("toolbar"), frame_px=1, indicator__element="toolbar", indicator__size=5, pad=(0, 0))
    c += section("Slider", P, **el("slider"), frame_px=2)
    c += section("SliderCursor", P, frame=False, interior__element="slidercursor")
    c += section("Progressbar", P, **el("progress"), frame_px=2, text__press__color="black", pad=(0, 0), min_height=0)
    c += section("ProgressbarContents", P, **el("progress-pattern"), frame_px=1)
    c += section("ItemView", P, **el("itemview"), frame_px=1, text__press__color="white", text__toggle__color="white", pad=(0, 2),
                 min_width=0, min_height=0)
    c += section("Splitter", P, frame=False, interior=False, indicator__element="splitter-grip", indicator__size=8)
    c += section("Scrollbar", P, indicator__element="arrow", indicator__size=11)
    c += section("ScrollbarGroove", P, **el("scrollbargroove"), frame_px=2)
    c += section("ScrollbarSlider", P, **el("scrollbarslider"), frame_px=2, indicator__element="scrollbarslider-indicator", indicator__size=8)
    c += section("Menu", P, **el("menu"), frame_px=2, pad=(0, 0))
    c += section("MenuItem", P, frame=False, interior__element="menuitem", indicator__element="arrow", indicator__size=11,
                 text__focus__color="white", text__press__color="white", text__toggle__color="white", pad=(1, 6), min_width=0, min_height=0)
    c += section("MenuBar", P, **el("menubar"), frame_px=1, frame__top=0)
    c += section("MenuBarItem", P, frame=False, interior__element="menubaritem", text__focus__color="white", text__press__color="white",
                 text__toggle__color="white", pad=(1, 6), min_width=0, min_height=0)
    c += section("TitleBar", P, frame=False, interior=False, indicator__element="mdi", indicator__size=11)
    c += section("ToolTip", P, **el("tooltip"), frame_px=1, text__press__color="black", pad=(1, 3), min_width=0, min_height=0)
    c += section("StatusBar", P, frame=False, interior=False)
    c += section("Window", P, frame=False, interior=False)
    c += section("Dialog", P, frame=False, interior=False)
    c += section("Focus", P, frame=True, frame_px=1, frame__element="focus", interior=False)
    return c


def main(folder: str) -> None:
    d = Path(folder)
    d.mkdir(parents=True, exist_ok=True)
    draw()
    (d / f"{NAME}.svg").write_text(
        f'<svg xmlns="http://www.w3.org/2000/svg" width="80" height="{row[0]}" viewBox="0 0 80 {row[0]}" '
        'shape-rendering="crispEdges">\n' + "\n".join(out) + "\n</svg>\n")
    (d / f"{NAME}.kvconfig").write_text(config())


if __name__ == "__main__":
    main(sys.argv[1])
