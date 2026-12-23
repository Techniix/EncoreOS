# SPDX-License-Identifier: GPL-2.0-or-later
"""Classic Mac OS icon families from a Linux app's own icon.

Plan: docs/design/linux-integration-extras.md, section 1, step 2. The
app's artwork is kept as drawn (publishers' brand rules do not allow
altering a logo); only format work is done:

  - render the source at 48, 32 and 16 pixels (the largest available
    source, downscaled with a box/Lanczos filter, then a light unsharp
    mask at the small sizes so edges stay crisp);
  - add the classic drop shadow *outside* the artwork (one pixel down
    and right, soft, at 16 and 32; two at 48), never over it;
  - 32-bit colour channels ('ih32', 'il32', 'is32') with 8-bit masks
    ('h8mk', 'l8mk', 's8mk');
  - 8-bit variants ('icl8', 'ics8') in the Mac OS default 256-colour
    palette with ordered (4x4 Bayer) dithering;
  - 1-bit icons with masks ('ICN#', 'ics#').

The 8-bit palette is the documented structure of the Mac OS default
colour table: a 6x6x6 cube from white to black (indices 0-214), then
ten-step ramps of red, green, blue and grey, and black at 255. It is
computed here, not copied from any Apple file.

Output is an 'icns' resource (the format the Finder reads from Mac OS
8.5 on); ``encode_icns`` writes it, ``parse_icns`` reads it back.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass
from pathlib import Path

try:
    from PIL import Image, ImageChops, ImageFilter
except ImportError:  # pragma: no cover - optional dependency
    Image = None


def _need_pil() -> None:
    if Image is None:
        raise RuntimeError("icon conversion needs Pillow: pip install 'encoreos[icons]'")


# ---- the Mac OS default 8-bit palette (computed) ----

_RAMP = (0xEE, 0xDD, 0xBB, 0xAA, 0x88, 0x77, 0x55, 0x44, 0x22, 0x11)


def mac_palette() -> list[tuple[int, int, int]]:
    pal = []
    for i in range(215):
        pal.append(((5 - i // 36) * 51, (5 - (i // 6) % 6) * 51, (5 - i % 6) * 51))
    for which in range(4):          # red, green, blue, grey ramps
        for v in _RAMP:
            pal.append((v if which in (0, 3) else 0,
                        v if which in (1, 3) else 0,
                        v if which in (2, 3) else 0))
    pal.append((0, 0, 0))
    assert len(pal) == 256
    return pal


_PAL = None


def _nearest(r: int, g: int, b: int) -> int:
    global _PAL
    if _PAL is None:
        _PAL = mac_palette()
    best, bd = 0, 1 << 30
    for i, (pr, pg, pb) in enumerate(_PAL):
        d = (pr - r) ** 2 * 3 + (pg - g) ** 2 * 4 + (pb - b) ** 2 * 2
        if d < bd:
            best, bd = i, d
    return best


_BAYER4 = ((0, 8, 2, 10), (12, 4, 14, 6), (3, 11, 1, 9), (15, 7, 13, 5))


# ---- rendering ----

def load_source(path: Path) -> "Image.Image":
    """RGBA source image. PNG/ICO/XPM via Pillow; SVG via cairosvg if
    installed, otherwise librsvg (rendered at 256 pixels)."""
    _need_pil()
    path = Path(path)
    if path.suffix.lower() in (".svg", ".svgz"):
        import io
        try:
            import cairosvg
        except ImportError:
            from .svg import svg_to_png
            png = svg_to_png(path)
        else:
            png = cairosvg.svg2png(url=str(path), output_width=256, output_height=256)
        return Image.open(io.BytesIO(png)).convert("RGBA")
    im = Image.open(path)
    if getattr(im, "n_frames", 1) > 1:      # .ico: take the largest frame
        best = None
        for f in range(im.n_frames):
            im.seek(f)
            if best is None or im.size[0] > best.size[0]:
                best = im.copy()
        im = best
    return im.convert("RGBA")


def _fit(src: "Image.Image", size: int, inset: int) -> "Image.Image":
    """Scale into size x size, leaving `inset` pixels at the right and
    bottom for the shadow, keeping the aspect ratio, centred."""
    box = size - inset
    w, h = src.size
    scale = box / max(w, h)
    nw, nh = max(1, round(w * scale)), max(1, round(h * scale))
    im = src.resize((nw, nh), Image.LANCZOS)
    if size <= 32:
        im = im.filter(ImageFilter.UnsharpMask(radius=0.6, percent=60, threshold=2))
    out = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    out.paste(im, ((box - nw) // 2, (box - nh) // 2), im)
    return out


def _with_shadow(art: "Image.Image", offset: int) -> "Image.Image":
    """Classic drop shadow below and right of the artwork, only where the
    artwork is not."""
    alpha = art.getchannel("A")
    sh = Image.new("L", art.size, 0)
    sh.paste(alpha, (offset, offset))
    sh = sh.filter(ImageFilter.GaussianBlur(0.5 * offset))
    sh = sh.point(lambda v: v * 45 // 100)          # about 45% black
    sh = ImageChops.subtract(sh, alpha)             # outside the artwork only
    shadow = Image.new("RGBA", art.size, (0, 0, 0, 0))
    shadow.putalpha(sh)
    return Image.alpha_composite(shadow, art)


def render(src: "Image.Image", size: int, classic: bool = True) -> "Image.Image":
    if not classic:
        return _fit(src, size, 0)
    offset = 2 if size >= 48 else 1
    return _with_shadow(_fit(src, size, offset), offset)


# ---- encodings ----

def _over_white(px: tuple[int, int, int, int]) -> tuple[int, int, int]:
    r, g, b, a = px
    return ((r * a + 255 * (255 - a)) // 255, (g * a + 255 * (255 - a)) // 255,
            (b * a + 255 * (255 - a)) // 255)


def to_8bit(im: "Image.Image") -> bytes:
    """Palette indices, ordered-dithered; transparent pixels are white (0)."""
    out = bytearray()
    w, h = im.size
    px = im.load()
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            if a < 128:
                out.append(0)
                continue
            r, g, b = _over_white((r, g, b, a))
            t = (_BAYER4[y & 3][x & 3] - 7.5) * 3.4    # +/- half a palette step (51)
            out.append(_nearest(*(min(255, max(0, int(c + t))) for c in (r, g, b))))
    return bytes(out)


def _bits(rows: list[list[int]]) -> bytes:
    out = bytearray()
    for row in rows:
        for i in range(0, len(row), 8):
            v = 0
            for k in range(8):
                v = (v << 1) | (row[i + k] if i + k < len(row) else 0)
            out.append(v)
    return bytes(out)


def to_1bit_with_mask(im: "Image.Image") -> bytes:
    """'ICN#'/'ics#' data: the 1-bit icon (dithered luminance) then its mask."""
    w, h = im.size
    px = im.load()
    icon, mask = [], []
    for y in range(h):
        irow, mrow = [], []
        for x in range(w):
            r, g, b, a = px[x, y]
            m = 1 if a >= 128 else 0
            r, g, b = _over_white((r, g, b, a))
            lum = (r * 30 + g * 59 + b * 11) // 100
            irow.append(1 if m and lum < (_BAYER4[y & 3][x & 3] + 0.5) * 16 else 0)
            mrow.append(m)
        icon.append(irow)
        mask.append(mrow)
    return _bits(icon) + _bits(mask)


def _rle_channel(data: bytes) -> bytes:
    """The 'icns' run-length packing of one colour channel: a control
    byte below 0x80 copies the next n+1 bytes; 0x80 and above repeats the
    next byte n-0x80+3 times."""
    out = bytearray()
    i, n = 0, len(data)
    while i < n:
        run = 1
        while i + run < n and run < 130 and data[i + run] == data[i]:
            run += 1
        if run >= 3:
            out += bytes((0x80 + run - 3, data[i]))
            i += run
            continue
        j = i
        while j < n and j - i < 128:
            if j + 2 < n and data[j] == data[j + 1] == data[j + 2]:
                break
            j += 1
        out.append(j - i - 1)
        out += data[i:j]
        i = j
    return bytes(out)


def _unrle_channel(data: bytes, count: int, pos: int = 0) -> tuple[bytes, int]:
    out = bytearray()
    while len(out) < count:
        c = data[pos]
        pos += 1
        if c < 0x80:
            out += data[pos:pos + c + 1]
            pos += c + 1
        else:
            out += bytes((data[pos],)) * (c - 0x80 + 3)
            pos += 1
    return bytes(out[:count]), pos


def to_32bit(im: "Image.Image") -> tuple[bytes, bytes]:
    """RLE-packed R, G, B planes, and the 8-bit mask."""
    r, g, b, a = (bytes(c.getdata()) for c in im.split())
    return _rle_channel(r) + _rle_channel(g) + _rle_channel(b), a


# ---- icns container ----

@dataclass
class IconFamily:
    elements: dict[str, bytes]

    def encode(self) -> bytes:
        return encode_icns(self.elements)


_ORDER = ("ICN#", "ics#", "icl8", "ics8", "ih32", "h8mk", "il32", "l8mk", "is32", "s8mk")


def encode_icns(elements: dict[str, bytes]) -> bytes:
    body = b""
    for t in _ORDER:
        if t in elements:
            d = elements[t]
            body += t.encode("mac_roman") + struct.pack(">I", len(d) + 8) + d
    return b"icns" + struct.pack(">I", len(body) + 8) + body


def parse_icns(data: bytes) -> dict[str, bytes]:
    if data[:4] != b"icns":
        raise ValueError("not an icns resource")
    total = struct.unpack(">I", data[4:8])[0]
    out, pos = {}, 8
    while pos < total:
        t = data[pos:pos + 4].decode("mac_roman")
        n = struct.unpack(">I", data[pos + 4:pos + 8])[0]
        out[t] = data[pos + 8:pos + n]
        pos += n
    return out


def decode_32bit(packed: bytes, size: int) -> tuple[bytes, bytes, bytes]:
    pos, planes = 0, []
    for _ in range(3):
        p, pos = _unrle_channel(packed, size * size, pos)
        planes.append(p)
    return planes[0], planes[1], planes[2]


def convert(src: "Image.Image", linux_badge: bool = False, classic: bool = True) -> IconFamily:
    """An icon family: classic (the drop shadow of Mac OS icons), or the
    artwork as it is, in full size. With linux_badge, every size carries the penguin
    badge that marks a Linux application (icons/badge.py)."""
    _need_pil()
    el = {}
    i48, i32, i16 = (render(src, n, classic) for n in (48, 32, 16))
    if linux_badge:
        from .badge import apply
        i48, i32, i16 = apply(i48), apply(i32), apply(i16)
    el["ih32"], el["h8mk"] = to_32bit(i48)
    el["il32"], el["l8mk"] = to_32bit(i32)
    el["is32"], el["s8mk"] = to_32bit(i16)
    el["icl8"] = to_8bit(i32)
    el["ics8"] = to_8bit(i16)
    el["ICN#"] = to_1bit_with_mask(i32)
    el["ics#"] = to_1bit_with_mask(i16)
    return IconFamily(el)


def preview(family: IconFamily) -> "Image.Image":
    """A strip for checking by eye: 48, 32, 16 (32-bit), 32 and 16 (8-bit),
    32 and 16 (1-bit), each on the classic grey desktop, at 2x."""
    _need_pil()
    el, pal = family.elements, mac_palette()
    tiles = []
    for t, m, s in (("ih32", "h8mk", 48), ("il32", "l8mk", 32), ("is32", "s8mk", 16)):
        r, g, b = decode_32bit(el[t], s)
        im = Image.merge("RGBA", [Image.frombytes("L", (s, s), c) for c in (r, g, b, el[m])])
        tiles.append(im)
    for t, s, mt in (("icl8", 32, "ICN#"), ("ics8", 16, "ics#")):
        im = Image.new("RGBA", (s, s))
        mask = el[mt][s * s // 8:]
        for i, v in enumerate(el[t]):
            bit = (mask[i // 8] >> (7 - i % 8)) & 1
            im.putpixel((i % s, i // s), pal[v] + (255 if bit else 0,))
        tiles.append(im)
    for t, s in (("ICN#", 32), ("ics#", 16)):
        im = Image.new("RGBA", (s, s))
        n = s * s // 8
        for i in range(s * s):
            ib = (el[t][i // 8] >> (7 - i % 8)) & 1
            mb = (el[t][n + i // 8] >> (7 - i % 8)) & 1
            im.putpixel((i % s, i // s), (0, 0, 0, 255) if ib else ((255, 255, 255, 255) if mb else (0, 0, 0, 0)))
        tiles.append(im)
    W = sum(t.size[0] + 8 for t in tiles) + 8
    strip = Image.new("RGBA", (W, 56), (0xCC, 0xCC, 0xCC, 255))
    x = 8
    for t in tiles:
        strip.alpha_composite(t, (x, (56 - t.size[1]) // 2))
        x += t.size[0] + 8
    return strip.resize((W * 2, 112), Image.NEAREST)
