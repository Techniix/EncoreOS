# SPDX-License-Identifier: GPL-2.0-or-later
"""Give a Mac application (MacBinary) its own Finder icon.

  python -m encoreos.addicon APP.bin ICON.png [-o OUT.bin]
  python -m encoreos.addicon --map MAPFILE ROOT

Adds the classic icon family made from PNG artwork (encoreos.icons, as for
Linux applications and native ones) and the Finder's bundle ('BNDL',
'FREF', the signature resource), using the file's own type and creator,
and sets the has-bundle flag. Resources the application already has with
those types and IDs are kept (its own icon wins).

--map applies a list of "relative/path/File.bin<TAB>icon.png" lines (paths
of icons relative to the map file) to the files under ROOT; the image
build uses it for EncoreOS's own programs (os/icons/icons.txt). A third
field names a table of document kinds (host/encored/src/kinds.txt): the
program's documents among them get their icons (doc-KIND.png next to the
program's) and the names of their kinds ('kind' resource) in the Finder.
"""

import argparse
import os
import struct
import sys

from encoreos.mac import macbinary
from encoreos.mac.rsrc import ResourceFork, build_resource_fork
from encoreos.nativepack import HAS_BUNDLE, icon_resources


def document_kinds(table: str, creator: str) -> list[tuple[bytes, str, str]]:
    """(type, icon, kind) of the documents the program with this creator
    opens, from kinds.txt."""
    out = []
    with open(table, encoding="utf-8") as f:
        for line in f:
            if line.startswith("#") or not line.strip():
                continue
            _, mac_type, creators, _, icon, kind = line.rstrip("\n").split("\t")
            if creator in creators.split("|"):
                out.append((mac_type.encode("mac_roman"), icon, kind))
    return out


def kind_resources(kinds: list[tuple[bytes, str, str]], creator: bytes, folder: str) -> list:
    """Icons and kind names for a program's documents: the icon families
    from 129, and the 'kind' resource (Inside Macintosh: Translation
    Manager): creator, region, a count, then type and name for each."""
    from pathlib import Path

    from encoreos.icons import convert
    res = []
    for n, name in enumerate(sorted({k[1] for k in kinds})):
        fam = convert.convert(convert.load_source(Path(folder) / ("doc-%s.png" % name))).elements
        res.append(("icns", 129 + n, None, convert.encode_icns(fam)))
        res += [(t, 129 + n, None, fam[t]) for t in ("ICN#", "ics#", "icl8", "ics8")]
    data = creator + struct.pack(">HHH", 0, 0, len(kinds))
    for mac_type, _, kind in kinds:
        text = kind.encode("mac_roman")
        data += mac_type + bytes([len(text)]) + text + (b"" if len(text) % 2 else b"\0")
    res.append(("kind", 128, None, data))
    return res


def document_bundle(kinds: list[tuple[bytes, str, str]], creator: bytes, file_type: bytes) -> list:
    """The bundle of a program with documents of its own ('BNDL', 'FREF')."""
    icons = sorted({k[1] for k in kinds})
    types = [(file_type, 0)] + [(t, 1 + icons.index(i)) for t, i, _ in kinds]
    bndl = creator + struct.pack(">hh", 0, 1) + b"ICN#" + struct.pack(">h", len(icons))
    for n in range(len(icons) + 1):
        bndl += struct.pack(">hh", n, 128 + n)
    bndl += b"FREF" + struct.pack(">h", len(types) - 1)
    for n in range(len(types)):
        bndl += struct.pack(">hh", n, 128 + n)
    refs = [("FREF", 128 + n, None, t + struct.pack(">h", i) + b"\0") for n, (t, i) in enumerate(types)]
    return refs + [("BNDL", 128, None, bndl)]


def add_icon(app_bin: bytes, png: str, table: str | None = None) -> bytes:
    app = macbinary.decode(app_bin)
    merged = {}
    for r in ResourceFork(app.rsrc):
        merged[(r.type, r.id)] = (r.type, r.id, r.name, r.data)
    for r in icon_resources(png, app.creator, app.file_type, app.name):
        merged.setdefault((r[0], r[1]), r)
    if table:
        kinds = document_kinds(table, app.creator.decode("mac_roman"))
        for r in kind_resources(kinds, app.creator, os.path.dirname(png)) + document_bundle(kinds, app.creator, app.file_type):
            merged[(r[0], r[1])] = r
    fork = build_resource_fork(sorted(merged.values(), key=lambda x: (x[0], x[1])))
    flags = app.finder_flags | HAS_BUNDLE
    return macbinary.encode(app.name, app.file_type, app.creator, app.data, fork, finder_flags=flags)


def apply_map(map_path: str, root: str) -> int:
    base = os.path.dirname(os.path.abspath(map_path))
    done = 0
    for line in open(map_path, encoding="utf-8"):
        line = line.rstrip("\n")
        if not line or line.startswith("#"):
            continue
        rel, png, *table = line.split("\t")
        target = os.path.join(root, rel)
        if not os.path.exists(target):
            print("addicon: %s is not there, skipped" % rel, file=sys.stderr)
            continue
        with open(target, "rb") as f:
            out = add_icon(f.read(), os.path.join(base, png), os.path.join(base, table[0]) if table else None)
        with open(target, "wb") as f:
            f.write(out)
        done += 1
    print("addicon: %d icons added" % done, file=sys.stderr)
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--map", help="a list of FILE<TAB>ICON lines")
    ap.add_argument("app", help="the application (MacBinary), or with --map the root folder")
    ap.add_argument("icon", nargs="?")
    ap.add_argument("-o", "--output")
    a = ap.parse_args(argv)
    if a.map:
        return apply_map(a.map, a.app)
    if not a.icon:
        ap.error("an icon (PNG) is needed")
    with open(a.app, "rb") as f:
        out = add_icon(f.read(), a.icon)
    with open(a.output or a.app, "wb") as f:
        f.write(out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
