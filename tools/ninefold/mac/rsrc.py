# SPDX-License-Identifier: GPL-2.0-or-later
"""Resource fork reader (Inside Macintosh: More Macintosh Toolbox, 1-121).

Header (16 bytes): dataOffset, mapOffset, dataLength, mapLength (u32).
Map: 16-byte header copy, next-map handle (u32), file ref (u16),
attributes (u16), type-list offset (u16, from map start), name-list
offset (u16, from map start).
Type list: count - 1 (u16), then per type: OSType, count - 1 (u16),
reference-list offset (u16, from type-list start).
Reference entry (12 bytes): ID (s16), name offset (s16, -1 if unnamed,
from name-list start), attributes (u8), data offset (u24, from data
start), reserved handle (u32).
Each resource's data is a u32 length followed by the bytes.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass
from typing import Iterator


class ResourceError(Exception):
    pass


@dataclass(frozen=True)
class Resource:
    type: str
    id: int
    name: str | None
    attributes: int
    data: bytes


class ResourceFork:
    def __init__(self, raw: bytes):
        self.raw = raw
        self._by_type: dict[str, list[Resource]] = {}
        if not raw:
            return
        if len(raw) < 16:
            raise ResourceError("resource fork shorter than its header")
        data_off, map_off, data_len, map_len = struct.unpack_from(">IIII", raw, 0)
        if map_off + 30 > len(raw) or data_off + data_len > len(raw):
            raise ResourceError("resource fork header points outside the fork")
        mp = raw[map_off:map_off + map_len]
        type_list_off, name_list_off = struct.unpack_from(">HH", mp, 24)
        tl = type_list_off
        ntypes = (struct.unpack_from(">H", mp, tl)[0] + 1) & 0xFFFF
        if type_list_off + 2 + 8 * ntypes > len(mp):
            ntypes = 0  # 0xFFFF + 1: an empty map
        for t in range(ntypes):
            rtype_raw, count, ref_off = struct.unpack_from(">4sHH", mp, tl + 2 + 8 * t)
            rtype = rtype_raw.decode("mac_roman")
            entries = []
            for r in range(count + 1):
                at = tl + ref_off + 12 * r
                rid, name_off, attrs = struct.unpack_from(">hhB", mp, at)
                rdata_off = int.from_bytes(mp[at + 5:at + 8], "big")
                name = None
                if name_off != -1:
                    nat = name_list_off + name_off
                    nlen = mp[nat]
                    name = mp[nat + 1:nat + 1 + nlen].decode("mac_roman")
                pos = data_off + rdata_off
                length = struct.unpack_from(">I", raw, pos)[0]
                body = raw[pos + 4:pos + 4 + length]
                if len(body) != length:
                    raise ResourceError(f"{rtype!r} {rid} data runs past fork end")
                entries.append(Resource(rtype, rid, name, attrs, body))
            self._by_type[rtype] = entries

    @property
    def types(self) -> list[str]:
        return list(self._by_type)

    def __iter__(self) -> Iterator[Resource]:
        for entries in self._by_type.values():
            yield from entries

    def __len__(self) -> int:
        return sum(len(v) for v in self._by_type.values())

    def of_type(self, rtype: str) -> list[Resource]:
        return list(self._by_type.get(rtype, []))

    def get(self, rtype: str, rid: int) -> Resource | None:
        for res in self._by_type.get(rtype, []):
            if res.id == rid:
                return res
        return None


def build_resource_fork(resources: list[tuple[str, int, str | None, bytes]]) -> bytes:
    """Write a resource fork. Used by tests and by the pipeline when it needs
    to hand-assemble small resource files (never to copy Apple resources)."""
    by_type: dict[str, list] = {}
    for rtype, rid, name, data in resources:
        by_type.setdefault(rtype, []).append((rid, name, data))

    data_blob = bytearray()
    names = bytearray()
    type_list = bytearray(struct.pack(">H", (len(by_type) - 1) & 0xFFFF))
    ref_lists = bytearray()
    ref_base = 2 + 8 * len(by_type)
    for rtype, entries in by_type.items():
        type_list += struct.pack(">4sHH", rtype.encode("mac_roman"),
                                 len(entries) - 1, ref_base + len(ref_lists))
        for rid, name, data in entries:
            name_off = -1
            if name is not None:
                name_off = len(names)
                raw = name.encode("mac_roman")
                names += bytes([len(raw)]) + raw
            off = len(data_blob)
            data_blob += struct.pack(">I", len(data)) + data
            ref_lists += struct.pack(">hhB", rid, name_off, 0) + off.to_bytes(3, "big") + b"\0" * 4
    type_list += ref_lists
    data_off = 256
    map_header_len = 28
    map_off = data_off + len(data_blob)
    mp = bytearray(16) + struct.pack(">IHHHH", 0, 0, 0, map_header_len,
                                     map_header_len + len(type_list))
    mp += type_list + names
    header = struct.pack(">IIII", data_off, map_off, len(data_blob), len(mp))
    mp[0:16] = header
    return header + b"\0" * (data_off - 16) + bytes(data_blob) + bytes(mp)
