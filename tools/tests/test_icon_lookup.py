"""XDG/Flatpak icon lookup for automatic classic icons (encoreos.icons.lookup)."""

from pathlib import Path

import pytest

PIL = pytest.importorskip("PIL")
from PIL import Image  # noqa: E402

from encoreos.icons import lookup  # noqa: E402
from encoreos.icons.convert import parse_icns  # noqa: E402
from encoreos.icons.generic import generic  # noqa: E402


def _png(path: Path, size: int, colour=(200, 30, 30, 255)) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    Image.new("RGBA", (size, size), colour).save(path)


def _desktop(d: Path, app_id: str, icon: str) -> Path:
    p = d / "applications" / f"{app_id}.desktop"
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(f"[Desktop Entry]\nType=Application\nName=Test\nIcon={icon}\nExec=true\n"
                 "[Desktop Action new]\nIcon=wrong\n")
    return p


def test_data_dirs_order_and_flatpak():
    dirs = lookup.data_dirs({"HOME": "/home/u", "XDG_DATA_DIRS": "/a:/b"})
    assert dirs[:3] == [Path("/home/u/.local/share"), Path("/a"), Path("/b")]
    assert Path("/var/lib/flatpak/exports/share") in dirs
    assert Path("/home/u/.local/share/flatpak/exports/share") in dirs


def test_largest_hicolor_png_wins(tmp_path):
    share = tmp_path / "share"
    _desktop(share, "org.example.App", "org.example.App")
    _png(share / "icons/hicolor/48x48/apps/org.example.App.png", 48)
    _png(share / "icons/hicolor/256x256/apps/org.example.App.png", 256)
    _png(share / "icons/hicolor/64x64@2/apps/org.example.App.png", 64)
    found = lookup.find_icon("org.example.App", [share])
    assert found.parts[-3] == "256x256"


def test_icon_from_desktop_id_uses_main_group(tmp_path):
    share = tmp_path / "share"
    _desktop(share, "org.example.App", "example")
    assert lookup.icon_name(share / "applications/org.example.App.desktop") == "example"


def test_pixmaps_and_absolute_paths(tmp_path):
    share = tmp_path / "share"
    _png(share / "pixmaps/old.png", 32)
    assert lookup.find_icon("old", [share]) == share / "pixmaps/old.png"
    assert lookup.find_icon(str(share / "pixmaps/old.png"), []) == share / "pixmaps/old.png"
    assert lookup.find_icon("missing", [share]) is None


def test_convert_then_cache(tmp_path):
    share, cache = tmp_path / "share", tmp_path / "cache"
    _desktop(share, "org.example.App", "org.example.App")
    _png(share / "icons/hicolor/128x128/apps/org.example.App.png", 128)
    fam, src = lookup.icon_for_app("org.example.App", cache, [share])
    assert src.startswith("converted:")
    assert {"il32", "icl8", "ICN#"} <= set(fam.elements)
    assert len(list(cache.glob("*.icns"))) == 1
    fam2, src2 = lookup.icon_for_app("org.example.App", cache, [share])
    assert src2.startswith("cache:")
    assert fam2.elements == fam.elements
    assert parse_icns(next(cache.glob("*.icns")).read_bytes()) == fam.elements


def test_missing_or_broken_icon_gives_generic(tmp_path):
    share = tmp_path / "share"
    _desktop(share, "a", "nothing-here")
    assert lookup.icon_for_app("a", None, [share])[1] == "generic"
    assert lookup.icon_for_app("not-installed", None, [share])[1] == "generic"
    bad = share / "pixmaps/bad.png"
    bad.parent.mkdir(parents=True, exist_ok=True)
    bad.write_bytes(b"not a png")
    _desktop(share, "b", "bad")
    fam, src = lookup.icon_for_app("b", None, [share])
    assert src == "generic" and fam.elements != generic("application").elements
    plain, _ = lookup.icon_for_app("b", None, [share], linux_badge=False)
    assert plain.elements == generic("application").elements


def test_badge_marks_every_size_and_cache_keys_differ(tmp_path):
    share, cache = tmp_path / "share", tmp_path / "cache"
    _desktop(share, "org.example.App", "org.example.App")
    _png(share / "icons/hicolor/128x128/apps/org.example.App.png", 128, (40, 160, 40, 255))
    badged, _ = lookup.icon_for_app("org.example.App", cache, [share])
    plain, _ = lookup.icon_for_app("org.example.App", cache, [share], linux_badge=False)
    assert len(list(cache.glob("*.icns"))) == 2
    for t in ("ih32", "il32", "is32", "icl8", "ics8", "ICN#", "ics#"):
        assert badged.elements[t] != plain.elements[t], t
