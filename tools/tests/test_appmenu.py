# SPDX-License-Identifier: GPL-2.0-or-later
"""Linux apps' own menus (rootfs usr/lib/encoreos/linux/appmenu.py): what
GTK exports becomes lines for the Mac menu bar."""
import importlib.util
import os
import sys

import pytest

LINUX = os.path.join(os.path.dirname(__file__), "../../os/buildroot/board/encoreos/rootfs-overlay/usr/lib/encoreos/linux")


@pytest.fixture(scope="module")
def am():
    old, sys.dont_write_bytecode = sys.dont_write_bytecode, True
    try:
        spec = importlib.util.spec_from_file_location("appmenu", os.path.join(LINUX, "appmenu.py"))
        m = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(m)
    finally:
        sys.dont_write_bytecode = old
    return m


# as appmenu-gtk-module exports: groups of sections, actions "unity.NAME"
MENUS = {
    (0, 0): [{":section": [0, 1]}],
    (0, 1): [{"label": "_File", "action": "unity.-File", ":submenu": [1, 0]},
             {"label": "_View", "action": "unity.-View", ":submenu": [2, 0]}, {"label": "_Empty", ":submenu": [3, 0]}],
    (1, 0): [{":section": [1, 1]}, {":section": [1, 2]}, {":section": [1, 3]}],
    (1, 1): [{"label": "_Save\tas", "action": "unity.-Save", "accel": "<Primary><Shift>s"}],
    (1, 2): [],
    (1, 3): [{"label": "Re_cent", ":submenu": [4, 0]}, {"label": "_Quit__", "action": "unity.-Quit"}],
    (2, 0): [{"label": "Small", "action": "unity.-Size", "target": "s"}, {"label": "Large", "action": "unity.-Size", "target": "l"},
             {"label": "Bar", "action": "unity.-Bar", "accel": "<Super>x"}, {"label": "Lost", "action": "unity.-Lost"}],
    (4, 0): [{"label": "a.txt", "action": "unity.-Save"}],
}
ACTIONS = {"-Save": [True, "", []], "-Quit": [False, "", []], "-Size": [True, "s", ["l"]], "-Bar": [True, "", [True]]}


def test_lines(am):
    lines, chosen = am.menu_bar(MENUS, ACTIONS)
    assert lines == [
        "menu\t0\t\t\t\tFile",
        "item\t1\t\tcs:s\t0\tSave as",
        "line\t1\t\t\t\t",
        "menu\t1\t\t\t\tRecent",
        "item\t2\t\t\t1\ta.txt",
        "item\t1\td\t\t2\tQuit_",
        "menu\t0\t\t\t\tView",
        "item\t1\tr\t\t3\tSmall",
        "item\t1\tcr\t\t4\tLarge",
        "item\t1\tc\t\t5\tBar",
        "item\t1\td\t\t6\tLost",
        "menu\t0\td\t\t\tEmpty",
    ]
    assert chosen[4] == ("-Size", "l") and chosen[6] == (None, None)
    assert am.titles(lines) == 3


def test_a_bar_that_is_there_twice(am):
    lines, _ = am.menu_bar({**MENUS, (0, 0): [{":section": [0, 1]}, {":section": [0, 1]}]}, ACTIONS)
    assert am.titles(lines) == 3


def test_menus_in_a_circle_end(am):
    lines, _ = am.menu_bar({(0, 0): [{"label": "A", ":submenu": [0, 0]}, {":section": [0, 0]}]}, {})
    assert lines == ["menu\t0\td\t\t\tA"]


def test_keys(am):
    assert am.key("<Primary>Page_Up") == "c:Page_Up"
    assert am.key("F5") == ":F5"
    assert am.key("<Super>x") == am.key("") == am.key("<Primary>") == ""


def test_changes_are_followed(am):
    w = am.Window({k: list(v) for k, v in MENUS.items()}, {k: list(v) for k, v in ACTIONS.items()}, "/w")
    w.actions_changed(["-Bar"], {"-Quit": True}, {"-Size": "s"}, {"-New": [True, "", []]})
    assert not w.menus_changed([(2, 0, 1, 1, [{"label": "New", "action": "unity.-New"}])])
    lines, _ = am.menu_bar(w.menus, w.actions)
    assert "item\t1\t\t\t2\tQuit_" in lines and "item\t1\tcr\t\t3\tSmall" in lines
    assert "item\t1\t\t\t4\tNew" in lines and "item\t1\td\t\t5\tBar" in lines
    # a submenu of a group that was not read
    assert w.menus_changed([(1, 3, 0, 0, [{"label": "More", ":submenu": [9, 0]}])])


def test_only_when_the_window_is_certain(am):
    w = am.Window(MENUS, ACTIONS, "/a")
    one = am.the_one({(":1", "/org/appmenu/gtk/window/0"): w, (":1", "/x"): am.Window({}, {}, "/x")})
    assert one[3][0] == (":1", "/a", "-Save", None)
    assert am.the_one({(":1", "/org/appmenu/gtk/window/0"): w, (":1", "/org/appmenu/gtk/window/1"): w}) is None
    two = {(":1", "/org/appmenu/gtk/window/0"): w, (":1", "/org/appmenu/gtk/window/1"): w}
    assert am.the_one(two, (":1", "/org/appmenu/gtk/window/1"))[1] == "/org/appmenu/gtk/window/1"
    assert am.the_one(two, (":1", "/other")) is None
    lo = "/org/libreoffice/window/1/menus/menubar"
    assert am.the_one({(":1", "/org/appmenu/gtk/window/0"): w, (":1", lo): w})[1] == lo


# as Qt and Firefox export with com.canonical.dbusmenu: (id, properties, children)
LAYOUT = [0, {"children-display": "submenu"}, [
    [1, {"label": "_File", "children-display": "submenu"}, [
        [2, {"type": "separator"}, []],
        [3, {"label": "_Save", "shortcut": [["Control", "Shift", "S"]]}, []],
        [4, {"type": "separator"}, []],
        [5, {"type": "separator"}, []],
        [6, {"label": "Re_cent", "children-display": "submenu"}, []],
        [7, {"label": "Secret", "visible": False}, []],
        [8, {"type": "separator"}, []]]],
    [9, {"label": "_View", "children-display": "submenu"}, [
        [10, {"label": "Bar", "shortcut": [["Control", "plus"]], "toggle-type": "checkmark", "toggle-state": 1}, []],
        [11, {"label": "Big", "toggle-type": "radio", "toggle-state": 0, "enabled": False, "shortcut": [["Super", "B"]]}, []]]],
    [12, {"label": "_Help", "children-display": "submenu"}, [
        [13, {"label": "Manual", "shortcut": [["F1"]]}, []],
        [14, {"type": "separator"}, []],
        [15, {"label": "About _Qt"}, []],
        [16, {"label": "_About App"}, []]]]]]


def test_menus_of_qt_programs(am):
    lines, chosen = am.dbus_menu_bar(LAYOUT)
    assert lines == [
        "menu\t0\t\t\t\tFile",
        "item\t1\t\tcs:s\t0\tSave",
        "line\t1\t\t\t\t",
        "menu\t1\td\t\t\tRecent",
        "menu\t0\t\t\t\tView",
        "item\t1\tc\tc:+\t1\tBar",
        "item\t1\tdr\t\t2\tBig",
        "menu\t0\th\t\t\tHelp",
        "item\t1\t\t:F1\t3\tManual",
        "line\t1\t\t\t\t",
        "item\t1\t\t\t4\tAbout Qt",
        "item\t0\ta\t\t5\tAbout App",
    ]
    assert chosen == [3, 10, 11, 13, 15, 16]
    w = am.DBusMenu("/MenuBar/1", LAYOUT)
    assert am.the_one({(":1", "/MenuBar/1"): w})[3][5] == (":1", "/MenuBar/1", 16, am.DBUSMENU)


def test_help_with_nothing_but_about(am):
    bar = ["menu\t0\t\t\t\tFile", "item\t1\t\t\t0\tQuit", "menu\t0\t\t\t\tHilfe", "line\t1\t\t\t\t", "item\t1\td\t\t1\t\u00dcber X"]
    assert am.placed(bar) == [*bar[:2], "item\t0\tda\t\t1\t\u00dcber X"]
    assert am.placed(bar[2:]) == bar[2:]


def test_actions_of_a_gtk_applications_window(am):
    """app. actions are the application's, win. actions the window's."""
    menus = {(0, 0): [{"label": "File", ":submenu": [1, 0]}, {"label": "Look", ":submenu": [2, 0]}],
             (1, 0): [{"label": "New", "action": "app.new"}, {"label": "Close", "action": "win.close"}],
             (2, 0): [{"label": "Wrap", "action": "win.wrap"}]}
    w = am.Window(menus, {"new": [True, "", []], "close": [True, "", []]}, "/a", "/a/window/1",
                  {"wrap": [True, "", [True]], "close": [False, "", []]})
    lines, chosen = w.bar()
    assert lines == ["menu\t0\t\t\t\tFile", "item\t1\t\t\t0\tNew", "item\t1\td\t\t1\tClose", "menu\t0\t\t\t\tLook", "item\t1\tc\t\t2\tWrap"]
    assert chosen == [("/a", "new", None), ("/a/window/1", "close", None), ("/a/window/1", "wrap", None)]
    w.actions_changed([], {}, {"wrap": False}, {}, "/a/window/1")
    w.actions_changed([], {"new": False}, {}, {}, "/a")
    assert [ln.split("\t")[2] for ln in w.bar()[0] if ln.startswith("item")] == ["d", "d", ""]
