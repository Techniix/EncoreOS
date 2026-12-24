#!/usr/bin/env python3
"""The program's icon for Windows (.ico) and macOS (.icns), from icon.png.
Both are containers of PNG pictures. Needs Pillow.

  python3 icons.py ../icon.png OUTDIR

Copyright (c) 2026 Techniix
SPDX-License-Identifier: MIT
"""
import io
import pathlib
import struct
import sys

from PIL import Image

im = Image.open(sys.argv[1]).convert("RGBA")
out = pathlib.Path(sys.argv[2])


def png(n):
    b = io.BytesIO()
    im.resize((n, n), Image.LANCZOS if n < im.width else Image.NEAREST).save(b, "PNG")
    return b.getvalue()


sizes = [16, 24, 32, 48, 64, 128, 256]
data = [png(n) for n in sizes]
at = 6 + 16 * len(sizes)
head = struct.pack("<HHH", 0, 1, len(sizes))
for n, d in zip(sizes, data):
    head += struct.pack("<BBBBHHII", n & 255, n & 255, 0, 0, 1, 32, len(d), at)
    at += len(d)
(out / "gracedread.ico").write_bytes(head + b"".join(data))

parts = b""
for kind, n in ((b"ic04", 16), (b"ic05", 32), (b"ic07", 128), (b"ic08", 256), (b"ic09", 512), (b"ic10", 1024), (b"ic11", 32), (b"ic12", 64), (b"ic13", 256), (b"ic14", 512)):
    d = png(n)
    if kind in (b"ic04", b"ic05"):
        continue                    # these two are not PNG; ic11 and ic12 do for the small sizes
    parts += kind + struct.pack(">I", len(d) + 8) + d
(out / "gracedread.icns").write_bytes(b"icns" + struct.pack(">I", len(parts) + 8) + parts)
