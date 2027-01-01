# SPDX-License-Identifier: GPL-2.0-or-later
from pathlib import Path

import pytest

PIL = pytest.importorskip("PIL")
from PIL import Image, ImageDraw  # noqa: E402

from encoreos.icons import convert as ic  # noqa: E402
from encoreos.icons.lookup import cache_key  # noqa: E402


def _logo(size=256):
    im = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.ellipse((16, 16, size - 16, size - 16), fill=(220, 40, 30, 255))
    d.rectangle((size // 2 - 20, 40, size // 2 + 20, size - 40), fill=(255, 255, 255, 255))
    return im


def test_palette_structure():
    pal = ic.mac_palette()
    assert pal[0] == (255, 255, 255) and pal[255] == (0, 0, 0)
    assert pal[214] == (0, 0, 51)         # end of the cube (black is 255)
    assert pal[215] == (0xEE, 0, 0) and pal[245] == (0xEE, 0xEE, 0xEE)


def test_rle_round_trip():
    import random
    rnd = random.Random(1)
    for data in (bytes(1024), bytes(range(256)) * 4,
                 bytes(rnd.choice((0, 0, 0, 7, 200)) for _ in range(1024))):
        packed = ic._rle_channel(data)
        assert ic._unrle_channel(packed, len(data))[0] == data


def test_family_sizes_and_round_trip():
    fam = ic.convert(_logo())
    blob = fam.encode()
    el = ic.parse_icns(blob)
    assert set(el) == {"ICN#", "ics#", "icl8", "ics8", "ih32", "h8mk",
                       "il32", "l8mk", "is32", "s8mk"}
    assert len(el["ICN#"]) == 256 and len(el["ics#"]) == 64
    assert len(el["icl8"]) == 1024 and len(el["ics8"]) == 256
    assert len(el["l8mk"]) == 1024 and len(el["h8mk"]) == 2304 and len(el["s8mk"]) == 256
    r, g, b = ic.decode_32bit(el["il32"], 32)
    assert len(r) == len(g) == len(b) == 1024


def test_logo_kept_and_shadow_outside():
    fam = ic.convert(_logo())
    el = fam.elements
    r, g, b = ic.decode_32bit(el["il32"], 32)
    mask = el["l8mk"]
    centre = 15 * 32 + 8                      # inside the red disc
    assert mask[centre] == 255 and r[centre] > 180 and g[centre] < 90
    # the corner opposite the shadow stays clear; the shadow side has some
    assert mask[0] == 0
    assert any(0 < mask[y * 32 + x] < 255 for y in range(20, 32) for x in range(20, 32))
    # 8-bit: the red disc maps to red-ish palette entries
    pal = ic.mac_palette()
    pr, pg, pb = pal[el["icl8"][centre]]
    assert pr > 150 and pg < 110


def test_preview_strip():
    im = ic.preview(ic.convert(_logo()))
    assert im.size[1] == 112


def test_generic_icons():
    from encoreos.icons.generic import GENERIC, generic
    for kind in GENERIC:
        el = ic.parse_icns(generic(kind).encode())
        assert len(el["icl8"]) == 1024 and max(el["l8mk"]) == 255


def test_svg_without_cairosvg(tmp_path):
    """What the image does: librsvg through ctypes."""
    import io

    import pytest
    from PIL import Image

    from encoreos.icons import svg
    f = tmp_path / "a.svg"
    f.write_text('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 10 10">'
                 '<rect width="5" height="10" fill="#f00"/></svg>')
    try:
        im = Image.open(io.BytesIO(svg.svg_to_png(f, 64)))
    except RuntimeError as e:
        pytest.skip(str(e))
    assert im.size == (64, 64)
    assert im.getpixel((10, 30)) == (255, 0, 0, 255) and im.getpixel((50, 30))[3] == 0
    (tmp_path / "b.svg").write_text("not a drawing")
    with pytest.raises(RuntimeError):
        svg.svg_to_png(tmp_path / "b.svg")


def test_the_images_own_command(tmp_path):
    from encoreos.icons.__main__ import main
    out = tmp_path / "x.icns"
    assert main(["app", "no.such.App", str(out), "--cache", str(tmp_path / "c")]) == 0
    assert out.read_bytes()[:4] == b"icns"


def test_own_artwork_fills_the_icon_without_a_shadow(tmp_path):
    src = Image.new("RGBA", (64, 64), (200, 30, 30, 255))
    own = ic.render(src, 32, classic=False)
    assert own.getpixel((31, 31))[3] == 255          # to the edge
    assert ic.render(src, 32).getpixel((31, 31))[3] < 255
    p = tmp_path / "a.png"
    src.save(p)
    assert len({cache_key(p, b, c) for b in (True, False) for c in (True, False)}) == 4


def test_documents_get_icons_and_kinds(tmp_path):
    from encoreos import addicon
    from encoreos.mac import macbinary
    from encoreos.mac.rsrc import ResourceFork, build_resource_fork
    root = Path(__file__).resolve().parents[2]
    line = next(x for x in (root / "os/icons/icons.txt").read_text().splitlines() if "Linux Windows.bin" in x)
    app = macbinary.encode("Linux Windows", b"APPL", b"EnLW", b"code", build_resource_fork([("SIZE", -1, None, b"x" * 10)]))
    table = root / "host/encored/src/kinds.txt"
    assert (root / "os/icons" / line.split("\t")[2]).resolve() == table
    out = macbinary.decode(addicon.add_icon(app, str(root / "os/icons/linux-windows.png"), str(table)))
    res = {(r.type, r.id): r.data for r in ResourceFork(out.rsrc)}
    kinds = addicon.document_kinds(str(table), "EnLW")
    assert (b"ODT ", "text", "OpenDocument text") in kinds and len(kinds) < 120
    # 'kind': creator, region, 0, count, then type and an even-length string
    data = res[("kind", 128)]
    assert data[:4] == b"EnLW" and int.from_bytes(data[8:10], "big") == len(kinds)
    at, seen = 10, []
    while at < len(data):
        n = data[at + 4]
        seen.append((data[at:at + 4], data[at + 5:at + 5 + n].decode("mac_roman")))
        at += 5 + n + (n + 1) % 2
    assert seen == [(t, k) for t, _, k in kinds]
    # every FREF's icon is in the bundle, and there
    b = res[("BNDL", 128)]
    icons = int.from_bytes(b[12:14], "big") + 1
    assert all(("icl8", 128 + n) in res for n in range(icons))
    for n in range(len(kinds) + 1):
        assert int.from_bytes(res[("FREF", 128 + n)][4:6], "big") < icons
    assert b[14 + icons * 4:18 + icons * 4] == b"FREF"
    assert int.from_bytes(b[18 + icons * 4:20 + icons * 4], "big") == len(kinds)
