# SPDX-License-Identifier: GPL-2.0-or-later
"""MacBinary II encode and decode.

Header layout (MacBinary II specification, 1987): old version (0), name
length and name (1..64), type (65), creator (69), Finder flags high byte
(73), data fork length (83), resource fork length (87), version 129 (122),
minimum version 129 (123), CRC-16/XMODEM of bytes 0..123 (124), Finder
flags low byte (101). Each fork follows, padded to 128 bytes.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass


def crc16_xmodem(data: bytes) -> int:
    crc = 0
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) if crc & 0x8000 else (crc << 1)
            crc &= 0xFFFF
    return crc


@dataclass
class MacBinaryFile:
    name: str
    file_type: bytes
    creator: bytes
    finder_flags: int
    data: bytes
    rsrc: bytes


def encode(name: str, ftype: bytes, creator: bytes, data: bytes, rsrc: bytes,
           finder_flags: int = 0) -> bytes:
    hdr = bytearray(128)
    raw_name = name.encode("mac_roman")[:63]
    hdr[1] = len(raw_name)
    hdr[2:2 + len(raw_name)] = raw_name
    hdr[65:69] = ftype
    hdr[69:73] = creator
    hdr[73] = (finder_flags >> 8) & 0xFF
    hdr[101] = finder_flags & 0xFF
    struct.pack_into(">II", hdr, 83, len(data), len(rsrc))
    hdr[122] = 129
    hdr[123] = 129
    struct.pack_into(">H", hdr, 124, crc16_xmodem(bytes(hdr[:124])))

    def pad(b: bytes) -> bytes:
        return b + b"\0" * (-len(b) % 128)

    return bytes(hdr) + pad(data) + pad(rsrc)


def decode(raw: bytes) -> MacBinaryFile:
    if len(raw) < 128 or raw[0] != 0 or not 0 < raw[1] < 64:
        raise ValueError("not a MacBinary file")
    name = raw[2:2 + raw[1]].decode("mac_roman")
    dlen, rlen = struct.unpack_from(">II", raw, 83)
    rsrc_at = 128 + dlen + (-dlen % 128)
    flags = (raw[73] << 8) | raw[101]
    return MacBinaryFile(name, raw[65:69], raw[69:73], flags,
                         raw[128:128 + dlen], raw[rsrc_at:rsrc_at + rlen])
