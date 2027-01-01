# SPDX-License-Identifier: GPL-2.0-or-later
"""The Mac's fonts for Linux applications, with a font made here."""
import os
import struct

import pytest

from encoreos import linuxsystem, macfonts
from encoreos.mac.rsrc import build_resource_fork

from hfsplus_writer import Entry, build_image

GLYPHS = 5


def sfnt(codes=None, extra=None):
    """Five empty glyphs; codes: Mac character to glyph."""
    codes = codes or {0x20: 1, 0x41: 2, 0x8E: 3}
    cmap = struct.pack(">HHHHI", 0, 1, 1, 0, 12) + struct.pack(">HHH", 0, 262, 0) + bytes(codes.get(c, 0) for c in range(256))
    row = bytes([12, 9]) + bytes([0, 3, 7, 8, 9])
    t = {
        "head": struct.pack(">IIIIHH", 0x10000, 0x10000, 0, 0x5F0F3CF5, 0, 1200) + b"\0" * 34,
        "hhea": struct.pack(">Ihhh", 0x10000, 900, -300, 0) + b"\0" * 24 + struct.pack(">H", 2),
        "maxp": struct.pack(">IH", 0x10000, GLYPHS) + b"\0" * 26,
        "hmtx": struct.pack(">HhHh", 500, 1, 620, 2) + struct.pack(">hhh", 3, 4, 5),
        "loca": b"\0" * (2 * (GLYPHS + 1)), "glyf": b"\0" * 4, "cmap": cmap,
        "hdmx": struct.pack(">HHI", 0, 1, 8) + row + b"\0", "mort": b"swashes!",
        **(extra or {}),
    }
    return macfonts.build(t)


def fond(*faces):
    """A family's record: (size, face, resource)."""
    return b"\0" * 52 + struct.pack(">h", len(faces) - 1) + b"".join(struct.pack(">hhh", *f) for f in faces)


def unicode_of(font):
    cmap = macfonts.tables(font)["cmap"]
    for i in range(struct.unpack_from(">H", cmap, 2)[0]):
        platform, enc, at = struct.unpack_from(">HHI", cmap, 4 + 8 * i)
        if platform == 3:
            return enc, macfonts._format4(cmap[at:])
    return None


def test_characters_names_and_weight():
    font = macfonts.convert(sfnt(), "Charcoal", 1)
    t = macfonts.tables(font)
    assert unicode_of(font) == (1, {0x20: 1, 0xA0: 1, 0x41: 2, 0xE9: 3})         # é is 8E on a Mac
    assert "mort" not in t and "Charcoal Bold".encode("utf-16-be") in t["name"]
    assert struct.unpack_from(">H", t["OS/2"], 4)[0] == 700 and len(t["OS/2"]) == 78
    assert struct.unpack_from(">H", t["head"], 44)[0] & 3 == 1
    assert macfonts._sum(font) == 0xB1B0AFBA            # the whole file's checksum
    # the Mac's own characters are still found
    assert macfonts.mac_map(t["cmap"]) == {0x20: 1, 0x41: 2, 0x8E: 3}


def test_widths_of_the_screen():
    font = macfonts.for_screen(macfonts.convert(sfnt(), "Charcoal", 0), "Charcoal UI", 12)
    t = macfonts.tables(font)
    assert struct.unpack_from(">H", t["hhea"], 34)[0] == GLYPHS and "hdmx" not in t
    assert [struct.unpack_from(">Hh", t["hmtx"], 4 * g) for g in range(GLYPHS)] == [(0, 1), (300, 2), (700, 3), (800, 4), (900, 5)]
    with pytest.raises(macfonts.FontError):
        macfonts.for_screen(macfonts.convert(sfnt(), "Charcoal", 0), "Charcoal UI", 13)


def test_others():
    assert unicode_of(macfonts.convert(sfnt(), "Symbol", 0))[0] == 0
    assert unicode_of(macfonts.convert(sfnt({0x80: 2}), "Kiev", 0, 7))[1] == {0x410: 2}
    for bad in (b"", b"OTTO" + b"\0" * 20, sfnt()[:60]):
        with pytest.raises((macfonts.FontError, struct.error)):
            macfonts.convert(bad, "x", 0)
    with pytest.raises(macfonts.FontError):
        macfonts.convert(sfnt(), "Osaka", 0, 1)
    assert [macfonts.script_of(n) for n in (3, 16383, 16384, 16896)] == [0, 0, 1, 2]


def test_follows_the_fonts_folder(tmp_path, monkeypatch):
    monkeypatch.setattr(linuxsystem, "ROOT", str(tmp_path / "no-linux"))
    suitcase = build_resource_fork([("FOND", 2002, "Charcoal", fond((0, 0, 9), (12, 0, 77), (0, 1, 10))),
                                    ("sfnt", 9, None, sfnt()), ("sfnt", 10, None, sfnt())])
    broken = build_resource_fork([("FOND", 5, "Broken", fond((0, 0, 9))), ("sfnt", 9, None, b"nothing")])
    base = [Entry("Systemordner", True), Entry("Systemordner:Zeichens", True), Entry("Systemordner:Other", True),
            Entry("Systemordner:Zeichens:Broken", ftype=b"FFIL", creator=b"DMOV", rsrc=broken)]

    def disk(entries):
        (tmp_path / "d.img").write_bytes(build_image("HD", entries, blessed="Systemordner"))
    disk(base + [Entry("Systemordner:Zeichens:Charcoal", ftype=b"FFIL", creator=b"DMOV", rsrc=suitcase)])
    out = tmp_path / "fonts"
    assert macfonts.update(tmp_path / "d.img", out) == 3
    there = out.stat().st_ino
    assert sorted(os.listdir(out)) == [".made", "Charcoal Bold.ttf", "Charcoal Regular.ttf", "Charcoal UI.ttf"]
    assert macfonts.update(tmp_path / "d.img", out) is None
    disk(base)
    assert macfonts.update(tmp_path / "d.img", out) == 0
    assert os.listdir(out) == [".made"] and out.stat().st_ino == there         # applications have it mounted


def test_set_up_in_the_linux_system(tmp_path, monkeypatch):
    monkeypatch.setattr(linuxsystem, "ROOT", str(tmp_path))
    linuxsystem.set_mac_fonts()
    assert not os.listdir(tmp_path)
    (tmp_path / "etc/fonts/conf.d").mkdir(parents=True)
    (tmp_path / "etc/encoreos-linux-system").write_text("")
    (tmp_path / "etc/fonts/fonts.conf").write_text("<?xml?>\n<fontconfig>\n <dir/>\n</fontconfig>\n")
    linuxsystem.set_mac_fonts()
    assert (tmp_path / linuxsystem.MAC_FONTS).is_dir()
    text = (tmp_path / "etc/fonts/encoreos-fonts.conf").read_text()
    assert text.index("Sans Serif") < text.index("<dir/>") and text.endswith("</fontconfig>\n")
    assert (tmp_path / "etc/fonts/fonts.conf").read_text().count("Serif") == 0
