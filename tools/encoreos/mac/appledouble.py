# SPDX-License-Identifier: GPL-2.0-or-later
"""AppleDouble v2 sidecar files (RFC 1740 / Apple's AppleSingle-AppleDouble
spec). Linux filesystems have no resource fork, so each extracted file's
Finder info and resource fork go into a ``._<name>`` file next to it — the
same convention macOS, netatalk and most archivers use.

Layout: magic 0x00051607, version 0x00020000, 16 filler bytes, entry
count (u16), then (entry id, offset, length) u32 triples. Entry 9 is the
32-byte Finder info (FInfo + FXInfo), entry 2 the resource fork.
"""

from __future__ import annotations

import struct

MAGIC = 0x00051607
VERSION = 0x00020000
ENTRY_RSRC = 2
ENTRY_FINDER_INFO = 9


def build(finder_info: bytes, ext_finder_info: bytes, rsrc: bytes) -> bytes:
    fi = (finder_info + ext_finder_info)[:32].ljust(32, b"\0")
    entries = [(ENTRY_FINDER_INFO, fi), (ENTRY_RSRC, rsrc)]
    header_len = 26 + 12 * len(entries)
    out = bytearray(struct.pack(">II16sH", MAGIC, VERSION, b"\0" * 16, len(entries)))
    offset = header_len
    for eid, body in entries:
        out += struct.pack(">III", eid, offset, len(body))
        offset += len(body)
    for _eid, body in entries:
        out += body
    return bytes(out)


def parse(raw: bytes) -> dict[int, bytes]:
    magic, version, _filler, count = struct.unpack_from(">II16sH", raw, 0)
    if magic != MAGIC:
        raise ValueError("not an AppleDouble file")
    out = {}
    for i in range(count):
        eid, off, length = struct.unpack_from(">III", raw, 26 + 12 * i)
        out[eid] = raw[off:off + length]
    return out
