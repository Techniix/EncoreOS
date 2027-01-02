#!/usr/bin/python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Open and Save in Linux apps through Mac OS's own dialogs (rule 9: Linux
apps behave like Mac apps; docs/design/seamless-linux-apps.md).

A backend for xdg-desktop-portal's file chooser
(org.freedesktop.impl.portal.FileChooser, version 3). Apps reach it through
the portal: GTK's and Qt's native dialogs, Firefox, Chromium, every Flatpak
app. D-Bus starts it when the first dialog is wanted, in the session
linux-run makes for each app (links/dbus-1/services), and it ends after a
minute without one.

The question goes to encored (host/encored/src/filedialog.rs has the
protocol), which has Linux Windows show Navigation Services. Where encored
does not answer, GTK's dialog is shown, by xdg-desktop-portal-gtk.

It also answers the portal's other question, which application opens a file
(org.freedesktop.impl.portal.AppChooser, version 2). The portal asks it for
the first three files of a kind that an app in a Flatpak opens, and GTK's
backend would show a window for each. Mac OS does not ask that: the file goes
where a double-click in the Finder would take it.

Needs python3-dbus and python3-gi, as notifyd.py does.
"""
import mimetypes
import os
import re
import socket
import sys
import urllib.parse

import dbus
import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib

NAME = "org.freedesktop.impl.portal.desktop.encoreos"
PATH = "/org/freedesktop/portal/desktop"
CHOOSER = "org.freedesktop.impl.portal.FileChooser"
APPS = "org.freedesktop.impl.portal.AppChooser"
REQUEST = "org.freedesktop.impl.portal.Request"
GTK = "org.freedesktop.impl.portal.desktop.gtk"
SOCKET = os.environ.get("ENCOREOS_FILES_SOCKET", "/run/encoreos/root/files")
IDLE = 60
DOCUMENT = "encoreos-document"      # links/applications
OK, CANCELLED, OTHER = 0, 1, 2


def text(b) -> str:
    """A path in an option: bytes with a zero at the end."""
    return bytes(b).split(b"\0")[0].decode("utf-8", "surrogateescape")


def extensions(filters) -> list:
    """The file name extensions of a filter list, a(sa(us)); none if any
    filter takes files these cannot tell (*, README*, inode/...)."""
    out = []
    for _name, rules in filters or []:
        for kind, rule in rules:
            rule = str(rule)
            if int(kind) == 0:
                # [jJ][pP][gG], as GTK writes "jpg" in either case
                plain = re.sub(r"\[(.)(.)\]", lambda m: m[1] if m[1].lower() == m[2].lower() else m[0], rule)
                m = re.fullmatch(r"\*((?:\.[A-Za-z0-9+_-]+)+)", plain)
                found = [m[1].split(".")[-1]] if m else []
            elif rule.endswith("/*"):
                found = [e[1:] for e, t in mimetypes.types_map.items() if t.startswith(rule[:-1])]
            else:
                found = [e[1:] for e in mimetypes.guess_all_extensions(rule, strict=False)]
            if not found:
                return []
            out += [e.lower() for e in found if e.lower() not in out]
    return out


def label(s: str) -> str:
    """A button's text without the mnemonic's underscore."""
    return re.sub(r"_(.)", r"\1", str(s))


def filters_of(options) -> tuple:
    """The kinds of documents that the app offers, and which comes first."""
    filters, now = list(options.get("filters", [])), options.get("current_filter")
    if now is not None and now not in filters:
        # GTK writes one that it made anew with the same name
        same = [i for i, f in enumerate(filters) if f[0] == now[0]]
        if same:
            return filters, same[0]
        filters.insert(0, now)
    return filters, filters.index(now) if now is not None else 0


def own(s) -> str:
    """Text as one field."""
    return " ".join(str(s).split())[:200]


def choice_line(choice) -> str:
    """One of the app's own questions in the dialog, (id, label, ((id,
    label)...), first value): a check box, or a menu if it has answers."""
    _id, text_, answers, first = choice
    ids = [str(a[0]) for a in answers] or ["false", "true"]
    at = ids.index(str(first)) if str(first) in ids else 0
    return "\t".join([own(label(text_)), str(at), *(own(label(a[1])) for a in answers)])


def choice_value(choice, at: int) -> str:
    ids = [str(a[0]) for a in choice[2]] or ["false", "true"]
    return ids[at] if 0 <= at < len(ids) else str(choice[3])


def opener(choices) -> str:
    """Which of the applications (names of .desktop files, the default one
    first) opens a file: the way to encored, which knows Mac OS's programs and
    the Linux ones and says so if there is none; for kinds it has no word on,
    the default one."""
    return DOCUMENT if DOCUMENT in choices or not choices else str(choices[0])


def request(kind: str, app: str, title: str, options) -> bytes:
    filters, first = filters_of(options)
    folder, name = text(options.get("current_folder", b"")), str(options.get("current_name", ""))
    if "current_file" in options:
        folder, _, name = text(options["current_file"]).rpartition("/")
    fields = [("kind", kind), ("app", app or os.environ.get("ENCOREOS_APP", "")), ("title", title),
              ("button", label(options.get("accept_label", ""))), ("name", name), ("folder", folder),
              ("multiple", "1" if options.get("multiple", False) else "0")]
    fields += [("filter", "\t".join([own(f[0]), *extensions([f])[:300]])) for f in filters] + [("first", first)]
    fields += [("choice", choice_line(c)) for c in options.get("choices", [])]
    quote = lambda v: urllib.parse.quote(str(v)[:3000], safe="/:,()'!*+=@&;$-._~", errors="surrogateescape")
    return "".join(f"{k} {quote(v)}\n" for k, v in fields).encode() + b"\n"


class Dialog(dbus.service.Object):
    """One question, from asking until the answer; Close takes it back."""

    def __init__(self, chooser, handle, data, answer, otherwise):
        super().__init__(chooser.bus, handle)
        self.chooser, self.answer, self.got = chooser, answer, b""
        self.sock = socket.socket(socket.AF_UNIX)
        self.watch = None
        chooser.open += 1
        try:
            self.sock.connect(SOCKET)
            self.sock.sendall(data)
        except OSError:
            self.end()
            otherwise()
            return
        self.otherwise = otherwise
        self.watch = GLib.io_add_watch(self.sock.fileno(), GLib.IO_IN | GLib.IO_HUP | GLib.IO_ERR, self.read)

    def end(self):
        if self.watch:
            GLib.source_remove(self.watch)
            self.watch = None
        self.sock.close()
        self.remove_from_connection()
        self.chooser.closed()

    def read(self, _fd, _what):
        try:
            more = self.sock.recv(65536)
        except OSError:
            more = b""
        self.got += more
        if more and not self.got.endswith((b"done\n", b"cancelled\n")) and not self.got.startswith(b"failed"):
            return True
        self.watch = None
        lines = self.got.decode("utf-8", "replace").splitlines()
        self.end()
        if lines and lines[-1] == "done":
            files = [urllib.parse.unquote(ln[5:], errors="surrogateescape") for ln in lines if ln.startswith("file ")]
            number = lambda word: [int(ln.split()[1]) for ln in lines if re.fullmatch(word + r" \d+", ln)]
            self.answer(OK, files, number("filter"), number("choice"))
        elif lines and lines[-1] == "cancelled":
            self.answer(CANCELLED, [])
        else:
            self.otherwise()
        return False

    @dbus.service.method(REQUEST, in_signature="", out_signature="")
    def Close(self):
        self.end()
        self.answer(CANCELLED, [])


class Chooser(dbus.service.Object):
    def __init__(self, bus, loop):
        super().__init__(bus, PATH)
        self.bus, self.loop, self.open, self.timer = bus, loop, 0, None
        self.closed(0)

    def closed(self, n=1):
        """Ends the program a while after the last dialog."""
        self.open -= n
        if self.timer:
            GLib.source_remove(self.timer)
        self.timer = GLib.timeout_add_seconds(IDLE, self.idle)

    def idle(self):
        self.timer = None
        if not self.open:
            self.loop.quit()
        return False

    def ask(self, method, kind, handle, app, parent, title, options, reply, error):
        filters, first = filters_of(options)

        def answer(response, files, kind_of=(), choices=()):
            r = dbus.Dictionary({}, signature="sv")
            if response == OK:
                if kind == "folder-for":
                    files = [os.path.join(files[0], os.path.basename(text(f))) for f in options.get("files", [])]
                r["uris"] = dbus.Array(["file://" + urllib.parse.quote(os.fsencode(f)) for f in files], signature="s")
                if method == "OpenFile":
                    r["writable"] = dbus.Boolean(True, variant_level=1)
                # the app's own questions, as they were if not answered
                if "choices" in options:
                    given = list(choices) if len(choices) == len(options["choices"]) else [-1] * len(options["choices"])
                    r["choices"] = dbus.Array([(c[0], choice_value(c, n)) for c, n in zip(options["choices"], given)], signature="(ss)")
                if filters:
                    n = kind_of[0] if kind_of and kind_of[0] < len(filters) else first
                    r["current_filter"] = dbus.Struct(filters[n], signature="sa(us)", variant_level=1)
            reply(dbus.UInt32(response), r)

        def gtk():
            try:
                self.bus.call_async(GTK, PATH, CHOOSER, method, "osssa{sv}", (handle, app, parent, title, options), reply, error, timeout=86400)
            except dbus.DBusException as e:
                error(e)

        Dialog(self, handle, request(kind, str(app), str(title), options), answer, gtk)

    @dbus.service.method(CHOOSER, in_signature="osssa{sv}", out_signature="ua{sv}", async_callbacks=("reply", "error"))
    def OpenFile(self, handle, app, parent, title, options, reply, error):
        kind = "folder" if options.get("directory", False) else "open"
        self.ask("OpenFile", kind, handle, app, parent, title, options, reply, error)

    @dbus.service.method(CHOOSER, in_signature="osssa{sv}", out_signature="ua{sv}", async_callbacks=("reply", "error"))
    def SaveFile(self, handle, app, parent, title, options, reply, error):
        self.ask("SaveFile", "save", handle, app, parent, title, options, reply, error)

    @dbus.service.method(CHOOSER, in_signature="osssa{sv}", out_signature="ua{sv}", async_callbacks=("reply", "error"))
    def SaveFiles(self, handle, app, parent, title, options, reply, error):
        self.ask("SaveFiles", "folder-for", handle, app, parent, title, options, reply, error)

    @dbus.service.method(APPS, in_signature="ossasa{sv}", out_signature="ua{sv}")
    def ChooseApplication(self, _handle, _app, _parent, choices, _options):
        self.closed(0)
        return dbus.UInt32(OK), {"choice": dbus.String(opener(choices), variant_level=1)}

    @dbus.service.method(APPS, in_signature="oas")
    def UpdateChoices(self, _handle, _choices):
        """More applications while the question is open: it never is."""

    @dbus.service.method(dbus.PROPERTIES_IFACE, in_signature="ss", out_signature="v")
    def Get(self, interface, name):
        return self.GetAll(interface)[name]

    @dbus.service.method(dbus.PROPERTIES_IFACE, in_signature="s", out_signature="a{sv}")
    def GetAll(self, interface):
        return {"version": dbus.UInt32(2 if interface == APPS else 3)}


def main() -> int:
    DBusGMainLoop(set_as_default=True)
    bus, loop = dbus.SessionBus(), GLib.MainLoop()
    if bus.request_name(NAME, dbus.bus.NAME_FLAG_DO_NOT_QUEUE) != dbus.bus.REQUEST_NAME_REPLY_PRIMARY_OWNER:
        return 0
    chooser = Chooser(bus, loop)
    loop.run()
    del chooser
    return 0


if __name__ == "__main__":
    sys.exit(main())
