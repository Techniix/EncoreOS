# SPDX-License-Identifier: GPL-2.0-or-later
"""Build a bootable oracle image from a user's disc.

``compose`` writes an image made of a donor disc's Apple Partition Map,
driver and patch partitions, followed by the target disc's HFS or HFS+
volume, byte for byte. Only partition-map fields change (the HFS entry's
size, the trailing free entry, the driver descriptor's block count); no
Apple code is modified. The output is a local working file, built from
media the user owns, and never leaves their machine.
"""

from __future__ import annotations

import shutil
import struct
from dataclasses import dataclass
from pathlib import Path

from ..disk import apm
from ..disk.image import open_image
from ..disk.source import Source

DRIVER_TYPES_PREFIX = "Apple_Driver"
PATCH_TYPE = "Apple_Patches"


class ComposeError(Exception):
    pass


@dataclass
class DiscLayout:
    has_apm: bool
    has_drivers: bool
    hfs_start: int | None     # byte offset of the first HFS partition / volume
    hfs_length: int | None


def layout_of(path: Path) -> DiscLayout:
    with open(path, "rb") as fh:
        src = Source(fh)
        parts = apm.read_partition_map(src)
        if not parts:
            sig = src.read(1024, 2)
            if sig in apm.HFS_SIGNATURES:
                return DiscLayout(False, False, 0, src.size)
            return DiscLayout(False, False, None, None)
        hfs = next((p for p in parts if p.is_hfs), None)
        drivers = any(p.type.startswith(DRIVER_TYPES_PREFIX) for p in parts)
        return DiscLayout(True, drivers, hfs.start if hfs else None,
                          hfs.length if hfs else None)


def _copy_range(src_path: Path, start: int, length: int, out) -> None:
    with open(src_path, "rb") as fh:
        fh.seek(start)
        remaining = length
        while remaining:
            chunk = fh.read(min(1 << 24, remaining))
            if not chunk:
                raise ComposeError(f"{src_path} ended early")
            out.write(chunk)
            remaining -= len(chunk)


def compose(target: Path, out_path: Path, driver_donor: Path | None = None) -> Path:
    """Make ``out_path`` a bootable image of ``target``'s volume.

    If the target already has a partition map with driver partitions it is
    copied as is. Otherwise ``driver_donor`` must be a disc image with an
    APM and driver partitions; its map and drivers are placed in front of
    the target's volume.
    """
    target_layout = layout_of(target)
    if target_layout.hfs_start is None:
        raise ComposeError(f"{target} holds no HFS or HFS+ volume")
    if target_layout.has_apm and target_layout.has_drivers:
        shutil.copyfile(target, out_path)
        return out_path
    if driver_donor is None:
        raise ComposeError(
            f"{target} has no driver partitions; Mac OS can't mount it as a boot "
            "disc in QEMU. Pass a second disc of yours that has them "
            "(--drivers-from), for example any Mac OS 9 retail CD with an "
            "Apple Partition Map.")

    with open(driver_donor, "rb") as fh:
        src = Source(fh)
        parts = apm.read_partition_map(src)
        if not parts:
            raise ComposeError(f"{driver_donor} has no Apple Partition Map")
        donor_hfs = next((p for p in parts if p.is_hfs), None)
        if donor_hfs is None or not any(p.type.startswith(DRIVER_TYPES_PREFIX) for p in parts):
            raise ComposeError(f"{driver_donor} has no driver partitions to borrow")
        head = bytearray(src.read_exact(0, donor_hfs.start))

    if donor_hfs.start % 512:
        raise ComposeError("donor HFS partition is not 512-byte aligned")
    vol_len = target_layout.hfs_length
    vol_len_aligned = -(-vol_len // 512) * 512
    total = donor_hfs.start + vol_len_aligned

    # Partition map entries sit at a 512-byte stride with 512-byte units on
    # every Apple CD master we have seen (see disk/apm.py for the probing).
    for i in range(1, 64):
        at = 512 * i
        if at + 512 > len(head) or head[at:at + 2] != b"PM":
            break
        ptype = head[at + 48:at + 80].split(b"\0", 1)[0].decode("mac_roman")
        if ptype in ("Apple_HFS", "Apple_HFSX"):
            struct.pack_into(">I", head, at + 12, vol_len_aligned // 512)  # pmPartBlkCnt
            struct.pack_into(">I", head, at + 84, vol_len_aligned // 512)  # pmDataCnt
        elif ptype == "Apple_Free":
            struct.pack_into(">II", head, at + 8, total // 512, 0)
    if head[:2] == b"ER":
        block = struct.unpack_from(">H", head, 2)[0] or 512
        struct.pack_into(">I", head, 4, total // block)  # sbBlkCount

    with open(out_path, "wb") as out:
        out.write(head)
        _copy_range(target, target_layout.hfs_start, vol_len, out)
        out.write(b"\0" * (vol_len_aligned - vol_len))

    with open_image(out_path) as image:   # sanity check: we can read it back
        if image.boot_volume is None:
            raise ComposeError("composed image has no readable volume")
    return out_path
