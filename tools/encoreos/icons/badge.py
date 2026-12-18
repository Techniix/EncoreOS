"""The Linux badge: a small penguin over a Linux application's icon.

Owner request (2026-12-18): Linux programs show up in the Finder and the
Application menu like Mac programs, with a way to tell them apart, such
as a little penguin badge over their icons. It sits at the bottom right,
because Mac OS 9 puts the alias arrow at the bottom left.

Original drawing (a generic penguin, not a copy of Tux or any other
mascot), drawn large and reduced, with a white outline so it stays
legible on any icon and at 16x16.
"""

from __future__ import annotations

from PIL import Image, ImageDraw, ImageFilter

_BIG = 128


def _penguin() -> Image.Image:
    s = _BIG
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    # feet, then body, belly, eyes and beak
    d.ellipse((s * .22, s * .80, s * .48, s * .96), fill=(0xF0, 0xA0, 0x10, 255))
    d.ellipse((s * .52, s * .80, s * .78, s * .96), fill=(0xF0, 0xA0, 0x10, 255))
    d.ellipse((s * .16, s * .06, s * .84, s * .90), fill=(0x10, 0x10, 0x18, 255))
    d.ellipse((s * .30, s * .34, s * .70, s * .86), fill=(0xF6, 0xF6, 0xF6, 255))
    d.ellipse((s * .34, s * .20, s * .46, s * .34), fill=(255, 255, 255, 255))
    d.ellipse((s * .54, s * .20, s * .66, s * .34), fill=(255, 255, 255, 255))
    d.ellipse((s * .38, s * .25, s * .44, s * .32), fill=(0, 0, 0, 255))
    d.ellipse((s * .56, s * .25, s * .62, s * .32), fill=(0, 0, 0, 255))
    d.polygon([(s * .40, s * .38), (s * .60, s * .38), (s * .50, s * .48)],
              fill=(0xF0, 0xA0, 0x10, 255))
    return im


def badge(size: int) -> Image.Image:
    """The badge for an icon of `size` pixels (about 40% of it)."""
    b = max(8, round(size * 0.42))
    pen = _penguin().resize((b - 2, b - 2), Image.LANCZOS)
    out = Image.new("RGBA", (b, b), (0, 0, 0, 0))
    out.paste(pen, (1, 1), pen)
    # white outline: the alpha grown by one pixel, under the penguin
    halo = out.getchannel("A").filter(ImageFilter.MaxFilter(3))
    white = Image.new("RGBA", (b, b), (255, 255, 255, 0))
    white.putalpha(halo)
    return Image.alpha_composite(white, out)


def apply(icon: Image.Image) -> Image.Image:
    """The icon with the badge at its bottom right."""
    size = icon.size[0]
    b = badge(size)
    out = icon.copy()
    out.alpha_composite(b, (size - b.size[0], size - b.size[1]))
    return out
