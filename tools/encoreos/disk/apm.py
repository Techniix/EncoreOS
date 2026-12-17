# SPDX-License-Identifier: GPL-2.0-or-later
"""Apple Partition Map (APM) reader.

Layout (Inside Macintosh: Devices, "SCSI Manager", and Apple TN1189):

* Block 0 holds the Driver Descriptor Map, signature ``'ER'``, with the
  device block size at offset 2.
* Partition entries follow, one per block, signature ``'PM'``. Each holds
  ``pmMapBlkCnt`` (entries in the map), ``pmPyPartStart`` and
  ``pmPartBlkCnt`` (in blocks), a 32-byte name and a 32-byte type such as
  ``Apple_HFS`` or ``Apple_partition_map``.

CD-ROM masters are inconsistent about units: the DDM often declares 2048-byte
blocks while the map entries sit at a 512-byte stride with 512-byte block
numbers (and some discs do the reverse). Rather than trust the DDM, this
reader tries both strides and both units, and keeps the interpretation
under which an ``Apple_HFS`` partition actually begins with an HFS or HFS+
signature.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass

from .source import Source

HFS_SIGNATURES = (b"BD", b"H+", b"HX")


@dataclass
class Partition:
    index: int
    name: str
    type: str
    start: int   # byte offset within the image
    length: int  # bytes

    @property
    def is_hfs(self) -> bool:
        return self.type == "Apple_HFS" or self.type == "Apple_HFSX"


def _cstr(raw: bytes) -> str:
    return raw.split(b"\0", 1)[0].decode("mac_roman")


def _read_entries(src: Source, stride: int) -> list[tuple]:
    entries = []
    first = src.read(stride, 512)
    if first[:2] != b"PM":
        return entries
    count = struct.unpack_from(">I", first, 4)[0]
    if not 0 < count < 256:
        return entries
    for i in range(count):
        raw = src.read(stride * (i + 1), 512)
        if raw[:2] != b"PM":
            break
        start, blocks = struct.unpack_from(">II", raw, 8)
        name = _cstr(raw[16:48])
        ptype = _cstr(raw[48:80])
        entries.append((i, name, ptype, start, blocks))
    return entries


def _looks_like_hfs(src: Source, offset: int) -> bool:
    return src.read(offset + 1024, 2) in HFS_SIGNATURES


def read_partition_map(src: Source) -> list[Partition] | None:
    """Return partitions, or None if the image has no APM."""
    ddm = src.read(0, 512)
    if ddm[:2] != b"ER":
        return None
    declared = struct.unpack_from(">H", ddm, 2)[0] or 512

    best: list[Partition] | None = None
    best_score = -1
    for stride in sorted({512, declared, 2048}):
        entries = _read_entries(src, stride)
        if not entries:
            continue
        for unit in sorted({512, declared, 2048, stride}):
            parts = [
                Partition(i, name, ptype, start * unit, blocks * unit)
                for (i, name, ptype, start, blocks) in entries
            ]
            score = sum(
                1 for p in parts if p.is_hfs and _looks_like_hfs(src, p.start)
            )
            if score > best_score:
                best, best_score = parts, score
    return best
