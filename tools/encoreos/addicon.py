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
build uses it for EncoreOS's own programs (os/icons/icons.txt).
"""

import argparse
import os
import sys

from encoreos.mac import macbinary
from encoreos.mac.rsrc import ResourceFork, build_resource_fork
from encoreos.nativepack import HAS_BUNDLE, icon_resources


def add_icon(app_bin: bytes, png: str) -> bytes:
    app = macbinary.decode(app_bin)
    merged = {}
    for r in ResourceFork(app.rsrc):
        merged[(r.type, r.id)] = (r.type, r.id, r.name, r.data)
    for r in icon_resources(png, app.creator, app.file_type, app.name):
        merged.setdefault((r[0], r[1]), r)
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
        rel, png = line.split("\t")
        target = os.path.join(root, rel)
        if not os.path.exists(target):
            print("addicon: %s is not there, skipped" % rel, file=sys.stderr)
            continue
        with open(target, "rb") as f:
            out = add_icon(f.read(), os.path.join(base, png))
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
