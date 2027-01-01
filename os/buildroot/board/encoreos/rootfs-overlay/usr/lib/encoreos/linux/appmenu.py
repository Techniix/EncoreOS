#!/usr/bin/python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""A Linux app's own menus for the Mac menu bar
(docs/design/linux-app-menus.md).

Runs in the session linux-run makes for each app, before the app. It has the
bus name by which programs see that somebody shows their menus
(com.canonical.AppMenu.Registrar), finds what they export (org.gtk.Menus
with org.gtk.Actions: LibreOffice by itself, other GTK 3 programs through
appmenu-gtk-module), and gives encored the menu bar as lines:

  menu SERIAL COUNT          then COUNT lines, fields separated by tabs:
  KIND DEPTH FLAGS KEY NUMBER LABEL

KIND is menu (a title, or an item with a submenu: what follows one deeper
is in it), item or line (a separator). FLAGS: d disabled, c checked, r one
of several. KEY: modifiers (c Control, s Shift, a Alt), ":" and the GDK
name of the key. encored says "look" (Mac OS fetches the menus), "front BUS
PATH" (which window's are wanted) and "choose SERIAL NUMBER".

Needs python3-dbus and python3-gi, as notifyd.py does.
"""
import os
import re
import socket
import sys
import xml.etree.ElementTree as ElementTree

MENUS, ACTIONS = "org.gtk.Menus", "org.gtk.Actions"
REGISTRAR, REGISTRAR_PATH = "com.canonical.AppMenu.Registrar", "/com/canonical/AppMenu/Registrar"
SOCKET = os.environ.get("ENCOREOS_MENUS_SOCKET", "/run/encoreos/root/menus")
# what a menu bar of Mac OS can show: hierarchical menus have IDs to 235
SUBMENUS_MAX, ITEMS_MAX, DEPTH_MAX = 200, 2000, 5


def key(accel: str) -> str:
    """"<Primary><Shift>s" as "cs:s"; empty when Mac OS could not show it."""
    mods, name = "", accel
    while m := re.match(r"<([^>]*)>", name):
        mod = {"primary": "c", "control": "c", "ctrl": "c", "shift": "s", "alt": "a", "mod1": "a"}.get(m[1].lower())
        if not mod:
            return ""
        mods, name = mods + mod, name[m.end():]
    return "".join(c for c in "csa" if c in mods) + ":" + name if re.fullmatch(r"[A-Za-z0-9_]+", name) else ""


def label(s: str) -> str:
    """Without the underscore of the mnemonic."""
    return re.sub(r"_(.)", r"\1", str(s)).replace("\t", " ").replace("\n", " ").strip()


def menu_bar(menus: dict, actions: dict):
    """The lines, and the (action, target) of each number. menus: (group,
    menu) to its items; actions: name to (enabled, parameter type, state)."""
    lines, chosen, count = [], [], [0]

    def state(item):
        """The action's name on the bus, and the flags."""
        name = str(item.get("action", ""))
        a = name.split(".", 1)[-1]
        a = a if a in actions else name
        if a not in actions:
            return None, "d" if name else ""
        enabled, _type, now = actions[a]
        flags = "" if enabled else "d"
        if "target" in item:
            flags += ("c" if now and now[0] == item["target"] else "") + "r"
        elif now and now[0] is True:
            flags += "c"
        return a, flags

    def walk(ref, depth, open_):
        """Items of a menu and its sections; a line between sections."""
        for item in menus.get(ref, ()) if ref not in open_ and len(lines) < ITEMS_MAX else ():
            if ":section" in item:
                before = len(lines)
                walk(tuple(item[":section"]), depth, open_ | {ref})
                # "" is the title this is the first section of
                if depth and len(lines) > before and lines[before - 1] and not lines[before - 1].startswith("line"):
                    lines.insert(before, f"line\t{depth}\t\t\t\t")
                continue
            text = label(item.get("label", ""))
            if not text:
                continue
            a, flags = state(item)
            if ":submenu" in item:
                count[0] += 1
                if count[0] > SUBMENUS_MAX or depth >= DEPTH_MAX:
                    continue
                at = len(lines)
                lines.append("")
                walk(tuple(item[":submenu"]), depth + 1, open_ | {ref})
                flags = "d" if len(lines) == at + 1 or a and "d" in flags else ""
                lines[at] = f"menu\t{depth}\t{flags}\t\t\t{text}"
            elif depth:
                lines.append(f"item\t{depth}\t{flags}\t{key(str(item.get('accel', '')))}\t{len(chosen)}\t{text}")
                chosen.append((a, item.get("target")))

    for ref in sorted(menus):
        if menus[ref]:
            walk(ref, 0, frozenset())
            break
    # LibreOffice has its menu bar in there twice
    bar = [i for i, ln in enumerate(lines) if ln.startswith("menu\t0\t")]
    names = [lines[i].split("\t")[5] for i in bar]
    if names[1:] and names[0] in names[1:]:
        lines = lines[:bar[names.index(names[0], 1)]]
    return lines, chosen


def titles(lines) -> int:
    return sum(ln.startswith("menu\t0\t") for ln in lines)


class Window:
    """What one of the app's windows exports, kept up to date by signals."""

    def __init__(self, menus, actions, actions_path):
        self.menus, self.actions, self.actions_path = menus, actions, actions_path

    def menus_changed(self, changes):
        """org.gtk.Menus.Changed: in a menu, from a place, so many items out
        and these in. True if there are menus we have not read yet."""
        for group, menu, at, out, items in changes:
            have = self.menus.setdefault((int(group), int(menu)), [])
            have[int(at):int(at) + int(out)] = [plain(i) for i in items]
        groups = {g for g, _ in self.menus}
        return any(int(i[k][0]) not in groups for *_, items in changes for i in map(plain, items)
                   for k in (":section", ":submenu") if k in i)

    def actions_changed(self, gone, enabled, states, new):
        for a in gone:
            self.actions.pop(str(a), None)
        for a, on in enabled.items():
            if str(a) in self.actions:
                self.actions[str(a)][0] = bool(on)
        for a, v in states.items():
            if str(a) in self.actions:
                self.actions[str(a)][2] = [plain(v)]
        for a, v in new.items():
            self.actions[str(a)] = plain(v)


def the_one(windows: dict, front=None):
    """(name, path, lines, chosen) of the menu bar to show: the front
    window's, if it is known. Otherwise None if there are several: a choice
    must not act on another document."""
    bars = []
    for (name, path), w in windows.items():
        lines, chosen = menu_bar(w.menus, w.actions)
        if titles(lines) > 1:
            bars.append((name, path, lines, [(name, w.actions_path, *c) for c in chosen]))
            if (name, path) == front:
                return bars[-1]
    # LibreOffice's own, rather than what the GTK module makes of its windows
    own = [b for b in bars if not b[1].startswith("/org/appmenu/")]
    bars = own or bars
    return bars[0] if len(bars) == 1 else None


class Agent:
    """Everything that needs the bus."""

    def __init__(self, bus, glib, app):
        self.bus, self.glib, self.app = bus, glib, app
        self.windows, self.sent, self.serial, self.choices = {}, None, 0, {}
        self.front, self.shown = None, None
        self.sock, self.got, self.timer, self.looking = None, b"", None, None
        keys = {"sender_keyword": "sender", "path_keyword": "path"}
        bus.add_signal_receiver(self.on_menus, "Changed", MENUS, **keys)
        bus.add_signal_receiver(self.on_actions, "Changed", ACTIONS, **keys)
        # the app's first windows
        for ms in (1000, 3000, 6000, 12000, 25000):
            glib.timeout_add(ms, self.look)

    def on_menus(self, changes, sender=None, path=None):
        w = self.windows.get((str(sender), str(path)))
        if w and w.menus_changed(changes):
            del self.windows[(str(sender), str(path))]      # read anew
            self.look_soon()
        elif w:
            self.show_soon()

    def on_actions(self, gone, enabled, states, new, sender=None, path=None):
        for (name, _), w in self.windows.items():
            if name == sender and w.actions_path == path:
                w.actions_changed(gone, enabled, states, new)
                self.show_soon()

    def show_soon(self):
        """LibreOffice's states change with the cursor: not each time."""
        self.timer = self.timer or self.glib.timeout_add(700, self.show)

    def look_soon(self, ms=100):
        self.looking = self.looking or self.glib.timeout_add(ms, self.look)

    def find(self, name, path, depth=0):
        """Paths with menus below this one."""
        try:
            xml = self.bus.get_object(name, path, introspect=False).Introspect(
                dbus_interface="org.freedesktop.DBus.Introspectable", timeout=3)
            tree = ElementTree.fromstring(xml)
        except Exception:
            return
        if any(i.get("name") == MENUS for i in tree.findall("interface")):
            yield path
        for n in tree.findall("node") if depth < 8 else ():
            yield from self.find(name, path.rstrip("/") + "/" + n.get("name"), depth + 1)

    def read(self, name, path):
        import dbus
        o = dbus.Interface(self.bus.get_object(name, path, introspect=False), MENUS)
        menus, asked, todo = {}, set(), {0}
        try:
            while todo and len(asked) < 1000:
                asked |= todo
                # which also has the changes of these sent to us
                rows = o.Start([dbus.UInt32(g) for g in sorted(todo)], timeout=5)
                menus.update({(int(g), int(m)): [plain(i) for i in items] for g, m, items in rows})
                todo = {int(i[k][0]) for items in menus.values() for i in items for k in (":section", ":submenu") if k in i} - asked
            # the actions are beside the menus or, in LibreOffice, above them
            for p in (path, path.rsplit("/menus/", 1)[0]):
                try:
                    a = dbus.Interface(self.bus.get_object(name, p, introspect=False), ACTIONS).DescribeAll(timeout=5)
                    return Window(menus, {str(k): plain(v) for k, v in a.items()}, p)
                except dbus.DBusException:
                    continue
        except dbus.DBusException:
            pass
        return None

    def look(self):
        """Windows that came and went."""
        self.looking = None
        me = self.bus.get_unique_name()
        found = {(name, path) for name in [str(n) for n in self.bus.list_names() if str(n).startswith(":") and str(n) != me]
                 for path in self.find(name, "/")}
        self.windows = {k: w for k, w in self.windows.items() if k in found}
        for k in sorted(found - set(self.windows)):
            w = self.read(*k)
            if w:
                self.windows[k] = w
        self.show()
        return False

    def show(self):
        if self.timer:
            self.glib.source_remove(self.timer)
            self.timer = None
        bar = the_one(self.windows, self.front)
        lines, shown = (bar[2], bar[:2]) if bar else ([], None)
        # the same words in another window are other menus
        if (lines, shown) != (self.sent, self.shown) and (lines or self.sent):
            self.shown = shown
            self.serial += 1
            self.sent = lines
            self.choices = {s: c for s, c in self.choices.items() if s > self.serial - 20}
            self.choices[self.serial] = bar[3] if bar else []
            self.tell()
        return False

    def tell(self):
        if self.sent is None or not self.connect():
            return
        data = f"menu {self.serial} {len(self.sent)}\n" + "".join(ln + "\n" for ln in self.sent)
        try:
            self.sock.sendall(data.encode())
        except OSError:
            self.lost()

    def connect(self):
        if self.sock:
            return True
        s = socket.socket(socket.AF_UNIX)
        try:
            s.connect(SOCKET)
            s.sendall(f"app {self.app}\n".encode())
        except OSError:
            s.close()
            self.glib.timeout_add_seconds(5, lambda: self.tell() or False)
            return False
        self.sock = s
        self.glib.io_add_watch(s.fileno(), self.glib.IO_IN | self.glib.IO_HUP, self.hear)
        return True

    def lost(self):
        """encored is started again: it gets the menus anew."""
        if self.sock:
            self.sock.close()
            self.sock = None
            self.glib.timeout_add_seconds(2, lambda: self.tell() or False)

    def hear(self, _fd, _what):
        try:
            more = self.sock.recv(4096) if self.sock else b""
        except OSError:
            more = b""
        if not more:
            self.lost()
            return False
        self.got += more
        while b"\n" in self.got:
            line, self.got = self.got.split(b"\n", 1)
            w = line.decode("utf-8", "replace").split()
            if w == ["look"]:
                self.look_soon()
            elif len(w) == 3 and w[0] == "front":
                self.front = (w[1], w[2])
                self.look_soon(1) if self.front not in self.windows else self.show()
            elif len(w) == 3 and w[0] == "choose" and w[1].isdigit() and w[2].isdigit():
                self.choose(int(w[1]), int(w[2]))
        return True

    def choose(self, serial, number):
        import dbus
        c = self.choices.get(serial, [])
        if number >= len(c) or not c[number][2]:
            return
        name, path, action, target = c[number]
        if serial != self.serial and self.shown and self.choices[self.serial] and path != self.choices[self.serial][0][1]:
            return                          # another window is in front by now
        args = dbus.Array([] if target is None else [target], signature="v")
        dbus.Interface(self.bus.get_object(name, path, introspect=False), ACTIONS).Activate(
            action, args, dbus.Dictionary({}, signature="sv"), ignore_reply=True)


def plain(v):
    if type(v).__name__ == "Boolean":       # dbus's, which is an int
        return bool(v)
    if isinstance(v, dict):
        return {str(k): plain(x) for k, x in v.items()}
    if isinstance(v, (list, tuple)):
        return [plain(x) for x in v]
    return v


def main():
    import dbus
    import dbus.service
    from dbus.mainloop.glib import DBusGMainLoop
    from gi.repository import GLib

    class Registrar(dbus.service.Object):
        @dbus.service.method(REGISTRAR, in_signature="uo", out_signature="")
        def RegisterWindow(self, window, path):
            pass

        @dbus.service.method(REGISTRAR, in_signature="u", out_signature="")
        def UnregisterWindow(self, window):
            pass

        @dbus.service.method(REGISTRAR, in_signature="u", out_signature="so")
        def GetMenuForWindow(self, window):
            return "", "/"

        @dbus.service.method(REGISTRAR, in_signature="", out_signature="a(uso)")
        def GetMenus(self):
            return dbus.Array([], signature="(uso)")

    DBusGMainLoop(set_as_default=True)
    bus = dbus.SessionBus()
    if bus.request_name(REGISTRAR, dbus.bus.NAME_FLAG_DO_NOT_QUEUE) != dbus.bus.REQUEST_NAME_REPLY_PRIMARY_OWNER:
        return 0                        # the app came into a session that has one
    loop = GLib.MainLoop()
    keep = Registrar(bus, REGISTRAR_PATH), Agent(bus, GLib, os.environ.get("ENCOREOS_APP", ""))
    bus.add_signal_receiver(loop.quit, "Disconnected", "org.freedesktop.DBus.Local")
    loop.run()
    del keep
    return 0


if __name__ == "__main__":
    sys.exit(main())
