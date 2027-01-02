# SPDX-License-Identifier: GPL-2.0-or-later
"""The file-chooser portal's backend in Linux apps' sessions
(rootfs usr/lib/encoreos/linux/filechooser.py): what it asks encored. The
D-Bus side was tried with GTK 3, GTK 4 and Qt 6 in Debian 13."""
import importlib.util
import os
import sys
import types
import urllib.parse

import pytest

LINUX = os.path.join(os.path.dirname(__file__), "../../os/buildroot/board/encoreos/rootfs-overlay/usr/lib/encoreos/linux")


@pytest.fixture(scope="module")
def fc():
    """The module, without the Linux system's D-Bus and GLib."""
    dbus = types.ModuleType("dbus")
    dbus.PROPERTIES_IFACE = "p"
    service = types.ModuleType("dbus.service")
    service.Object = object
    service.method = lambda *a, **k: lambda f: f
    dbus.service = service
    glib = types.ModuleType("dbus.mainloop.glib")
    glib.DBusGMainLoop = None
    gi = types.ModuleType("gi.repository")
    gi.GLib = None
    names = {"dbus": dbus, "dbus.service": service, "dbus.mainloop": types.ModuleType("m"), "dbus.mainloop.glib": glib,
             "gi": types.ModuleType("gi"), "gi.repository": gi}
    old = {n: sys.modules.get(n) for n in names}
    sys.modules.update(names)
    try:
        spec = importlib.util.spec_from_file_location("filechooser", os.path.join(LINUX, "filechooser.py"))
        m = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(m)
    finally:
        for n, v in old.items():
            if v is None:
                del sys.modules[n]
            else:
                sys.modules[n] = v
    return m


def test_extensions(fc):
    assert fc.extensions([("Pictures", [(0, "*.png"), (0, "*.[jJ][pP][gG]"), (0, "*.PNG")])]) == ["png", "jpg"]
    assert fc.extensions([("Archives", [(0, "*.tar.gz")])]) == ["gz"]
    assert "txt" in fc.extensions([("Text", [(1, "text/plain")])])
    assert "png" in fc.extensions([("Images", [(1, "image/*")])])
    # a filter that takes files these cannot tell: every file
    for rule in ((0, "*"), (0, "README*"), (1, "application/x-nobody-knows")):
        assert fc.extensions([("Text", [(0, "*.txt")]), ("Other", [rule])]) == []
    assert fc.extensions([]) == []


def fields(b):
    assert b.endswith(b"\n\n")
    return [(k, urllib.parse.unquote(v)) for k, _, v in (ln.partition(" ") for ln in b.decode().splitlines()[:-1])]


def test_request(fc, monkeypatch):
    monkeypatch.setenv("ENCOREOS_APP", "org.test.App")
    f = fields(fc.request("save", "", "Save 100%\nnow", {"accept_label": "_Save", "current_name": "a b.txt", "current_folder": b"/home/linux/x y\0",
                                                       "filters": [("T", [(0, "*.txt")])]}))
    assert f == [("kind", "save"), ("app", "org.test.App"), ("title", "Save 100%\nnow"), ("button", "Save"), ("name", "a b.txt"),
                 ("folder", "/home/linux/x y"), ("multiple", "0"), ("filter", "T\ttxt"), ("first", "0")]
    f = dict(fields(fc.request("save", "other.App", "", {"current_file": b"/home/linux/Documents/old.txt\0", "multiple": True})))
    assert (f["app"], f["folder"], f["name"], f["multiple"]) == ("other.App", "/home/linux/Documents", "old.txt", "1")


def test_kinds_and_questions(fc):
    odt, docx = ("ODF Text", [(0, "*.odt")]), ("Word", [(0, "*.docx"), (0, "*.doc")])
    ask = [("pw", "Save with pass_word", [], "true"), ("enc", "En_coding", [("u", "UTF-8"), ("m", "Mac\tRoman")], "m"), ("x", "X", [("a", "A")], "gone")]
    f = fields(fc.request("save", "", "", {"filters": [odt, docx, ("All", [(0, "*")])], "current_filter": docx, "choices": ask}))
    assert [v for k, v in f if k == "filter"] == ["ODF Text\todt", "Word\tdocx\tdoc", "All"]
    assert dict(f)["first"] == "1"
    assert [v for k, v in f if k == "choice"] == ["Save with password\t1", "Encoding\t1\tUTF-8\tMac Roman", "X\t0\tA"]
    assert [fc.choice_value(c, n) for c, n in zip(ask, (0, 0, -1))] == ["false", "u", "gone"]
    # the same kind written anew, and one that is not in the list
    assert fc.filters_of({"filters": [odt, docx], "current_filter": ("Word", [(0, "*.[dD]ocx")])}) == ([odt, docx], 1)
    assert fc.filters_of({"filters": [odt], "current_filter": docx}) == ([docx, odt], 0)
    assert fc.filters_of({}) == ([], 0)


def test_the_portal_finds_it(fc):
    links = os.path.join(LINUX, "links")
    with open(os.path.join(links, "dbus-1/services", fc.NAME + ".service")) as s, \
            open(os.path.join(links, "xdg-desktop-portal/portals/encoreos.portal")) as p, \
            open(os.path.join(links, "xdg/xdg-desktop-portal/portals.conf")) as c:
        assert f"Name={fc.NAME}\n" in s.read()
        text = p.read()
        assert f"DBusName={fc.NAME}\n" in text and fc.CHOOSER in text
        assert f"{fc.CHOOSER}=encoreos;gtk\n" in c.read()


def test_opener(fc):
    """What opens a file (the portal's AppChooser): encored where it can,
    for other kinds the default application."""
    assert fc.opener(["org.gnome.Evince", "encoreos-document"]) == "encoreos-document"
    assert fc.opener(["org.gnome.Evince", "gimp"]) == "org.gnome.Evince"
    assert fc.opener([]) == "encoreos-document"
