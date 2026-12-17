# SPDX-License-Identifier: GPL-2.0-or-later
"""'cfrg' (code fragment) resource decoder.

Reference: Inside Macintosh: Mac OS Runtime Architectures, ch. 1 and 8,
and the CodeFragments.h definitions in the Universal Interfaces.

Header (32 bytes): reserved (u32 x2), version (u32, 1), reserved (u32 x4),
member count (u32). Each member:

  0  architecture (OSType, 'pwpc' or 'm68k')   22 usage (u8)
  4  reserved (u16), reserved (u8)             23 where (u8)
  7  update level (u8)                          24 offset (u32)
  8  current version (u32)                      28 length (u32, 0 = to end)
  12 old definition version (u32)              32 space ID / fork kind (u32)
  16 app stack size (u32)                       36 fork instance (u16)
  20 app subdirectory ID (u16)                  38 extension count (u16)
                                                40 member size (u16)
                                                42 name (Str63)

``where``: 0 memory, 1 data fork, 2 resource, 3 byte stream, 4 named fork.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass

USAGE = {0: "import library", 1: "application", 2: "drop-in", 3: "stub library",
         4: "weak stub library"}
WHERE = {0: "memory", 1: "data fork", 2: "resource", 3: "byte stream", 4: "named fork"}


@dataclass(frozen=True)
class FragmentMember:
    architecture: str
    update_level: int
    current_version: int
    old_def_version: int
    stack_size: int
    usage: str
    where: str
    offset: int
    length: int
    name: str


def parse_cfrg(raw: bytes) -> list[FragmentMember]:
    if len(raw) < 32:
        raise ValueError("'cfrg' resource too short")
    count = struct.unpack_from(">I", raw, 28)[0]
    members = []
    pos = 32
    for _ in range(count):
        if pos + 43 > len(raw):
            raise ValueError("'cfrg' member runs past the resource")
        arch = raw[pos:pos + 4].decode("mac_roman")
        update = raw[pos + 7]
        cur, old, stack = struct.unpack_from(">III", raw, pos + 8)
        usage, where = raw[pos + 22], raw[pos + 23]
        offset, length = struct.unpack_from(">II", raw, pos + 24)
        member_size = struct.unpack_from(">H", raw, pos + 40)[0]
        nlen = raw[pos + 42]
        name = raw[pos + 43:pos + 43 + nlen].decode("mac_roman", "replace")
        members.append(FragmentMember(
            arch, update, cur, old, stack,
            USAGE.get(usage, f"usage {usage}"), WHERE.get(where, f"where {where}"),
            offset, length, name,
        ))
        if member_size < 43:
            raise ValueError("'cfrg' member size is implausible")
        pos += member_size
    return members


def all_members(fork) -> tuple[list[FragmentMember], list[str]]:
    """Members from every 'cfrg' resource in a resource fork.

    Most files carry a single 'cfrg' 0, but the Mac OS 9 System file
    spreads its libraries (AppearanceLib, WindowsLib, MenusLib, DragLib and
    many more) across a dozen 'cfrg' resources with other IDs, all pointing
    into its data fork. Returns (members, errors).
    """
    members: list[FragmentMember] = []
    errors: list[str] = []
    for res in fork.of_type("cfrg"):
        try:
            members.extend(parse_cfrg(res.data))
        except ValueError as exc:
            errors.append(f"bad 'cfrg' {res.id} ({exc})")
    return members, errors
