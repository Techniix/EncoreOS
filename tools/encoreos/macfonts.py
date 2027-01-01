# SPDX-License-Identifier: GPL-2.0-or-later
"""The Mac's fonts for Linux applications.

Mac OS 9 keeps TrueType fonts as 'sfnt' resources in suitcases in its Fonts
folder: Charcoal, Geneva, Times, Palatino, and Microsoft's Arial, Verdana,
Georgia and Times New Roman, which documents and web pages of today still
ask for. Before Mac OS starts, the session reads them from the Mac's disk
and writes each as a .ttf file that Linux understands; linux-run shows the
folder to every Linux application as /usr/local/share/fonts/mac-os, where
Flatpak apps see it, too. They stay on this PC, where the person has them
anyway, and follow what is added to or taken from the Fonts folder.

What a Mac font lacks for Linux is made from what it has: a character map
by Unicode from the Mac one, and names and style from its family ('FOND').

    python3 -m encoreos.macfonts DISK OUT_DIR
"""

from __future__ import annotations

import codecs
import os
import re
import shutil
import struct
import sys
from pathlib import Path

from .mac.rsrc import ResourceError, ResourceFork

VERSION = 1             # another one makes all files anew
SUITCASES = ("FFIL", "tfil", "ffil")
NEEDED = {"cmap", "glyf", "head", "hhea", "hmtx", "loca", "maxp"}
# Apple's typography for QuickDraw GX: what Linux does not use, or reads as
# something else (every ligature and swash of Apple Chancery at once)
LEFT_OUT = {"mort", "feat", "just", "opbd", "lcar", "bsln", "trak", "prop", "fmtx", "fdsc", "umif", "evrs", "clas"}
# a Mac script by its number, where a character is one byte
SCRIPTS = {0: "mac_roman", 6: "mac_greek", 7: "mac_cyrillic", 29: "mac_latin2"}
STYLES = {0: "Regular", 1: "Bold", 2: "Italic", 3: "Bold Italic"}
# pictures where letters would be: not to be taken for letters
PICTURES = ("Symbol", "Zapf Dingbats")

# Charcoal for menus, buttons and labels of Linux applications, 12 pixels
# high: letters as far apart as Mac OS sets them at that size
SCREEN = ("Charcoal", "Charcoal UI", 12)


class FontError(ValueError):
    pass


def tables(sfnt: bytes) -> dict[str, bytes]:
    if len(sfnt) < 12 or sfnt[:4] not in (b"\0\1\0\0", b"true"):
        raise FontError("not a TrueType font")
    out = {}
    for i in range(struct.unpack_from(">H", sfnt, 4)[0]):
        tag, _sum, at, size = struct.unpack_from(">4sIII", sfnt, 12 + 16 * i)
        if at + size > len(sfnt):
            raise FontError("a table lies outside the font")
        out[tag.decode("mac_roman")] = sfnt[at:at + size]
    return out


def _sum(data: bytes) -> int:
    data += b"\0" * (-len(data) % 4)
    return sum(struct.unpack(f">{len(data) // 4}I", data)) & 0xFFFFFFFF


def build(t: dict[str, bytes]) -> bytes:
    """A font file of these tables, with its checksums."""
    t = dict(t)
    t["head"] = t["head"][:8] + b"\0\0\0\0" + t["head"][12:]
    n = len(t)
    power = 1 << (n.bit_length() - 1)
    out = struct.pack(">4sHHHH", b"\0\1\0\0", n, power * 16, power.bit_length() - 1, (n - power) * 16)
    at, body, head = 12 + 16 * n, b"", 0
    for tag in sorted(t):
        data = t[tag]
        if tag == "head":
            head = at + len(body)
        out += struct.pack(">4sIII", tag.encode("mac_roman"), _sum(data), at + len(body), len(data))
        body += data + b"\0" * (-len(data) % 4)
    font = bytearray(out + body)
    struct.pack_into(">I", font, head + 8, (0xB1B0AFBA - _sum(bytes(font))) & 0xFFFFFFFF)
    return bytes(font)


def mac_map(cmap: bytes) -> dict[int, int]:
    """Character code to glyph, of the Mac's own character map."""
    for i in range(struct.unpack_from(">H", cmap, 2)[0]):
        platform, _enc, at = struct.unpack_from(">HHI", cmap, 4 + 8 * i)
        if platform != 1:
            continue
        kind = struct.unpack_from(">H", cmap, at)[0]
        if kind == 0:
            return {c: g for c, g in enumerate(cmap[at + 6:at + 262]) if g}
        if kind == 6:
            first, count = struct.unpack_from(">HH", cmap, at + 6)
            glyphs = struct.unpack_from(f">{count}H", cmap, at + 10)
            return {first + k: g for k, g in enumerate(glyphs) if g}
        if kind == 4:
            return _format4(cmap[at:])
    return {}


def _format4(s: bytes) -> dict[int, int]:
    segs = struct.unpack_from(">H", s, 6)[0] // 2
    out = {}
    for i in range(segs):
        end, = struct.unpack_from(">H", s, 14 + 2 * i)
        start, delta, offset = (struct.unpack_from(">H", s, 16 + 2 * (segs * k + i))[0] for k in (1, 2, 3))
        for c in range(start, min(end, 0xFFFE) + 1):
            if offset:
                at = 16 + 2 * (segs * 3 + i) + offset + 2 * (c - start)
                g = struct.unpack_from(">H", s, at)[0] if at + 2 <= len(s) else 0
                g = (g + delta) & 0xFFFF if g else 0
            else:
                g = (c + delta) & 0xFFFF
            if g:
                out[c] = g
    return out


def unicode_map(glyphs: dict[int, int], codec: str | None) -> dict[int, int]:
    """By Unicode; codec None for pictures, which go where Windows' symbol
    fonts have them (U+F000 on)."""
    out = {}
    for c, g in glyphs.items():
        if c > 255 or c < 32 or c == 127:
            continue
        u = 0xF000 + c if codec is None else ord(codecs.decode(bytes([c]), codec, "replace")[0])
        if u != 0xFFFD:
            out[u] = g
    if 0x20 in out:
        out.setdefault(0xA0, out[0x20])
        out.setdefault(0x2011, out.get(0x2D, 0)) if 0x2D in out else None
    return out


def make_cmap(old: bytes, chars: dict[int, int], symbol: bool) -> bytes:
    """The old character map with one for Unicode (format 4) after it."""
    runs: list[list[int]] = []          # start, end, delta
    for u in sorted(chars):
        d = (chars[u] - u) & 0xFFFF
        if runs and runs[-1][1] == u - 1 and runs[-1][2] == d:
            runs[-1][1] = u
        else:
            runs.append([u, u, d])
    runs.append([0xFFFF, 0xFFFF, 1])
    n = len(runs)
    power = 1 << (n.bit_length() - 1)
    body = struct.pack(">HHHH", n * 2, power * 2, power.bit_length() - 1, (n - power) * 2)
    body += struct.pack(f">{n}H", *(r[1] for r in runs)) + b"\0\0"
    body += struct.pack(f">{n}H", *(r[0] for r in runs)) + struct.pack(f">{n}H", *(r[2] for r in runs)) + b"\0\0" * n
    table = struct.pack(">HHH", 4, len(body) + 6, 0) + body
    count = struct.unpack_from(">H", old, 2)[0]
    entries = [struct.unpack_from(">HHI", old, 4 + 8 * i) for i in range(count)]
    old += b"\0" * (-len(old) % 4)
    entries = [(p, e, at + 8) for p, e, at in entries] + [(3, 0 if symbol else 1, len(old) + 8)]
    head = struct.pack(">HH", 0, count + 1) + b"".join(struct.pack(">HHI", *e) for e in sorted(entries))
    return head + old[4 + 8 * count:] + table


def make_names(family: str, style: str) -> bytes:
    full = family if style == "Regular" else f"{family} {style}"
    post = re.sub(r"[^!-~]|[][(){}<>/%]", "", family) + ("" if style == "Regular" else "-" + style.replace(" ", ""))
    heap, records = b"", b""
    for nid, text in ((1, family), (2, style), (3, "Mac OS: " + full), (4, full), (6, post)):
        raw = text.encode("utf-16-be")
        records += struct.pack(">HHHHHH", 3, 1, 0x409, nid, len(raw), len(heap))
        heap += raw
    return struct.pack(">HHH", 0, 5, 6 + 12 * 5) + records + heap


def make_os2(t: dict[str, bytes], face: int, chars: dict[int, int]) -> bytes:
    """OS/2 as Windows has it: Apple's fonts have none or an early one, whose
    weight (1 to 9) makes Linux take Charcoal for the thinnest of all."""
    up, down, gap = struct.unpack_from(">hhh", t["hhea"], 4)
    em = struct.unpack_from(">H", t["head"], 18)[0]
    small, rise = em * 7 // 10, em // 7
    return struct.pack(">HhHHH", 0, em // 2, 700 if face & 1 else 400, 5, 0) + \
        struct.pack(">hhhhhhhhhh", small, small, 0, rise, small, small, 0, em // 3, em // 20, em // 4) + \
        struct.pack(">h10s4I4s", 0, b"\0" * 10, 3, 0, 0, 0, b"MAC ") + \
        struct.pack(">HHHhhhHH", (face >> 1 & 1) | (face & 1) << 5 or 0x40, min(chars, default=32), min(max(chars, default=255), 0xFFFF),
                    up, down, gap, max(up, 0), max(-down, 0))


def _has(platforms: tuple[int, ...], table: bytes, first: int) -> bool:
    """A character map (entries from 4, 8 bytes each) or names (6, 12)."""
    step = 8 if first == 4 else 12
    return any(struct.unpack_from(">H", table, first + step * i)[0] in platforms for i in range(struct.unpack_from(">H", table, 2)[0]))


def convert(sfnt: bytes, family: str, face: int, script: int = 0) -> bytes:
    """One font of a family for Linux. face: QuickDraw's, 1 bold, 2 italic."""
    t = {k: v for k, v in tables(sfnt).items() if k not in LEFT_OUT}
    missing = NEEDED - t.keys()
    if missing:
        raise FontError("no outlines" if "glyf" in missing else f"no {sorted(missing)}")
    chars: dict[int, int] = {}
    if not _has((0, 3), t["cmap"], 4):
        pictures = family in PICTURES
        if not pictures and script not in SCRIPTS:
            raise FontError("its script is not one of those known")
        chars = unicode_map(mac_map(t["cmap"]), None if pictures else SCRIPTS[script])
        if not chars:
            raise FontError("no characters")
        t["cmap"] = make_cmap(t["cmap"], chars, pictures)
    style = STYLES[face & 3]
    if "name" not in t or len(t["name"]) < 6 or not _has((3,), t["name"], 6):
        t["name"] = make_names(family, style)
    if len(t.get("OS/2", b"")) < 78 or struct.unpack_from(">H", t["OS/2"], 4)[0] < 100:
        t["OS/2"] = make_os2(t, face, chars)
    if face & 3:
        head = bytearray(t["head"])
        struct.pack_into(">H", head, 44, struct.unpack_from(">H", head, 44)[0] | face & 3)
        t["head"] = bytes(head)
    return build(t)


def for_screen(font: bytes, name: str, pixels: int) -> bytes:
    """A converted font whose widths are those it has on the screen at this
    size. Linux sets text by the font's ideal widths, rounded letter by
    letter; the Mac by what the designer chose for each size ('hdmx')."""
    t = tables(font)
    em, = struct.unpack_from(">H", t["head"], 18)
    glyphs, = struct.unpack_from(">H", t["maxp"], 4)
    long, = struct.unpack_from(">H", t["hhea"], 34)
    _version, count, size = struct.unpack_from(">HHI", t.get("hdmx", b"").ljust(8, b"\0"))
    at = next((8 + i * size for i in range(count) if t["hdmx"][8 + i * size] == pixels), None)
    if at is None or at + 2 + glyphs > len(t["hdmx"]):
        raise FontError(f"no widths for {pixels} pixels")
    hmtx = t["hmtx"]
    left = [struct.unpack_from(">h", hmtx, 4 * g + 2 if g < long else 4 * long + 2 * (g - long))[0] for g in range(glyphs)]
    t["hmtx"] = b"".join(struct.pack(">Hh", round(t["hdmx"][at + 2 + g] * em / pixels), left[g]) for g in range(glyphs))
    t["hhea"] = t["hhea"][:34] + struct.pack(">H", glyphs)
    t["name"] = make_names(name, "Regular")
    for k in ("kern", "hdmx", "VDMX"):
        t.pop(k, None)
    return build(t)


def script_of(fond: int) -> int:
    """A family's script by its number (Inside Macintosh: Text, 6)."""
    return 0 if fond < 16384 else (fond - 16384) // 512 + 1


def of_suitcase(rsrc: bytes) -> dict[str, bytes]:
    """File name to font, of everything in a suitcase that can be had."""
    fork = ResourceFork(rsrc)
    sfnts = {r.id: r.data for r in fork.of_type("sfnt")}
    out = {}
    for fond in fork.of_type("FOND"):
        family = (fond.name or "").strip()
        if not family or family[0] in ".%" or len(fond.data) < 54:
            continue
        for i in range(struct.unpack_from(">h", fond.data, 52)[0] + 1):
            size, face, rid = struct.unpack_from(">hhh", fond.data, 54 + 6 * i)
            if size or rid not in sfnts:
                continue        # bitmaps
            try:
                name = re.sub(r"[/\0]", "-", f"{family} {STYLES[face & 3]}").lstrip(".")
                out[f"{name}.ttf"] = font = convert(sfnts[rid], family, face, script_of(fond.id))
                if family == SCREEN[0] and not face & 3:
                    out[f"{SCREEN[1]}.ttf"] = for_screen(font, *SCREEN[1:])
            except (FontError, struct.error, IndexError) as e:
                print(f"macfonts: {family}: {e}", file=sys.stderr)
    return out


def suitcases(vol) -> list:
    """The font files in the System Folder's Fonts folder, whatever that is
    called in the Mac's language."""
    system = vol.system_folder
    if system is None:
        return []
    best: list = []
    for folder in vol.children(system.cnid):
        if folder.is_dir:
            files = [n for n in vol.children(folder.cnid) if not n.is_dir and n.file_type in SUITCASES and n.rsrc]
            best = max(best, files, key=len)
    return best


def update(disk: Path, out: Path) -> int | None:
    """Makes `out` what the Mac's Fonts folder is. None: nothing to do."""
    from .disk.image import open_image
    with open_image(disk) as img:
        vol = img.boot_volume
        files = suitcases(vol) if vol else []
        made = f"{VERSION}\n" + "".join(f"{n.name}\t{n.rsrc.size}\t{n.modify_date}\n" for n in files)
        try:
            if (out / ".made").read_text(encoding="utf-8") == made:
                return None
        except (OSError, ValueError):
            pass
        new = out.with_name(out.name + ".new")
        shutil.rmtree(new, ignore_errors=True)
        new.mkdir(parents=True)
        count = 0
        for n in files:
            try:
                fonts = of_suitcase(vol.read_rsrc(n))
            except (OSError, EOFError, ResourceError, struct.error) as e:
                print(f"macfonts: {n.name}: {e}", file=sys.stderr)
                continue
            for name, data in fonts.items():
                (new / name).write_bytes(data)
                count += 1
        (new / ".made").write_text(made, encoding="utf-8")
    # the folder itself stays: running applications have it mounted
    out.mkdir(parents=True, exist_ok=True)
    for f in list(out.iterdir()):
        if not (new / f.name).exists():
            f.unlink()
    for f in sorted(new.iterdir(), key=lambda p: p.name == ".made"):
        os.replace(f, out / f.name)
    new.rmdir()
    return count


def main(argv: list[str]) -> int:
    if len(argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    n = update(Path(argv[0]), Path(argv[1]))
    from . import linuxsystem
    linuxsystem.set_mac_fonts()
    if n is not None:
        print(f"{n} fonts of Mac OS are there for Linux applications")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
