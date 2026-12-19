#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""pef-set-main.py FILE.pef SYMBOL

Point a PEF container's main entry at one of its exported symbols.

The Control Strip loads a module as a code fragment and calls the
fragment's main, which must be the module's ControlStripModule transition
vector. The linker's entry-point option would drop the symbol from the
export table, so the fragment is linked with the symbol exported and its
loader header's mainSection/mainOffset are set here from the export.

Layout from Apple's published PEF format (Mac OS Runtime Architectures,
chapter 8): container header 40 bytes, section headers 28 bytes each,
loader section header 56 bytes, export hash table, key table, symbol
table of 10-byte entries. Everything big-endian.
"""
import struct
import sys


def set_main(blob: bytearray, want: str) -> tuple[int, int]:
    if blob[:8] != b"Joy!peff":
        raise SystemExit("pef-set-main: not a PEF container")
    nsec = struct.unpack_from(">H", blob, 32)[0]
    loader = None
    for i in range(nsec):
        off = struct.unpack_from(">I", blob, 40 + i * 28 + 20)[0]
        kind = blob[40 + i * 28 + 24]
        if kind == 4:
            loader = off
    if loader is None:
        raise SystemExit("pef-set-main: no loader section")
    strs, hash_off, hash_pow, nexp = struct.unpack_from(">IIII", blob, loader + 40)
    keys = loader + hash_off + 4 * (1 << hash_pow)
    syms = keys + 4 * nexp
    for i in range(nexp):
        name_len = struct.unpack_from(">I", blob, keys + 4 * i)[0] >> 16
        cls_name, value, section = struct.unpack_from(">IIh", blob, syms + 10 * i)
        at = loader + strs + (cls_name & 0xFFFFFF)
        if blob[at:at + name_len] == want.encode("mac_roman"):
            struct.pack_into(">iI", blob, loader, section, value)
            return section, value
    raise SystemExit(f"pef-set-main: {want} is not exported")


def main() -> None:
    if len(sys.argv) != 3:
        raise SystemExit("usage: pef-set-main.py FILE.pef SYMBOL")
    blob = bytearray(open(sys.argv[1], "rb").read())
    section, value = set_main(blob, sys.argv[2])
    open(sys.argv[1], "wb").write(blob)
    print(f"pef-set-main: main = {sys.argv[2]} (section {section}, offset {value:#x})")


if __name__ == "__main__":
    main()
