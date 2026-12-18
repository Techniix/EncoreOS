"""Decode a QuickDraw colour icon ('cicn' resource) to RGBA pixels.

Layout, from Inside Macintosh: Imaging With QuickDraw, "Color Icon
Resource": a PixMap record (50 bytes), the mask BitMap record (14), the
one-bit icon BitMap record (14), 4 bytes of icon data handle, then the
mask bits, the one-bit icon bits, a colour table and the pixel data.
Records in a resource carry no base addresses, so only rowBytes and bounds
are read from them.

Used at build time to take startup artwork (the Happy Mac) from the
user's own Mac OS ROM file; nothing decoded here is kept in the
repository (docs/clean-room.md).
"""

from __future__ import annotations

import struct
from dataclasses import dataclass


@dataclass
class ColorIcon:
    width: int
    height: int
    rgba: bytes  # width * height * 4, row-major, alpha 0 or 255 from the mask


def decode(data: bytes) -> ColorIcon:
    if len(data) < 82:
        raise ValueError("cicn too short")
    row_bytes = struct.unpack(">H", data[4:6])[0] & 0x3FFF
    top, left, bottom, right = struct.unpack(">4h", data[6:14])
    h, w = bottom - top, right - left
    pixel_size = struct.unpack(">H", data[32:34])[0]
    if w <= 0 or h <= 0 or pixel_size not in (1, 2, 4, 8):
        raise ValueError("unsupported cicn")
    mask_rb = struct.unpack(">H", data[50 + 4:50 + 6])[0]
    bits_rb = struct.unpack(">H", data[64 + 4:64 + 6])[0]
    pos = 50 + 14 + 14 + 4
    mask = data[pos:pos + mask_rb * h]
    pos += mask_rb * h + bits_rb * h
    _seed, flags, count = struct.unpack(">IHH", data[pos:pos + 8])
    pos += 8
    table: dict[int, tuple[int, int, int]] = {}
    for i in range(count + 1):
        value, r, g, b = struct.unpack(">4H", data[pos:pos + 8])
        pos += 8
        # high bit of ctFlags: entries are in order, value fields unused
        table[i if flags & 0x8000 else value] = (r >> 8, g >> 8, b >> 8)
    pixels = data[pos:pos + row_bytes * h]
    if len(pixels) < row_bytes * h or len(mask) < mask_rb * h:
        raise ValueError("cicn truncated")
    out = bytearray(w * h * 4)
    vmask = (1 << pixel_size) - 1
    for y in range(h):
        for x in range(w):
            bit = x * pixel_size
            v = (pixels[y * row_bytes + bit // 8] >> (8 - pixel_size - bit % 8)) & vmask
            on = (mask[y * mask_rb + x // 8] >> (7 - x % 8)) & 1
            r, g, b = table.get(v, (0, 0, 0))
            o = (y * w + x) * 4
            out[o:o + 4] = bytes((r, g, b, 255 if on else 0))
    return ColorIcon(w, h, bytes(out))
