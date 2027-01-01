# SPDX-License-Identifier: GPL-2.0-or-later
"""The Linux system for Linux apps: Debian with Flatpak and Flathub.

EncoreOS's own system is small and fixed (Buildroot). Linux apps come from
Flathub, and a shell in the Terminal should be a full Linux system with
apt, so EncoreOS sets up Debian 13 (the linuxcontainers.org image, checked
against its SHA256SUMS) the first time the person asks for a Linux app,
under /var/lib/encoreos/linux-system, and runs everything there with
bubblewrap: as root to install, as the `linux` user to run apps. Wayland
(encore-ws), sound (PipeWire) and the GPU are shared with it, and the
Linux user's home is /var/lib/encoreos/linux-home.

    python3 -m encoreos.linuxsystem setup          # once; idempotent
    python3 -m encoreos.linuxsystem install APP_ID # Flathub app (sets up first)
    python3 -m encoreos.linuxsystem remove APP_ID
    python3 -m encoreos.linuxsystem search WORDS   # Flathub, one line per app
    python3 -m encoreos.linuxsystem status
    python3 -m encoreos.linuxsystem size           # "SET_UP BYTES" (1 or 0)
    python3 -m encoreos.linuxsystem remove-system  # Debian and every app; the Linux home stays

Progress goes to status.json for encored (linux.install_status).
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import subprocess
import sys
import time
import urllib.request

ROOT = os.environ.get("ENCOREOS_LINUX_SYSTEM", "/var/lib/encoreos/linux-system")
HOME = os.environ.get("ENCOREOS_LINUX_HOME", "/var/lib/encoreos/linux-home")
STATE = os.environ.get("ENCOREOS_LINUX_STATE", "/var/lib/encoreos/linux-system.status.json")
IMAGES = "https://images.linuxcontainers.org"
RELEASE = ("debian", "trixie")
FLATHUB_REPO = "https://dl.flathub.org/repo/flathub.flatpakrepo"
FLATHUB_SEARCH = "https://flathub.org/api/v2/search"
APP_ID = re.compile(r"^[A-Za-z][A-Za-z0-9_-]*(\.[A-Za-z0-9_-]+){2,}$")
UA = "EncoreOS (https://github.com/Techniix/EncoreOS)"


def status(state: str, percent: int = 0, message: str = "", app: str = "") -> None:
    os.makedirs(os.path.dirname(STATE), exist_ok=True)
    tmp = STATE + ".tmp"
    with open(tmp, "w") as f:
        json.dump({"state": state, "percent": percent, "message": message, "app": app,
                   "time": int(time.time())}, f)
    os.replace(tmp, STATE)


def read_status() -> dict:
    try:
        with open(STATE) as f:
            return json.load(f)
    except (OSError, ValueError):
        return {"state": "none", "percent": 0, "message": "", "app": ""}


def _get(url: str, data: bytes | None = None, timeout: float = 120) -> bytes:
    headers = {"User-Agent": UA}
    if data is not None:
        headers["Content-Type"] = "application/json"
    req = urllib.request.Request(url, data=data, headers=headers)
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read()


def linux_ids() -> tuple[int, int]:
    with open("/etc/passwd") as f:
        for line in f:
            p = line.split(":")
            if p[0] == "linux":
                return int(p[2]), int(p[3])
    return 1000, 1000


def latest_image(index: str, distro: str = RELEASE[0], release: str = RELEASE[1]) -> str:
    """The newest default amd64 image's directory in the image server's
    index (lines: distro;release;arch;variant;build;path)."""
    best = None
    for line in index.splitlines():
        f = line.split(";")
        if len(f) >= 6 and f[:4] == [distro, release, "amd64", "default"]:
            if best is None or f[4] > best[4]:
                best = f
    if not best:
        raise ValueError(f"no {distro} {release} image on {IMAGES}")
    return best[5]


def own_resolv_conf(root: str) -> None:
    """Debian's /etc/resolv.conf is a link to systemd-resolved's file, which
    nobody makes in here; the PC's is mounted over it, and bubblewrap
    mounts over a file but refuses a link."""
    path = os.path.join(root, "etc/resolv.conf")
    if os.path.islink(path) or not os.path.exists(path):
        if os.path.lexists(path):
            os.remove(path)
        open(path, "w").close()


def bwrap(args: list[str], as_root: bool, env: dict | None = None) -> list[str]:
    """A command line running args inside the Linux system. As root it can
    install; as the linux user it runs apps (bubblewrap makes a user
    namespace for it, and Flatpak nests its own sandbox inside)."""
    cmd = ["bwrap", "--bind", ROOT, "/", "--dev-bind", "/dev", "/dev", "--proc", "/proc",
           "--ro-bind", "/sys", "/sys", "--tmpfs", "/tmp",
           # afresh: the linux user cannot create mount points in the system's
           "--tmpfs", "/run", "--dir", "/run/lock",
           "--ro-bind", "/etc/resolv.conf", "/etc/resolv.conf",
           "--bind", HOME, "/home/linux"]
    for shared in ("/run/encoreos-linux", "/run/pipewire", "/run/dbus"):
        if os.path.exists(shared):
            cmd += ["--bind", shared, shared]
    if not as_root:
        cmd += ["--dir", "/run/user/%d" % linux_ids()[0]]
    for k, v in (env or {}).items():
        cmd += ["--setenv", k, v]
    return cmd + ["--"] + args


def _run(args: list[str], as_root: bool = True, progress=None) -> None:
    env = {"PATH": "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin",
           "DEBIAN_FRONTEND": "noninteractive", "LANG": "C.UTF-8", "HOME": "/root"}
    p = subprocess.Popen(bwrap(args, as_root, env), stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         text=True, errors="replace")
    tail = []
    for line in p.stdout:
        tail = (tail + [line.rstrip()])[-20:]
        if progress:
            progress(line)
    if p.wait() != 0:
        raise RuntimeError("; ".join(t for t in tail if t)[-300:] or f"{args[0]} failed")


def is_set_up() -> bool:
    return os.path.exists(os.path.join(ROOT, "etc/encoreos-linux-system"))


def free_bytes(path: str) -> int:
    st = os.statvfs(path)
    return st.f_bavail * st.f_frsize


def setup() -> None:
    if is_set_up():
        return
    os.makedirs(os.path.dirname(ROOT), exist_ok=True)
    # Debian, Flatpak and a first app's runtime need about 3 GB; on a live
    # start without EncoreOS installed this is the PC's memory
    if free_bytes(os.path.dirname(ROOT)) < 3 * 1024 ** 3:
        raise RuntimeError("there is not enough free space for the Linux system (about 3 GB)")
    os.makedirs(HOME, exist_ok=True)
    uid, gid = linux_ids()
    os.chown(HOME, uid, gid)
    status("setting-up", 2, "Getting the Linux system (Debian 13, about 120 MB)")
    path = latest_image(_get(f"{IMAGES}/meta/1.0/index-system").decode())
    sums = _get(f"{IMAGES}{path}SHA256SUMS").decode()
    want = next((ln.split()[0] for ln in sums.splitlines() if ln.endswith("rootfs.tar.xz")), None)
    if not want:
        raise ValueError("the image has no checksum")
    tarball = ROOT + ".tar.xz"
    os.makedirs(os.path.dirname(ROOT), exist_ok=True)
    req = urllib.request.Request(f"{IMAGES}{path}rootfs.tar.xz", headers={"User-Agent": UA})
    h = hashlib.sha256()
    with urllib.request.urlopen(req, timeout=120) as r, open(tarball, "wb") as out:
        while chunk := r.read(1 << 20):
            h.update(chunk)
            out.write(chunk)
    if h.hexdigest() != want:
        os.remove(tarball)
        raise ValueError("the Linux system download was damaged; try again")
    status("setting-up", 20, "Unpacking the Linux system")
    tmp = ROOT + ".new"
    subprocess.run(["rm", "-rf", tmp], check=True)
    os.makedirs(tmp)
    subprocess.run(["tar", "-xJf", tarball, "-C", tmp, "--numeric-owner"], check=True)
    os.remove(tarball)
    own_resolv_conf(tmp)
    subprocess.run(["rm", "-rf", ROOT], check=True)
    os.rename(tmp, ROOT)
    # what Debian's tools expect and the container image leaves out
    with open(os.path.join(ROOT, "etc/machine-id"), "w") as f:
        f.write(hashlib.md5(os.urandom(16)).hexdigest() + "\n")
    status("setting-up", 30, "Installing Flatpak in the Linux system")
    _run(["apt-get", "update"])
    _run(["apt-get", "install", "-y", "--no-install-recommends", "flatpak", "ca-certificates",
          "fonts-dejavu-core", "xdg-desktop-portal", "xdg-desktop-portal-gtk", "dbus-user-session",
          "bash-completion", "less", "nano", "sudo", *NOTIFY_PACKAGES],
         progress=lambda ln: None)
    # the Linux user, with the same number as on the PC, so the window
    # server's socket and the home folder are its own
    _run(["sh", "-c", f"getent group linux >/dev/null || groupadd -g {gid} linux; "
                      f"id linux >/dev/null 2>&1 || useradd -u {uid} -g {gid} -d /home/linux -s /bin/bash linux; "
                      "echo 'linux ALL=(ALL) NOPASSWD: ALL' > /etc/sudoers.d/linux; chmod 440 /etc/sudoers.d/linux"])
    _run(["flatpak", "remote-add", "--if-not-exists", "flathub", FLATHUB_REPO])
    set_language()
    add_fonts()
    set_font_size()
    set_theme()
    with open(os.path.join(ROOT, "etc/encoreos-linux-system"), "w") as f:
        f.write("Set up by EncoreOS: Debian 13 with Flatpak and Flathub.\n")
    set_mac_fonts()
    status("ready", 100, "The Linux system is ready.")


def set_language(locale: str | None = None) -> None:
    """Linux apps in the language of the installed Mac OS: the locale is
    generated in the Linux system (Debian's `locales`) and Flatpak fetches
    translations for it. US English needs neither. Idempotent."""
    from . import maclocale
    locale = locale or maclocale.current()
    mark = os.path.join(ROOT, "etc/encoreos-language")
    try:
        with open(mark) as f:
            if f.read().strip() == locale:
                return
    except OSError:
        pass
    if locale == "en_US.UTF-8":
        return
    status("setting-up", 35, "Setting up the Linux system's language")
    _run(["apt-get", "install", "-y", "--no-install-recommends", "locales"], progress=lambda ln: None)
    _run(["sh", "-c", f"grep -qx '{locale} UTF-8' /etc/locale.gen || echo '{locale} UTF-8' >> /etc/locale.gen; locale-gen"])
    _run(["flatpak", "config", "--system", "--set", "languages", maclocale.flatpak_languages(locale)])
    with open(mark, "w") as f:
        f.write(locale + "\n")


THEME = "EncoreOS-Platinum"


def set_theme() -> None:
    """Flatpak apps get the Platinum GTK theme: they may read the Linux
    user's ~/.themes (where the session puts it) and GTK_THEME names it. The
    same for Qt apps with ~/.config/Kvantum. Idempotent; does nothing before
    the session has copied the themes."""
    options = []
    if os.path.isfile(os.path.join(HOME, ".themes", THEME, "gtk-3.0", "gtk.css")):
        options += ["--filesystem=~/.themes:ro", f"--env=GTK_THEME={THEME}"]
    if os.path.isfile(os.path.join(HOME, ".config/Kvantum", THEME, f"{THEME}.svg")):
        options += ["--filesystem=xdg-config/Kvantum:ro", "--env=QT_STYLE_OVERRIDE=kvantum"]
    # the pointers: Flatpak shows ~/.local/share/icons to every app
    if os.path.isfile(os.path.join(HOME, ".local/share/icons/EncoreOS/index.theme")):
        options += ["--env=XCURSOR_THEME=EncoreOS"]
    if options:
        _run(["flatpak", "override", "--system", *options])


KDE_RUNTIME = re.compile(r"org\.kde\.Platform/(\w+/[\w.-]+)$")


def add_qt_style() -> None:
    """The style engine Kvantum for the Qt apps there are: Debian's package
    next to Debian's Qt, and Flathub's add-on for each version of the KDE
    runtime. An app without it keeps its own look, so failing is no error."""
    info = os.path.join(ROOT, "var/lib/dpkg/info")
    have = os.listdir(info) if os.path.isdir(info) else []
    if any(re.match(r"libqt[56]widgets", f) for f in have) and "qt-style-kvantum.list" not in have:
        try:
            _run(["apt-get", "install", "-y", "--no-install-recommends", "qt-style-kvantum"])
        except RuntimeError as e:
            sys.stderr.write(f"linuxsystem: Kvantum: {e}\n")
    # Mac OS's Open and Save dialogs for Debian's Qt apps (linux-run names
    # this platform theme; Flathub's runtimes have it)
    for qt in ("5", "6"):
        portal = f"qt{qt}-xdgdesktopportal-platformtheme"
        if any(re.match(rf"libqt{qt}widgets", f) for f in have) and f"{portal}.list" not in have:
            try:
                _run(["apt-get", "install", "-y", "--no-install-recommends", portal])
            except RuntimeError as e:
                sys.stderr.write(f"linuxsystem: {portal}: {e}\n")
    lines: list[str] = []
    _run(["flatpak", "list", "--system", "--columns=runtime"], progress=lambda ln: lines.append(ln.strip()))
    for version in sorted({m.group(1) for m in map(KDE_RUNTIME.match, lines) if m}):
        try:
            _run(["flatpak", "install", "-y", "--noninteractive", "--system", "--or-update", "flathub",
                  f"runtime/org.kde.KStyle.Kvantum/{version}"])
        except RuntimeError as e:           # not made for every version
            sys.stderr.write(f"linuxsystem: Kvantum for {version}: {e}\n")


# EncoreOS's notification server in each app's D-Bus session (rootfs
# /usr/lib/encoreos/linux/notifyd.py, started by linux-run)
# and xdg-open, which programs call to open a link (links/open-link there);
# GTK 3 programs' own menus for the Mac menu bar (appmenu.py there), with
# gdbus, which waits for it, and the library with which Firefox gives its own
NOTIFY_PACKAGES = ("python3-dbus", "python3-gi", "xdg-utils", "appmenu-gtk3-module", "libglib2.0-bin", "libdbusmenu-gtk3-4")
# Firefox has its menus ready for other menu bars but turned off, and puts its
# tabs and a close button where the title bar would be: the window has Mac
# OS's. As start values only, so about:config still has the last word.
FIREFOX_POLICY = {"policies": {"Preferences": {name: {"Value": value, "Status": "default"} for name, value in (
    ("widget.gtk.global-menu.enabled", True), ("widget.gtk.global-menu.wayland.enabled", True),
    ("browser.tabs.inTitlebar", 0))}}}


def set_firefox_menus() -> None:
    """Somebody's own policies are left alone."""
    path = os.path.join(ROOT, "etc/firefox/policies/policies.json")
    if not os.path.exists(path):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            json.dump(FIREFOX_POLICY, f, indent=2)
            f.write("\n")


# The Mac's system text is Charcoal, 12 pixels high, which is 9 points for
# Linux programs (96 dots per inch). Without the Mac's fonts (macfonts.py)
# they take DejaVu Sans, which is within 2 % of its widths. An override of the desktop's start values: GTK 3 and
# 4 read it themselves, Flatpak apps through the portal; Qt's own is 9 too.
FONT_OVERRIDE = """[org.gnome.desktop.interface]
font-name='Charcoal UI 9'
document-font-name='Geneva 9'
monospace-font-name='Monospace 8'
"""


def set_font_size() -> None:
    d = os.path.join(ROOT, "usr/share/glib-2.0/schemas")
    path = os.path.join(d, "90_encoreos.gschema.override")
    if not os.path.exists(os.path.join(d, "org.gnome.desktop.interface.gschema.xml")):
        return
    try:
        with open(path, encoding="utf-8") as f:
            if f.read() == FONT_OVERRIDE:
                return
    except OSError:
        pass
    with open(path, "w", encoding="utf-8") as f:
        f.write(FONT_OVERRIDE)
    _run(["glib-compile-schemas", "/usr/share/glib-2.0/schemas"])


# The Mac's fonts, which linux-run shows here to every application. Charcoal
# in menus and labels is drawn as Mac OS draws it, every pixel on or off, at
# the one size its letters are spaced for; all else is smoothed. Pages and documents that name no font
# get those they would have on a Mac.
MAC_FONTS = "usr/local/share/fonts/mac-os"
MAC_FONTS_CONF = """<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "fonts.dtd">
<!-- written by EncoreOS (encoreos.linuxsystem) -->
<fontconfig>
  <alias><family>serif</family><prefer><family>Times New Roman</family></prefer></alias>
  <alias><family>sans-serif</family><prefer><family>Arial</family></prefer></alias>
  <alias binding="same"><family>Charcoal UI</family><default><family>DejaVu Sans</family></default></alias>
  <alias binding="same"><family>Geneva</family><default><family>DejaVu Sans</family></default></alias>
  <match target="font">
    <test name="family"><string>Charcoal UI</string></test>
    <test name="pixelsize" compare="more"><double>11.9</double></test>
    <test name="pixelsize" compare="less"><double>12.1</double></test>
    <edit name="antialias" mode="assign"><bool>false</bool></edit>
    <edit name="hinting" mode="assign"><bool>true</bool></edit>
    <edit name="hintstyle" mode="assign"><const>hintfull</const></edit>
  </match>
</fontconfig>
"""

# What Qt programs call the system's own font. Debian's fonts.conf makes it
# "sans-serif" before it reads anything else, as pages on the web say for
# theirs: linux-run puts a copy with this rule at the top in its place.
QT_FONT = """
  <match target="pattern">
    <test name="family"><string>Sans Serif</string></test>
    <edit name="family" mode="assign" binding="strong"><string>Charcoal UI</string></edit>
  </match>
"""


def _write(path: str, text: str) -> None:
    try:
        with open(path, encoding="utf-8") as f:
            if f.read() == text:
                return
    except OSError:
        pass
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)


def set_mac_fonts() -> None:
    """Also for Linux systems set up before. Nothing without one."""
    if not os.path.exists(os.path.join(ROOT, "etc/encoreos-linux-system")):
        return
    os.makedirs(os.path.join(ROOT, MAC_FONTS), exist_ok=True)
    d = os.path.join(ROOT, "etc/fonts/conf.d")
    if not os.path.isdir(d):
        return          # no fontconfig yet: at the next application
    _write(os.path.join(d, "52-encoreos-mac.conf"), MAC_FONTS_CONF)
    with open(os.path.join(ROOT, "etc/fonts/fonts.conf"), encoding="utf-8") as f:
        top, tag, rest = f.read().partition("<fontconfig>")
    if tag:
        _write(os.path.join(ROOT, "etc/fonts/encoreos-fonts.conf"), top + tag + QT_FONT + rest)


def add_notifications() -> None:
    """Linux systems set up before notifications, links and menus came get
    what these need."""
    set_firefox_menus()
    if os.path.exists(os.path.join(ROOT, "usr/lib/python3/dist-packages/dbus/__init__.py")) and \
            os.path.isdir(os.path.join(ROOT, "usr/lib/python3/dist-packages/gi")) and \
            os.path.exists(os.path.join(ROOT, "usr/bin/xdg-open")) and \
            os.path.exists(os.path.join(ROOT, "var/lib/dpkg/info/appmenu-gtk3-module.list")) and \
            any(f.startswith("libdbusmenu-gtk3-4") for f in os.listdir(os.path.join(ROOT, "var/lib/dpkg/info"))):
        return
    _run(["apt-get", "install", "-y", "--no-install-recommends", *NOTIFY_PACKAGES], progress=lambda ln: None)


# Without these, web pages show boxes for emoji and for Chinese, Japanese and
# Korean text, and Arial and Times (Liberation has their widths) look wrong.
FONTS = ("fonts-liberation", "fonts-noto-color-emoji", "fonts-droid-fallback")


def font_packages(locale: str) -> list[str]:
    """The small fallback font covers East Asian text everywhere; a Mac in
    one of those languages gets the full family (57 MB)."""
    return [*FONTS, *(["fonts-noto-cjk"] if locale[:2] in ("ja", "ko", "zh") else [])]


def add_fonts() -> None:
    """The fonts, also for a Linux system set up before they were part of
    it or in another language. Idempotent."""
    from . import maclocale
    missing = [p for p in font_packages(maclocale.current())
               if not os.path.exists(os.path.join(ROOT, "var/lib/dpkg/info", p + ".list"))]
    if missing:
        status("setting-up", 36, "Getting fonts for Linux applications")
        _run(["apt-get", "install", "-y", "--no-install-recommends", *missing], progress=lambda ln: None)


def install(app: str) -> None:
    if not APP_ID.match(app):
        raise ValueError(f"not a Flathub app: {app}")
    setup()
    set_language()  # a system set up before the language was known
    set_theme()
    add_notifications()
    add_fonts()
    set_font_size()
    set_mac_fonts()
    status("installing", 40, f"Installing {app}", app)

    def progress(line: str) -> None:
        m = re.search(r"(\d{1,3})%", line)
        if m:
            status("installing", 40 + int(m.group(1)) * 59 // 100, f"Installing {app}", app)

    _run(["flatpak", "install", "-y", "--noninteractive", "--system", "flathub", app], progress=progress)
    add_qt_style()
    status("installed", 100, f"{app} is installed.", app)


def remove(app: str) -> None:
    if not APP_ID.match(app):
        raise ValueError(f"not a Flathub app: {app}")
    status("removing", 50, f"Removing {app}", app)
    _run(["flatpak", "uninstall", "-y", "--noninteractive", "--system", app])
    status("removed", 100, f"{app} is removed.", app)


def installed() -> list[str]:
    """The Flathub applications that are installed: "ID TAB name". From
    Flatpak's own folders, as starting Flatpak takes a second or more."""
    base = os.path.join(ROOT, "var/lib/flatpak")
    out = []
    try:
        ids = sorted(os.listdir(os.path.join(base, "app")))
    except OSError:
        return []
    for app in filter(APP_ID.match, ids):
        name = app
        try:
            with open(os.path.join(base, "app", app, "current/active/export/share/applications", app + ".desktop"),
                      encoding="utf-8", errors="replace") as f:
                name = next((ln[5:].strip() for ln in f if ln.startswith("Name=")), app) or app
        except OSError:
            pass
        out.append(f"{app}\t{name}")
    return sorted(out, key=lambda ln: ln.split("\t")[1].casefold())


def update() -> None:
    """Everything in the Linux system: Debian's packages (security fixes
    among them, and programs installed with apt), then the Flathub ones."""
    if not is_set_up():
        raise RuntimeError("There are no Linux applications yet.")
    status("updating", 5, "Looking for updates")
    try:
        _run(["apt-get", "update"])
    except RuntimeError as e:
        sys.stderr.write(f"linuxsystem: {e}\n")
        raise RuntimeError("the update servers could not be reached. Check that the PC is connected to the Internet.") from e
    status("updating", 15, "Updating the Linux system")
    done = 0

    def package(line: str) -> None:
        nonlocal done
        if line.startswith(("Unpacking ", "Setting up ")):
            done += 1
            status("updating", min(50, 15 + done), "Updating the Linux system")

    # a configuration file the person changed stays as it is
    _run(["apt-get", "-y", "-o", "Dpkg::Options::=--force-confold", "upgrade"], progress=package)
    _run(["apt-get", "clean"])
    status("updating", 55, "Updating Linux applications")

    def progress(line: str) -> None:
        m = re.search(r"(\d{1,3})%", line)
        if m:
            status("updating", 55 + min(100, int(m.group(1))) * 40 // 100, "Updating Linux applications")

    _run(["flatpak", "update", "-y", "--noninteractive", "--system"], progress=progress)
    set_theme()
    add_qt_style()
    # what no application needs any more
    _run(["flatpak", "uninstall", "--unused", "-y", "--noninteractive", "--system"])
    status("updated", 100, "The Linux applications are up to date.")


def size(root: str | None = None) -> int:
    """Bytes the Linux system takes on disk (allocated blocks, links not
    followed, each file counted once)."""
    root = root or ROOT
    total, seen = 0, set()
    for dirpath, dirnames, filenames in os.walk(root):
        for name in dirnames + filenames:
            try:
                st = os.lstat(os.path.join(dirpath, name))
            except OSError:
                continue
            if (st.st_dev, st.st_ino) in seen:
                continue
            seen.add((st.st_dev, st.st_ino))
            total += getattr(st, "st_blocks", 0) * 512
    return total


def remove_system() -> None:
    """Removes the Linux system: Debian, Flatpak and every app installed
    with Get Linux Apps. The Linux user's home (their files) stays. Linux
    apps that are open are closed first by restarting their window
    server. The next app the person gets sets the system up again."""
    status("removing", 10, "Closing Linux applications")
    subprocess.run(["systemctl", "restart", "encoreos-linux-apps.service"],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
    status("removing", 30, "Removing the Linux system")
    for path in (ROOT + ".new", ROOT + ".tar.xz"):
        subprocess.run(["rm", "-rf", path], check=False)
    if os.path.lexists(ROOT):
        gone = ROOT + ".removing"
        subprocess.run(["rm", "-rf", gone], check=True)
        os.rename(ROOT, gone)       # no half-removed system left looking set up
        subprocess.run(["rm", "-rf", gone], check=True)
    status("removed-system", 100, "The Linux system is removed.")


def search(words: str, limit: int = 30) -> list[str]:
    """Flathub apps for these words: ID TAB name TAB summary."""
    d = json.loads(_get(FLATHUB_SEARCH, json.dumps({"query": words}).encode(), timeout=20))
    out = []
    for hit in d.get("hits", [])[:limit]:
        app, name = hit.get("app_id", ""), hit.get("name", "")
        if hit.get("type") not in (None, "desktop-application", "console-application") or not APP_ID.match(app):
            continue
        clean = lambda s: " ".join(str(s or "").split())  # noqa: E731 - tabs and newlines out
        out.append(f"{app}\t{clean(name)}\t{clean(hit.get('summary'))}")
    return out


def main(argv: list[str]) -> int:
    if not argv or argv[0] not in ("setup", "install", "remove", "search", "status", "size", "remove-system",
                                   "installed", "update"):
        sys.stderr.write(__doc__)
        return 2
    cmd = argv[0]
    try:
        if cmd == "setup":
            setup()
        elif cmd == "install" and len(argv) == 2:
            install(argv[1])
        elif cmd == "remove" and len(argv) == 2:
            remove(argv[1])
        elif cmd == "search":
            print("\n".join(search(" ".join(argv[1:]))))
        elif cmd == "status":
            print(json.dumps(read_status()))
        elif cmd == "size":
            print(f"{int(is_set_up())} {size() if os.path.isdir(ROOT) else 0}")
        elif cmd == "remove-system":
            remove_system()
        elif cmd == "installed":
            print("\n".join(installed()))
        elif cmd == "update":
            update()
        else:
            sys.stderr.write(__doc__)
            return 2
    except Exception as e:  # reported to Mac OS through status.json
        if cmd in ("setup", "install", "remove", "remove-system", "update"):
            app = argv[1] if len(argv) > 1 else ""
            status("failed", 0, f"{e}", app)
        sys.stderr.write(f"linuxsystem: {e}\n")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
