# SPDX-License-Identifier: GPL-2.0-or-later
"""notifyd.py without D-Bus: what goes to Mac OS and what comes back."""
import importlib.util
import os
import pathlib
import sys
import types
from unittest import mock

import pytest

SRC = pathlib.Path(__file__).resolve().parents[2] / "os/buildroot/board/encoreos/rootfs-overlay/usr/lib/encoreos/linux/notifyd.py"


@pytest.fixture
def nd(tmp_path, monkeypatch):
    names = ("dbus", "dbus.service", "dbus.mainloop", "dbus.mainloop.glib", "gi", "gi.repository")
    mods = {n: types.ModuleType(n) for n in names}
    keep = lambda *_a, **_k: (lambda f: f)
    mods["dbus.service"].Object = type("Object", (), {"__init__": lambda self, *a: None})
    mods["dbus.service"].method = mods["dbus.service"].signal = keep
    mods["dbus"].service, mods["dbus"].UInt32 = mods["dbus.service"], int
    mods["dbus.mainloop.glib"].DBusGMainLoop = None
    mods["gi.repository"].Gio, mods["gi.repository"].GLib = mock.MagicMock(), mock.MagicMock()
    monkeypatch.setenv("ENCOREOS_NOTIFY_DIR", str(tmp_path))
    with mock.patch.dict(sys.modules, mods):
        spec = importlib.util.spec_from_file_location("notifyd", SRC)
        m = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(m)
        yield m


def test_which_buttons(nd):
    assert nd.buttons([], "App") == []
    assert nd.buttons(["default", ""], "Chat") == [("default", "Open Chat")]
    assert nd.buttons(["default", "Activate"], "An application with a long name") == [("default", "Open")]
    assert nd.buttons(["reply", "Reply", "default", "x", "read", "Mark as <b>Read</b>"], "Chat") == [("reply", "Reply"), ("read", "Mark as Read")]
    assert nd.buttons(["inline-reply", "", "a", ""], "Chat") == [("inline-reply", ">Reply")]
    assert nd.buttons(["a", "> Mute", "b", "B", "inline-reply", "Answer"], "Chat") == [("inline-reply", ">Answer"), ("a", "Mute")]


def test_question_and_answer(nd, tmp_path):
    s = nd.Server(None)
    said = []
    s.ActionInvoked = lambda *a: said.append(("action", *a))
    s.NotificationClosed = lambda *a: said.append(("closed", *a))
    assert s.Notify("Chat", 0, "", "Ann", "Hello", ["default", "", "read", "Mark as Read"], {}, -1) == 1
    assert s.Notify("Chat", 0, "", "Plain", "", [], {}, -1) == 2
    lines = sorted(f.read_text() for f in tmp_path.iterdir())
    assert lines == [f"Chat\tAnn\tHello\t{s.me}-1\tOpen Chat\tMark as Read\n", "Chat\tPlain\t\n"]
    for name, text in ((f".answer-{s.me}-1", "2"), (".answer-0123-1", "1"), (f".answer-{s.me}-9", "1")):
        (tmp_path / name).write_text(text)
        s.answered(name)
    s.NotificationReplied = lambda *a: said.append(("replied", *a))
    assert said == [("action", 1, "read"), ("closed", 1, 2), ("closed", 9, 2)]
    assert sorted(n for n in os.listdir(tmp_path) if n.startswith(".")) == [".answer-0123-1"]     # another app's


def test_long_ones_keep_their_buttons(nd):
    for summary, body in (("Ann", "\u5b57" * 400), ("\u5b57" * 400, "Hello"), ("", "x" * 400)):
        text = nd.line("Chat", summary, body, "ab-1", ["Open"])
        assert len(text.encode()) < 900 and text.endswith("\tab-1\tOpen\n") and "\u2026" in text


def test_reply(nd, tmp_path):
    s = nd.Server(None)
    said = []
    s.ActionInvoked = lambda *a: said.append(("action", *a))
    s.NotificationReplied = lambda *a: said.append(("replied", *a))
    s.NotificationClosed = lambda *a: said.append(("closed", a[0]))
    for text in ("1\n Gr\u00fc\u00dfe ", "1", "0"):
        nid = s.Notify("Chat", 0, "", "Ann", "Hello", ["inline-reply", "Reply"], {}, -1)
        name = f".answer-{s.me}-{nid}"
        (tmp_path / name).write_text(text, encoding="utf-8")
        s.answered(name)
    assert said == [("replied", 1, "Gr\u00fc\u00dfe"), ("closed", 1), ("closed", 2), ("closed", 3)]
