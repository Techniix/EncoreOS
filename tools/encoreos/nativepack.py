# SPDX-License-Identifier: GPL-2.0-or-later
"""Pack an EncoreOS native application (docs/design/native-apps.md).

A native application is a Mac application file whose data fork is the
SDK's app host (PowerPC PEF, the same for every app) and whose resource
fork holds the app host's own resources, the application's resources
(from Rez) and its x86-64 program as 'ELF ' 128. The result is written as
MacBinary, which Mac OS file tools and EncoreOS's copying keep intact.

  python -m encoreos.nativepack --host EncoreAppHost.bin --program hello \\
      [--resources hello.rsrc] --name Hello --creator HeLo [--type APPL] \\
      -o Hello.bin

--icon PNG gives the application its Finder icon: the whole classic icon
family (32-bit 'icns' sizes, 8-bit and 1-bit with masks; made by
encoreos.icons, as for Linux applications), and the Finder's bundle
('BNDL', 'FREF' and the signature resource) so the Finder shows it.

--resources is a raw resource fork (Retro68's Rez writes one with -o).
The application's resources win over the app host's (its own 'SIZE',
'BNDL', icons); the app host's code resources ('cfrg') always stay.
"""

import argparse
import struct
import sys

from encoreos.mac import macbinary
from encoreos.mac.rsrc import ResourceFork, build_resource_fork

# Finder flag: has bundle (so the Finder reads 'BNDL' and shows the icons)
HAS_BUNDLE = 0x2000


def pstr(s: str) -> bytes:
    b = s.encode("mac_roman")[:255]
    return bytes([len(b)]) + b


def icon_resources(png_path, creator: bytes, ftype: bytes, credit: str, opens=(), doc_icon=None) -> list:
    """The Finder bundle for an application: its icon family (when there is
    artwork), 'FREF's for its own type and for the document types it opens
    (so the Finder lets those be dropped on it and opens them with it),
    'BNDL' and the signature resource."""
    res = []
    art = [p for p in (png_path, doc_icon) if p]
    if doc_icon and not png_path:
        raise ValueError("an icon for documents needs one for the application as well")
    for n, p in enumerate(art):
        from pathlib import Path

        from encoreos.icons import convert
        fam = convert.convert(convert.load_source(Path(p))).elements
        res.append(("icns", 128 + n, None, convert.encode_icns(fam)))
        for t in ("ICN#", "ics#", "icl8", "ics8"):
            res.append((t, 128 + n, None, fam[t]))
    types = [ftype] + [t for t in opens if t != ftype]
    for i, t in enumerate(types):
        # local icon 0 (the application's icon) for its own type, 1 for its
        # documents if they have one; documents of other creators keep theirs
        res.append(("FREF", 128 + i, None, t + struct.pack(">h", 1 if i and doc_icon else 0) + pstr("")))
    bndl = creator + struct.pack(">hh", 0, 1)
    if art:
        bndl += b"ICN#" + struct.pack(">h", len(art) - 1)
        for n in range(len(art)):
            bndl += struct.pack(">hh", n, 128 + n)
    else:
        bndl += b"ICN#" + struct.pack(">h", -1)
    bndl += b"FREF" + struct.pack(">h", len(types) - 1)
    for i in range(len(types)):
        bndl += struct.pack(">hh", i, 128 + i)
    res.append(("BNDL", 128, None, bndl))
    res.append((creator.decode("mac_roman"), 0, None, pstr(credit)))
    return res


def _is_macbinary(b: bytes) -> bool:
    try:
        macbinary.decode(b)
        return b[0] == 0 and 1 <= b[1] <= 63
    except Exception:
        return False


def bound_fragment(cfrg: bytes, length: int) -> bytes:
    """The app host's 'cfrg' says its code runs to the end of the data fork;
    with data behind it, it must say where the code ends."""
    if struct.unpack_from(">I", cfrg, 28)[0] != 1 or struct.unpack_from(">I", cfrg, 32 + 24)[0] != 0:
        raise ValueError("the app host's 'cfrg' is not one fragment from the start of the data fork")
    return cfrg[: 32 + 28] + struct.pack(">I", length) + cfrg[32 + 32:]


def append_data(host: bytes, data: bytes) -> bytes:
    """The application's own data (EncoreReadAppData), 16 bytes at the end
    saying where it lies."""
    if not data:
        return host
    at = (len(host) + 4095) & ~4095
    return host + bytes(at - len(host)) + data + b"EncoreDT" + struct.pack(">II", at, len(data))


def pack(host_bin: bytes, program: bytes, resources: bytes, name: str, creator: bytes,
         ftype: bytes = b"APPL", icon: str | None = None, opens=(), data: bytes = b"", doc_icon: str | None = None) -> bytes:
    if program[:4] != b"\x7fELF" or program[4:6] != b"\x02\x01":
        raise ValueError("the program must be a 64-bit little-endian ELF (x86-64)")
    if len(program) > 12 << 20:
        # a resource fork addresses data with 24 bits, and Mac OS loads the
        # program into the application's heap to start it
        raise ValueError("the program is %.1f MB; at most 12 MB fits in an application "
                         "(strip it, link fewer libraries statically, or move data out with --data)" % (len(program) / 1048576))
    host = macbinary.decode(host_bin)
    if not host.data:
        raise ValueError("the app host has no data fork (PEF)")
    merged = {}
    for r in ResourceFork(host.rsrc):
        merged[(r.type, r.id)] = (r.type, r.id, r.name, r.data)
    if resources and _is_macbinary(resources):
        resources = macbinary.decode(resources).rsrc      # Rez's output (Retro68)
    if resources:
        for r in ResourceFork(resources):
            if r.type == "cfrg" or (r.type, r.id) == ("ELF ", 128):
                raise ValueError("resource %r %d is reserved by the SDK" % (r.type, r.id))
            merged[(r.type, r.id)] = (r.type, r.id, r.name, r.data)
    if icon or opens or doc_icon:
        for r in icon_resources(icon, creator, ftype, name, opens, doc_icon):
            merged.setdefault((r[0], r[1]), r)     # the app's own resources win
    if data:
        key = next(k for k in merged if k[0] == "cfrg")
        t, i, nm, d = merged[key]
        merged[key] = (t, i, nm, bound_fragment(d, len(host.data)))
    merged[("ELF ", 128)] = ("ELF ", 128, None, program)
    fork = build_resource_fork(sorted(merged.values(), key=lambda x: (x[0], x[1])))
    flags = HAS_BUNDLE if ("BNDL", 128) in merged else 0
    return macbinary.encode(name, ftype, creator, append_data(host.data, data), fork, finder_flags=flags)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--host", required=True, help="the app host, MacBinary (EncoreAppHost.bin)")
    ap.add_argument("--program", required=True, help="the x86-64 program (ELF)")
    ap.add_argument("--resources", help="the application's resource fork (Rez output)")
    ap.add_argument("--name", required=True)
    ap.add_argument("--creator", required=True)
    ap.add_argument("--type", default="APPL")
    ap.add_argument("--icon", help="PNG artwork for the Finder icon (square, 256 px or more)")
    ap.add_argument("--doc-icon", help="PNG artwork for the icon of its documents (needs --icon)")
    ap.add_argument("--opens", action="append", default=[],
                    help="a document type the application opens (four characters, '****' for any); repeatable")
    ap.add_argument("--data", help="a file of any size to put inside the application (EncoreReadAppData)")
    ap.add_argument("-o", "--output", required=True)
    a = ap.parse_args(argv)
    creator = a.creator.encode("mac_roman")
    ftype = a.type.encode("mac_roman")
    if len(creator) != 4 or len(ftype) != 4:
        ap.error("creator and type are four characters")
    with open(a.host, "rb") as f:
        host = f.read()
    with open(a.program, "rb") as f:
        program = f.read()
    res = b""
    if a.resources:
        with open(a.resources, "rb") as f:
            res = f.read()
    opens = [t.encode("mac_roman") for t in a.opens]
    if any(len(t) != 4 for t in opens):
        ap.error("document types are four characters")
    data = b""
    if a.data:
        with open(a.data, "rb") as f:
            data = f.read()
    out = pack(host, program, res, a.name, creator, ftype, a.icon, opens, data, a.doc_icon)
    with open(a.output, "wb") as f:
        f.write(out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
