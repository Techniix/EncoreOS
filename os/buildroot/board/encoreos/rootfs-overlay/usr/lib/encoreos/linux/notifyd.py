#!/usr/bin/python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Notifications from Linux apps, shown by Mac OS (rule 9: Linux apps
behave like Mac apps; docs/design/seamless-linux-apps.md).

Runs inside the Linux system, in each Linux app's own D-Bus session
(linux-run starts it beside the app), as the freedesktop notification
server (org.freedesktop.Notifications, Desktop Notifications
Specification 1.2). Flatpak apps reach it directly or through
xdg-desktop-portal's Notification portal (portal-gtk forwards there).

Each notification becomes one line in the spool directory that
linux-run shares from EncoreOS ($ENCOREOS_NOTIFY_DIR, default
/run/encoreos/notify): "APP<TAB>SUMMARY<TAB>BODY", UTF-8, tabs and line
breaks turned into spaces, markup removed. encored takes the lines and
passes them to Linux Windows, which shows them with Mac OS's
Notification Manager.

One with actions has more fields: TAG and the texts of up to two buttons.
Linux Windows then asks, with these and Close. The answer comes back as
".answer-TAG" in the same directory: the number of the button, or 0. A
button whose text begins with ">" asks for a reply to be typed
("inline-reply", KDE's addition, which chat programs use where it is
offered); the answer then has the person's words after the number.

Needs python3-dbus and python3-gi (GLib's main loop) in the Linux
system (tools/encoreos/linuxsystem.py installs them).
"""
import os
import re
import sys
import time

import dbus
import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import Gio, GLib

NAME = "org.freedesktop.Notifications"
PATH = "/org/freedesktop/Notifications"
SPOOL = os.environ.get("ENCOREOS_NOTIFY_DIR", "/run/encoreos/notify")
MAX = 300  # characters of summary + body kept
ANSWER = ".answer-"


def clean(text: str) -> str:
    """Plain text on one line: body markup (<b>, <a href>...) and entities
    removed, whitespace folded."""
    text = re.sub(r"<[^>]{0,200}>", "", str(text))
    for ent, ch in (("&lt;", "<"), ("&gt;", ">"), ("&quot;", '"'), ("&apos;", "'"), ("&amp;", "&")):
        text = text.replace(ent, ch)
    return " ".join(text.split())


def buttons(actions, app: str) -> list:
    """(key, text) of up to two of the actions, a list of key, text, key,
    text... "default" is what a click on the notification itself does, often
    without a text worth reading."""
    pairs = [(str(k), clean(t)[:24]) for k, t in zip(actions[::2], actions[1::2])]
    out = [(k, t.lstrip("> ")) for k, t in pairs if k not in ("default", "inline-reply") and t.strip("> ")]
    reply = [(k, ">" + (t.lstrip("> ") or "Reply")) for k, t in pairs if k == "inline-reply"][:1]
    out = (reply + out)[:2]
    if len(out) < 2 and any(k == "default" for k, _ in pairs):
        text = "Open " + clean(app)
        out.insert(0, ("default", text if len(text) > 5 and len(text) <= 24 else "Open"))
    return out


def line(app: str, summary: str, body: str, tag: str = "", texts=()) -> str:
    app, summary, body = clean(app)[:64], clean(summary), clean(body)
    if len(summary) + len(body) > MAX:
        body = body[: max(0, MAX - len(summary) - 1)].rstrip() + "\u2026"
    # a Mac event holds about 1000 bytes, and the buttons come last
    while len((summary + body).encode()) > 700:
        if len(body) > 1:
            body = body[:-9].rstrip() + "\u2026"
        else:
            summary = summary[:-9].rstrip() + "\u2026"
    return "\t".join([app, summary, body, *([tag, *texts] if texts else [])]) + "\n"


def spool(text: str) -> None:
    """One file per notification, written whole and then renamed, so
    encored never reads half of one."""
    os.makedirs(SPOOL, exist_ok=True)
    name = f"{time.time_ns()}-{os.getpid()}"
    tmp = os.path.join(SPOOL, "." + name)
    with open(tmp, "w", encoding="utf-8") as f:
        f.write(text)
    os.rename(tmp, os.path.join(SPOOL, name))


class Server(dbus.service.Object):
    def __init__(self, bus):
        super().__init__(bus, PATH)
        self.next_id = 1
        # process numbers are each app's own in its sandbox
        self.me, self.asked = os.urandom(6).hex(), {}
        self.monitor = None

    @dbus.service.method(NAME, in_signature="", out_signature="as")
    def GetCapabilities(self):
        return ["body", "actions", "inline-reply"]

    def watch(self):
        """Answers come as files; only watched for once there is a question."""
        if not self.monitor:
            os.makedirs(SPOOL, exist_ok=True)
            self.monitor = Gio.File.new_for_path(SPOOL).monitor_directory(Gio.FileMonitorFlags.WATCH_MOVES, None)
            self.monitor.connect("changed", lambda _m, f, other, _e: [self.answered(x.get_basename()) for x in (f, other) if x])

    def answered(self, name):
        if not name.startswith(ANSWER + self.me + "-"):
            return
        nid, path = int(name.rsplit("-", 1)[1]), os.path.join(SPOOL, name)
        try:
            with open(path, encoding="utf-8") as f:
                n, _, reply = f.read(4096).partition("\n")
                n = int(n or 0)
            os.unlink(path)
        except (OSError, ValueError):
            return
        keys = self.asked.pop(nid, [])
        if 0 < n <= len(keys):
            if keys[n - 1] != "inline-reply":
                self.ActionInvoked(nid, keys[n - 1])
            elif reply.strip():
                self.NotificationReplied(nid, reply.strip())
        self.NotificationClosed(nid, 2)

    @dbus.service.method(NAME, in_signature="susssasa{sv}i", out_signature="u")
    def Notify(self, app_name, replaces_id, app_icon, summary, body, actions, hints, timeout):
        nid = int(replaces_id) or self.next_id
        if not replaces_id:
            self.next_id += 1
        # transient ones (progress, volume pop-ups) are not worth an alert
        if not hints.get("transient", False) and (summary or body):
            try:
                app = app_name or hints.get("desktop-entry", "")
                choice = buttons(list(actions), app)
                if choice:
                    self.asked[nid] = [k for k, _ in choice]
                    self.watch()
                spool(line(app, summary, body, f"{self.me}-{nid}", [t for _, t in choice]))
            except OSError as e:
                print(f"notifyd: {e}", file=sys.stderr)
        return dbus.UInt32(nid)

    @dbus.service.method(NAME, in_signature="u", out_signature="")
    def CloseNotification(self, nid):
        self.asked.pop(int(nid), None)
        self.NotificationClosed(nid, 3)

    @dbus.service.method(NAME, in_signature="", out_signature="ssss")
    def GetServerInformation(self):
        return ("EncoreOS", "EncoreOS", "1", "1.2")

    @dbus.service.signal(NAME, signature="uu")
    def NotificationClosed(self, nid, reason):
        pass

    @dbus.service.signal(NAME, signature="us")
    def ActionInvoked(self, nid, key):
        pass

    @dbus.service.signal(NAME, signature="us")
    def NotificationReplied(self, nid, text):
        pass


def main() -> int:
    DBusGMainLoop(set_as_default=True)
    bus = dbus.SessionBus()
    if bus.request_name(NAME, dbus.bus.NAME_FLAG_DO_NOT_QUEUE) != dbus.bus.REQUEST_NAME_REPLY_PRIMARY_OWNER:
        return 0  # someone else shows them
    Server(bus)
    GLib.MainLoop().run()
    return 0


if __name__ == "__main__":
    sys.exit(main())
