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

--resources is a raw resource fork (Retro68's Rez writes one with -o).
The application's resources win over the app host's (its own 'SIZE',
'BNDL', icons); the app host's code resources ('cfrg') always stay.
"""

import argparse
import sys

from encoreos.mac import macbinary
from encoreos.mac.rsrc import ResourceFork, build_resource_fork

# Finder flag: has bundle (so the Finder reads 'BNDL' and shows the icons)
HAS_BUNDLE = 0x2000


def pack(host_bin: bytes, program: bytes, resources: bytes, name: str, creator: bytes,
         ftype: bytes = b"APPL") -> bytes:
    if program[:4] != b"\x7fELF" or program[4:6] != b"\x02\x01":
        raise ValueError("the program must be a 64-bit little-endian ELF (x86-64)")
    host = macbinary.decode(host_bin)
    if not host.data:
        raise ValueError("the app host has no data fork (PEF)")
    merged = {}
    for r in ResourceFork(host.rsrc):
        merged[(r.type, r.id)] = (r.type, r.id, r.name, r.data)
    if resources:
        for r in ResourceFork(resources):
            if r.type == "cfrg" or (r.type, r.id) == ("ELF ", 128):
                raise ValueError("resource %r %d is reserved by the SDK" % (r.type, r.id))
            merged[(r.type, r.id)] = (r.type, r.id, r.name, r.data)
    merged[("ELF ", 128)] = ("ELF ", 128, None, program)
    fork = build_resource_fork(sorted(merged.values(), key=lambda x: (x[0], x[1])))
    flags = HAS_BUNDLE if ("BNDL", 128) in merged else 0
    return macbinary.encode(name, ftype, creator, host.data, fork, finder_flags=flags)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--host", required=True, help="the app host, MacBinary (EncoreAppHost.bin)")
    ap.add_argument("--program", required=True, help="the x86-64 program (ELF)")
    ap.add_argument("--resources", help="the application's resource fork (Rez output)")
    ap.add_argument("--name", required=True)
    ap.add_argument("--creator", required=True)
    ap.add_argument("--type", default="APPL")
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
    out = pack(host, program, res, a.name, creator, ftype)
    with open(a.output, "wb") as f:
        f.write(out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
