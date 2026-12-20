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
from gi.repository import GLib

NAME = "org.freedesktop.Notifications"
PATH = "/org/freedesktop/Notifications"
SPOOL = os.environ.get("ENCOREOS_NOTIFY_DIR", "/run/encoreos/notify")
MAX = 300  # characters of summary + body kept


def clean(text: str) -> str:
    """Plain text on one line: body markup (<b>, <a href>...) and entities
    removed, whitespace folded."""
    text = re.sub(r"<[^>]{0,200}>", "", str(text))
    for ent, ch in (("&lt;", "<"), ("&gt;", ">"), ("&quot;", '"'), ("&apos;", "'"), ("&amp;", "&")):
        text = text.replace(ent, ch)
    return " ".join(text.split())


def line(app: str, summary: str, body: str) -> str:
    app, summary, body = clean(app)[:64], clean(summary), clean(body)
    if len(summary) + len(body) > MAX:
        body = body[: max(0, MAX - len(summary) - 1)].rstrip() + "\u2026"
    return f"{app}\t{summary}\t{body}\n"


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

    @dbus.service.method(NAME, in_signature="", out_signature="as")
    def GetCapabilities(self):
        return ["body"]

    @dbus.service.method(NAME, in_signature="susssasa{sv}i", out_signature="u")
    def Notify(self, app_name, replaces_id, app_icon, summary, body, actions, hints, timeout):
        nid = int(replaces_id) or self.next_id
        if not replaces_id:
            self.next_id += 1
        # transient ones (progress, volume pop-ups) are not worth an alert
        if not hints.get("transient", False) and (summary or body):
            try:
                spool(line(app_name or hints.get("desktop-entry", ""), summary, body))
            except OSError as e:
                print(f"notifyd: {e}", file=sys.stderr)
        return dbus.UInt32(nid)

    @dbus.service.method(NAME, in_signature="u", out_signature="")
    def CloseNotification(self, nid):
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
