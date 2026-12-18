"""cicn decoding and Happy Mac extraction (no Apple data: synthetic icons)."""

import stat
import struct
import sys

import pytest

from encoreos.mac import cicn
from encoreos.pipeline import splash_art


def make_cicn(w=8, h=2, depth=4, pixels=None, mask_rows=None, colours=None):
    rb = (w * depth + 15) // 16 * 2
    mrb = (w + 15) // 16 * 2
    pm = struct.pack(">IH4hHHIIIHHHHIII", 0, 0x8000 | rb, 0, 0, h, w, 0, 0, 0,
                     0x480000, 0x480000, 0, depth, 1, depth, 0, 0, 0)
    assert len(pm) == 50
    mask_bm = struct.pack(">IH4h", 0, mrb, 0, 0, h, w)
    bits_bm = struct.pack(">IH4h", 0, mrb, 0, 0, h, w)
    mask = b"".join(mask_rows or [b"\xff" * mrb] * h)
    colours = colours or [(0, 0, 0), (0xffff, 0, 0), (0, 0xffff, 0)]
    ct = struct.pack(">IHH", 0, 0, len(colours) - 1)
    ct += b"".join(struct.pack(">4H", i, *c) for i, c in enumerate(colours))
    pixels = pixels or bytes(rb * h)
    return pm + mask_bm + bits_bm + b"\0" * 4 + mask + bytes(mrb * h) + ct + pixels


def test_decode_colours_and_mask():
    # row 0: pixels 1,2,0,...; row 1: all 0, masked off on the left half
    rb = 4
    pixels = bytes([0x12, 0x00, 0x00, 0x00]) + bytes(rb)
    data = make_cicn(pixels=pixels, mask_rows=[b"\xff\x00", b"\x0f\x00"])
    icon = cicn.decode(data)
    assert (icon.width, icon.height) == (8, 2)
    px = lambda x, y: icon.rgba[(y * 8 + x) * 4:(y * 8 + x) * 4 + 4]
    assert px(0, 0) == bytes((255, 0, 0, 255))
    assert px(1, 0) == bytes((0, 255, 0, 255))
    assert px(2, 0) == bytes((0, 0, 0, 255))
    assert px(0, 1)[3] == 0 and px(4, 1)[3] == 255


def test_decode_rejects_bad_data():
    with pytest.raises(ValueError):
        cicn.decode(b"short")
    with pytest.raises(ValueError):
        cicn.decode(make_cicn()[:-3])


def test_raw_is_bgra_with_size_header():
    icon = cicn.ColorIcon(1, 1, bytes((1, 2, 3, 255)))
    assert splash_art.to_raw(icon) == struct.pack(">HH", 1, 1) + bytes((3, 2, 1, 255))


def test_rom_resource_through_tbxi_layout(tmp_path):
    # a stand-in for `tbxi dump ROM -o OUT` writing tbxi's Romfile layout
    fake = tmp_path / "tbxi"
    fake.write_text(
        f"#!{sys.executable}\n"
        "import sys, pathlib\n"
        "out = pathlib.Path(sys.argv[sys.argv.index('-o') + 1]) / 'Parcels.src/MacROM.src/Mac68KROM.src'\n"
        "(out / 'Rsrc').mkdir(parents=True)\n"
        "(out / 'Rsrc/cicn_-20020').write_bytes(b'ICON')\n"
        "(out / 'Romfile').write_text(\"type=cicn   id=-20020   name=''   src=Rsrc/cicn_-20020\\n\")\n")
    fake.chmod(fake.stat().st_mode | stat.S_IEXEC)
    rom = tmp_path / "Mac OS ROM"
    rom.write_bytes(b"x")
    assert splash_art.rom_resource(rom, "cicn", -20020, str(fake)) == b"ICON"
    with pytest.raises(LookupError):
        splash_art.rom_resource(rom, "cicn", -20021, str(fake))
