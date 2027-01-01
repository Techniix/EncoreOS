#!/usr/bin/python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""A Linux app's own menus for the Mac menu bar
(docs/design/linux-app-menus.md).

Runs in the session linux-run makes for each app, before the app. It has the
bus name by which programs see that somebody shows their menus
(com.canonical.AppMenu.Registrar), finds what they export (org.gtk.Menus
with org.gtk.Actions: LibreOffice by itself, other GTK 3 programs through
appmenu-gtk-module; com.canonical.dbusmenu: Qt and KDE programs, Firefox),
and gives encored the menu bar as lines:

  menu SERIAL COUNT          then COUNT lines, fields separated by tabs:
  KIND DEPTH FLAGS KEY NUMBER LABEL

KIND is menu (a title, or an item with a submenu: what follows one deeper
is in it), item or line (a separator). FLAGS: d disabled, c checked, r one
of several, h the app's Help menu, a its About item, which comes last and
outside the menus, as it has another place on a Mac. KEY: modifiers (c Control, s Shift, a Alt), ":" and the GDK
name of the key. encored says "look" (Mac OS fetches the menus), "front BUS
PATH [WINDOW]" (which window's are wanted, and where its own actions are) and "choose SERIAL NUMBER".

Needs python3-dbus and python3-gi, as notifyd.py does.
"""
import os
import re
import socket
import sys
import xml.etree.ElementTree as ElementTree

MENUS, ACTIONS = "org.gtk.Menus", "org.gtk.Actions"
DBUSMENU = "com.canonical.dbusmenu"
REGISTRAR, REGISTRAR_PATH = "com.canonical.AppMenu.Registrar", "/com/canonical/AppMenu/Registrar"
SOCKET = os.environ.get("ENCOREOS_MENUS_SOCKET", "/run/encoreos/root/menus")
# what a menu bar of Mac OS can show: hierarchical menus have IDs to 235
SUBMENUS_MAX, ITEMS_MAX, DEPTH_MAX = 200, 2000, 5
# the Help menu and "About App" by their words: programs give no other sign
HELP = {"help", "hilfe", "aide", "ayuda", "aiuto", "ajuda", "hj\u00e4lp", "hj\u00e6lp", "hjelp", "ohje", "pomoc", "n\u00e1pov\u011bda", "?"}
ABOUT = re.compile("(about|\u00fcber|info zu|\u00e0 propos|acerca de|informazioni su|sobre|over|om|tietoja|o programie|o programu)\\b", re.I)
# keys by the names that X gives them
SIGNS = {"plus": "+", "minus": "-", "equal": "=", "comma": ",", "period": ".", "slash": "/", "bracketleft": "[", "bracketright": "]"}
NOT_ABOUT = re.compile(r"\b(qt|kde|plug-?ins?)\W*$", re.I)     # what the program is made of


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


def placed(lines: list) -> list:
    """Marks the Help menu and takes the About item out of it."""
    bar = [i for i, ln in enumerate(lines) if ln.startswith("menu\t0\t")]
    helps = [i for i in bar if lines[i].split("\t")[5].lower() in HELP]
    if len(bar) < 2 or not helps:
        return lines
    at = helps[-1]
    end = next((i for i in bar if i > at), len(lines))
    f = lines[at].split("\t")
    f[2] += "h"
    inside = lines[at + 1:end]
    about = next((ln for ln in inside if ln.startswith("item\t1\t") and ABOUT.match(ln.split("\t")[5])
                  and not NOT_ABOUT.search(ln.split("\t")[5])), None)
    last = []
    if about:
        inside.remove(about)
        a = about.split("\t")
        last = ["\t".join(["item", "0", a[2] + "a", "", a[4], a[5]])]
        # no line at an end, nor two together
        kept = []
        for ln in inside:
            if not (ln.startswith("line\t1\t") and (not kept or kept[-1] == ln)):
                kept.append(ln)
        while kept and kept[-1].startswith("line\t1\t"):
            kept.pop()
        inside = kept
    if not inside:                      # nothing but About was in it
        return lines[:at] + lines[end:] + last
    return lines[:at] + ["\t".join(f)] + inside + lines[end:] + last


def dbus_menu_bar(layout):
    """The lines of com.canonical.dbusmenu's layout (id, properties,
    children), and the item of each number."""
    lines, chosen, count = [], [], [0]

    def shortcut(p):
        keys = p.get("shortcut") or []
        if len(keys) != 1 or not keys[0]:       # two one after the other: not on a Mac
            return ""
        *mods, name = (str(k) for k in keys[0])
        mods = [{"Control": "c", "Shift": "s", "Alt": "a"}.get(m, "-") for m in mods]
        if "-" in mods or not re.fullmatch(r"[A-Za-z0-9_]+", name):
            return ""
        return "".join(c for c in "csa" if c in mods) + ":" + SIGNS.get(name, name.lower() if len(name) == 1 else name)

    def walk(node, depth):
        for number, p, below in node[2]:
            if not p.get("visible", True) or len(lines) >= ITEMS_MAX:
                continue
            if p.get("type") == "separator":
                if depth and lines and lines[-1].startswith(("item", "menu")) and lines[-1].split("\t")[1] >= str(depth):
                    lines.append(f"line\t{depth}\t\t\t\t")
                continue
            text = label(p.get("label", ""))
            if not text:
                continue
            off = "" if p.get("enabled", True) else "d"
            if below or p.get("children-display") == "submenu":
                count[0] += 1
                if count[0] > SUBMENUS_MAX or depth >= DEPTH_MAX:
                    continue
                at = len(lines)
                lines.append("")
                walk((number, p, below), depth + 1)
                while len(lines) > at + 1 and lines[-1] == f"line\t{depth + 1}\t\t\t\t":
                    lines.pop()
                lines[at] = f"menu\t{depth}\t{'d' if len(lines) == at + 1 else off}\t\t\t{text}"
            elif depth:
                flags = off + ("c" if p.get("toggle-state") == 1 and p.get("toggle-type") else "")
                flags += "r" if p.get("toggle-type") == "radio" else ""
                lines.append(f"item\t{depth}\t{flags}\t{shortcut(p)}\t{len(chosen)}\t{text}")
                chosen.append(number)

    walk(layout, 0)
    return placed(lines), chosen


def menu_bar(menus: dict, actions: dict):
    """The lines, and the (action, target) of each number. menus: (group,
    menu) to its items; actions: name to (enabled, parameter type, state)."""
    lines, chosen, count = [], [], [0]

    def state(item):
        """The action's name on the bus, and the flags."""
        name = str(item.get("action", ""))
        # a GtkApplication's window has its own ("win."), kept by full name
        a = name if name in actions else name.split(".", 1)[-1]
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
    return placed(lines), chosen


def titles(lines) -> int:
    return sum(ln.startswith("menu\t0\t") for ln in lines)


class Window:
    """What one of the app's windows exports, kept up to date by signals."""

    def __init__(self, menus, actions, actions_path, window_path=None, window_actions=None):
        self.menus, self.actions, self.actions_path = menus, actions, actions_path
        # GtkApplication: the menus are the application's, and some of what
        # they do ("win.NAME") is the window's that is in front
        self.window_path, self.window_actions = window_path, window_actions or {}

    def bar(self):
        """The lines, and for each number (path, action, target)."""
        own = {"win." + k: v for k, v in self.window_actions.items()}
        lines, chosen = menu_bar(self.menus, {**self.actions, **own} if own else self.actions)
        return lines, [(self.window_path, a[4:], t) if a in own else (self.actions_path, a, t) for a, t in chosen]

    def menus_changed(self, changes):
        """org.gtk.Menus.Changed: in a menu, from a place, so many items out
        and these in. True if there are menus we have not read yet."""
        for group, menu, at, out, items in changes:
            have = self.menus.setdefault((int(group), int(menu)), [])
            have[int(at):int(at) + int(out)] = [plain(i) for i in items]
        groups = {g for g, _ in self.menus}
        return any(int(i[k][0]) not in groups for *_, items in changes for i in map(plain, items)
                   for k in (":section", ":submenu") if k in i)

    def actions_changed(self, gone, enabled, states, new, path=None):
        actions = self.window_actions if path and path == self.window_path else self.actions
        for a in gone:
            actions.pop(str(a), None)
        for a, on in enabled.items():
            if str(a) in actions:
                actions[str(a)][0] = bool(on)
        for a, v in states.items():
            if str(a) in actions:
                actions[str(a)][2] = [plain(v)]
        for a, v in new.items():
            actions[str(a)] = plain(v)


class DBusMenu:
    """A window of a Qt or KDE program or of Firefox. Its layout is read
    again whenever the program says that it changed."""
    actions_path = None

    def __init__(self, path, layout):
        self.path, self.layout = path, layout

    def bar(self):
        lines, chosen = dbus_menu_bar(self.layout)
        return lines, [(self.path, c, DBUSMENU) for c in chosen]


def the_one(windows: dict, front=None):
    """(name, path, lines, chosen) of the menu bar to show: the front
    window's, if it is known. Otherwise None if there are several: a choice
    must not act on another document."""
    bars = []
    for (name, path), w in windows.items():
        lines, chosen = w.bar()
        if titles(lines) > 1:
            bars.append((name, path, lines, [(name, *c) for c in chosen]))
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
        self.front, self.front_window, self.shown = None, None, None
        # connections by whether they answer: GTK 3 programs have one that
        # never does, and waiting for it held up what the person chose
        self.answers = {}
        self.registered = {}            # X11 window number: (name, path) of its dbusmenu
        self.sock, self.got, self.timer, self.looking = None, b"", None, None
        keys = {"sender_keyword": "sender", "path_keyword": "path"}
        bus.add_signal_receiver(self.on_menus, "Changed", MENUS, **keys)
        bus.add_signal_receiver(self.on_actions, "Changed", ACTIONS, **keys)
        for signal in ("LayoutUpdated", "ItemsPropertiesUpdated"):
            bus.add_signal_receiver(self.on_dbusmenu, signal, DBUSMENU, **keys)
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
            if name == sender and path in (w.actions_path, getattr(w, "window_path", None)):
                w.actions_changed(gone, enabled, states, new, path)
                self.show_soon()

    def on_dbusmenu(self, *_what, sender=None, path=None):
        """Read at once only what Mac OS may be showing; the rest as the
        person goes to it."""
        for k, w in list(self.windows.items()):
            if isinstance(w, DBusMenu) and k[1] == path and (k[0] == sender or not k[0].startswith(":")):
                w.stale = True
                self.show_soon()

    def register(self, window, name, path):
        self.registered[int(window)] = (str(name), str(path))
        self.look_soon(300)             # it is filled after this

    def unregister(self, window, name):
        if self.registered.get(int(window), ("",))[0] == name:
            del self.registered[int(window)]
            self.look_soon(300)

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

    def read_dbusmenu(self, name, path, fill=False):
        """fill: have the program fill menus that it makes as they open."""
        import dbus
        o = dbus.Interface(self.bus.get_object(name, path, introspect=False), DBUSMENU)
        get = lambda: plain(o.GetLayout(dbus.Int32(0), dbus.Int32(-1), dbus.Array([], signature="s"), timeout=5)[1])
        try:
            layout = get()
            if fill:
                tops = [dbus.Int32(c[0]) for c in layout[2]]
                for i in tops:
                    o.AboutToShow(i, timeout=5)
                layout = get()
                for i in tops:
                    o.Event(i, "closed", dbus.String("", variant_level=1), dbus.UInt32(0), ignore_reply=True)
            return DBusMenu(path, layout)
        except dbus.DBusException:
            return None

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
            # the actions are beside the menus or, in LibreOffice and
            # GtkApplication programs, above them
            above = path.rsplit("/menus/", 1)[0]
            for p in (path, above):
                a = self.read_actions(name, p)
                if a is None or not a and p != above:       # the GTK module makes an empty one
                    continue
                window = self.app_window(name, path, above) if p != path else None
                return Window(menus, a, p, window, self.read_actions(name, window) if window else None)
        except dbus.DBusException:
            pass
        return None

    def greet(self, name):
        """Looks at a connection as soon as it has answered once."""
        self.answers[name] = False

        def yes(_xml):
            if name in self.answers:
                self.answers[name] = True
                self.look_soon(20)
        self.bus.get_object(name, "/", introspect=False).Introspect(
            dbus_interface="org.freedesktop.DBus.Introspectable", timeout=60, reply_handler=yes, error_handler=lambda _e: None)

    def read_actions(self, name, path):
        import dbus
        try:
            a = dbus.Interface(self.bus.get_object(name, path, introspect=False), ACTIONS).DescribeAll(timeout=5)
        except dbus.DBusException:
            return None
        return {str(k): plain(v) for k, v in a.items()}

    def app_window(self, name, path, app):
        """The path of a GtkApplication's window: the one in front, or the
        only one."""
        if self.front == (name, path) and self.front_window:
            return self.front_window if self.front_window != app else None
        try:
            xml = self.bus.get_object(name, app + "/window", introspect=False).Introspect(
                dbus_interface="org.freedesktop.DBus.Introspectable", timeout=3)
            nodes = [n.get("name") for n in ElementTree.fromstring(xml).findall("node")]
        except Exception:
            return None
        return f"{app}/window/{nodes[0]}" if len(nodes) == 1 else None

    def look(self):
        """Windows that came and went."""
        self.looking = None
        me = self.bus.get_unique_name()
        names = [str(n) for n in self.bus.list_names() if str(n).startswith(":") and str(n) != me]
        self.answers = {n: self.answers.get(n) for n in names}
        for name in [n for n in names if self.answers[n] is None]:
            self.greet(name)
        found = {(name, path) for name in names if self.answers[name] for path in self.find(name, "/")}
        # known by being registered (X11, and Qt), or by the window server
        listed = set(self.registered.values()) | ({self.front} if self.front and self.front[0] != "x11" else set())
        listed -= found
        self.windows = {k: w for k, w in self.windows.items() if k in found}
        for k in sorted(listed):
            w = self.read_dbusmenu(*k, fill=True)
            if w:
                self.windows[k] = w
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
        for k, w in list(self.windows.items()):
            if getattr(w, "stale", False):
                self.windows[k] = self.read_dbusmenu(*k) or w
        front = self.front
        if front and front[0] == "x11":                 # "x11 /WINDOW"
            front = self.registered.get(int(front[1][1:]) if front[1][1:].isdigit() else 0)
        bar = the_one(self.windows, front)
        lines, shown = (bar[2], bar[:2]) if bar else ([], None)
        # the same words in another window are other menus
        # None at first is told, too: encored says which window is in front
        # only once it has heard of us, and that may be all we get to know.
        if (lines, shown) != (self.sent, self.shown):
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
            elif len(w) in (3, 4) and w[0] == "front":
                self.front, self.front_window = (w[1], w[2]), (w[3:] or [None])[0]
                have = self.windows.get(self.front)
                if self.front_window and isinstance(have, Window) and self.front_window not in (have.window_path, have.actions_path):
                    have.window_path = self.front_window        # another window of a GtkApplication
                    have.window_actions = self.read_actions(w[1], self.front_window) or {}
                self.look_soon(1) if self.front not in self.windows and w[1] != "x11" else self.show()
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
        if target == DBUSMENU:
            dbus.Interface(self.bus.get_object(name, path, introspect=False), DBUSMENU).Event(
                dbus.Int32(action), "clicked", dbus.String("", variant_level=1), dbus.UInt32(0), ignore_reply=True)
            return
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


def registrar(out):
    """The registrar, in a process of its own: Qt waits for its answer, and
    the agent may be waiting for Qt at that moment. What is registered goes
    to the agent as lines "+ WINDOW NAME PATH" and "- WINDOW NAME"; "up"
    comes first."""
    import dbus
    import dbus.service
    from dbus.mainloop.glib import DBusGMainLoop
    from gi.repository import GLib

    DBusGMainLoop(set_as_default=True)
    bus, loop, known = dbus.SessionBus(), GLib.MainLoop(), {}

    def say(line):
        try:
            os.write(out, line.encode() + b"\n")
        except OSError:                 # the agent is gone
            loop.quit()

    class Registrar(dbus.service.Object):
        @dbus.service.method(REGISTRAR, in_signature="uo", out_signature="", sender_keyword="sender")
        def RegisterWindow(self, window, path, sender=None):
            known[int(window)] = (str(sender), str(path))
            say(f"+ {int(window)} {sender} {path}")

        @dbus.service.method(REGISTRAR, in_signature="u", out_signature="", sender_keyword="sender")
        def UnregisterWindow(self, window, sender=None):
            if known.get(int(window), ("",))[0] == sender:
                del known[int(window)]
                say(f"- {int(window)} {sender}")

        @dbus.service.method(REGISTRAR, in_signature="u", out_signature="so")
        def GetMenuForWindow(self, window):
            return known.get(int(window), ("", "/"))

        @dbus.service.method(REGISTRAR, in_signature="", out_signature="a(uso)")
        def GetMenus(self):
            return dbus.Array([(w, *k) for w, k in known.items()], signature="(uso)")

    keep = Registrar(bus, REGISTRAR_PATH)
    if bus.request_name(REGISTRAR, dbus.bus.NAME_FLAG_DO_NOT_QUEUE) != dbus.bus.REQUEST_NAME_REPLY_PRIMARY_OWNER:
        return                          # the app came into a session that has one
    say("up")
    bus.add_signal_receiver(loop.quit, "Disconnected", "org.freedesktop.DBus.Local")
    loop.run()
    del keep


def main():
    here, out = os.pipe()
    if os.fork() == 0:
        os.close(here)
        registrar(out)
        os._exit(0)
    os.close(out)
    if os.read(here, 3) != b"up\n":
        return 0

    import dbus
    from dbus.mainloop.glib import DBusGMainLoop
    from gi.repository import GLib

    DBusGMainLoop(set_as_default=True)
    bus, loop = dbus.SessionBus(), GLib.MainLoop()
    agent = Agent(bus, GLib, os.environ.get("ENCOREOS_APP", ""))
    got = [b""]

    def hear(_fd, _what):
        more = os.read(here, 4096)
        if not more:
            loop.quit()
            return False
        *lines, got[0] = (got[0] + more).split(b"\n")
        for ln in lines:
            sign, window, name, *path = ln.decode("utf-8", "replace").split(" ")
            agent.register(window, name, path[0]) if sign == "+" else agent.unregister(window, name)
        return True

    GLib.io_add_watch(here, GLib.IO_IN | GLib.IO_HUP, hear)
    bus.add_signal_receiver(loop.quit, "Disconnected", "org.freedesktop.DBus.Local")
    loop.run()
    return 0


if __name__ == "__main__":
    sys.exit(main())
