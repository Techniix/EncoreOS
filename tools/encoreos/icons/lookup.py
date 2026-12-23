"""Find a Linux application's own icon and turn it into a classic icon family.

This is the part of the automatic conversion that does not depend on the
Encore Bridge: given an app's .desktop file (or its desktop ID, such as
``org.gnome.Calculator``), find the icon the app ships, the way a Linux
desktop would, convert it with :mod:`.convert`, and cache the result.  If
the app has no usable icon, the EncoreOS generic application icon is used,
so the app's original artwork is never what the user sees.

Lookup order, following the freedesktop.org Icon Theme and Desktop Entry
specifications (simplified: EncoreOS only needs the best large icon, not
theme inheritance or per-size directories matching a requested size):

1. ``Icon=`` is an absolute path: use that file.
2. Otherwise search each data directory (``$XDG_DATA_HOME``,
   ``$XDG_DATA_DIRS``, then the Flatpak export directories) under
   ``icons/hicolor``: a scalable SVG first, else the largest PNG.
3. Then ``pixmaps/NAME.{png,svg,xpm}`` in each data directory.

The cache is keyed by a hash of the icon file's bytes and
``CONVERTER_VERSION``, so a changed icon or a changed converter gives a new
entry and an unchanged app is never converted twice.
"""

from __future__ import annotations

import configparser
import hashlib
import os
import re
from pathlib import Path

from .convert import IconFamily, convert, load_source

# Raise when the converter's output changes, so cached icons are redone.
CONVERTER_VERSION = 1

_FLATPAK_EXPORTS = (
    "/var/lib/flatpak/exports/share",
    "~/.local/share/flatpak/exports/share",
)
_LOADABLE = (".png", ".svg", ".ico")


def data_dirs(env: dict[str, str] | None = None) -> list[Path]:
    """The XDG data directories to search, most specific first."""
    env = os.environ if env is None else env
    home = env.get("XDG_DATA_HOME") or os.path.join(env.get("HOME", "~"), ".local/share")
    dirs = [home]
    dirs += (env.get("XDG_DATA_DIRS") or "/usr/local/share:/usr/share").split(":")
    dirs += [d.replace("~", env.get("HOME", "~"), 1) for d in _FLATPAK_EXPORTS]
    seen, out = set(), []
    for d in dirs:
        if d and d not in seen:
            seen.add(d)
            out.append(Path(d))
    return out


def find_desktop_file(app: str, dirs: list[Path]) -> Path | None:
    """A path to a .desktop file, or a desktop ID found under applications/."""
    p = Path(app)
    if p.suffix == ".desktop" and p.is_file():
        return p
    name = app if app.endswith(".desktop") else app + ".desktop"
    for d in dirs:
        cand = d / "applications" / name
        if cand.is_file():
            return cand
    return None


def icon_name(desktop: Path) -> str | None:
    """The Icon= value of a .desktop file's [Desktop Entry] group."""
    cp = configparser.RawConfigParser(interpolation=None, strict=False)
    cp.optionxform = str  # keys are case-sensitive
    try:
        cp.read(desktop, encoding="utf-8")
    except (configparser.Error, UnicodeDecodeError):
        return None
    if not cp.has_section("Desktop Entry"):
        return None
    value = cp.get("Desktop Entry", "Icon", fallback="").strip()
    return value or None


def _png_size(path: Path) -> int:
    """Size from the hicolor directory name ("256x256", "48x48@2")."""
    for part in path.parts:
        m = re.fullmatch(r"(\d+)x\d+(?:@(\d+))?", part)
        if m:
            return int(m.group(1)) * int(m.group(2) or 1)
    return 0


def find_icon(name: str, dirs: list[Path]) -> Path | None:
    """The best file for an icon name, or None."""
    if os.path.isabs(name):
        p = Path(name)
        return p if p.is_file() and p.suffix.lower() in _LOADABLE else None
    best: tuple[int, Path] | None = None
    for d in dirs:
        theme = d / "icons" / "hicolor"
        if theme.is_dir():
            for svg in theme.glob(f"scalable/*/{name}.svg"):
                return svg
            for png in theme.glob(f"*/*/{name}.png"):
                size = _png_size(png.relative_to(theme))
                if best is None or size > best[0]:
                    best = (size, png)
    if best:
        return best[1]
    for d in dirs:
        for ext in (".png", ".svg"):
            p = d / "pixmaps" / (name + ext)
            if p.is_file():
                return p
    return None


def cache_key(icon: Path, linux_badge: bool = True, classic: bool = True) -> str:
    h = hashlib.sha256(icon.read_bytes())
    h.update(b"encoreos-icon-v%d" % CONVERTER_VERSION)
    h.update(b"badge" if linux_badge else b"plain")
    if not classic:
        h.update(b"own")
    return h.hexdigest()[:32]


def icon_for_app(app: str, cache: Path | None = None,
                 dirs: list[Path] | None = None,
                 linux_badge: bool = True, classic: bool = True) -> tuple[IconFamily, str]:
    """A classic icon family for an app, and where it came from.

    linux_badge (default on, owner request) puts the penguin badge on
    every size, the generic icon included, so a Linux app can be told
    from a Mac app in the Finder and the Application menu.

    classic=False keeps the app's artwork as it is.

    The second value is ``"converted:PATH"``, ``"cache:PATH"`` or
    ``"generic"``.  A source icon that cannot be read falls back to the
    generic icon rather than failing: an app must always get a classic icon.
    """
    from .convert import parse_icns
    from .generic import generic

    dirs = data_dirs() if dirs is None else dirs
    desktop = find_desktop_file(app, dirs)
    name = icon_name(desktop) if desktop else None
    icon = find_icon(name, dirs) if name else None
    def fallback() -> tuple[IconFamily, str]:
        fam = generic("application")
        if linux_badge:
            fam = _badge_family(fam)
        return fam, "generic"

    if icon is None:
        return fallback()
    entry = None
    if cache is not None:
        entry = cache / (cache_key(icon, linux_badge, classic) + ".icns")
        if entry.is_file():
            return IconFamily(parse_icns(entry.read_bytes())), f"cache:{icon}"
    try:
        family = convert(load_source(icon), linux_badge, classic)
    except Exception:  # unreadable or unsupported (e.g. SVG without cairosvg)
        return fallback()
    if entry is not None:
        entry.parent.mkdir(parents=True, exist_ok=True)
        tmp = entry.with_suffix(".tmp")
        tmp.write_bytes(family.encode())
        tmp.replace(entry)
    return family, f"converted:{icon}"


def _badge_family(fam: IconFamily) -> IconFamily:
    """Re-encode a family from its 48x48 32-bit image with the badge."""
    from PIL import Image

    from .convert import decode_32bit

    r, g, b = decode_32bit(fam.elements["ih32"], 48)
    a = fam.elements["h8mk"]
    planes = [Image.frombytes("L", (48, 48), x) for x in (r, g, b, a)]
    return convert(Image.merge("RGBA", planes), linux_badge=True)
