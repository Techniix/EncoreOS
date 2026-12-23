"""Startup artwork taken from the user's own Mac OS ROM file, at build time.

The Happy Mac a New World Mac shows on its grey startup screen is a colour
icon in the Toolbox ROM inside the "Mac OS ROM" file: 'cicn' -20020 among
the 68K ROM's resources (the three after it are the floppy, "?" floppy and
"X" floppy). tbxi (MIT) unpacks the ROM file; :mod:`encoreos.mac.cicn`
decodes the icon. The result goes into the build output (the initramfs),
never into the repository (docs/clean-room.md).

The splash reads ``happymac.raw``: width and height as big-endian 16-bit
numbers, then width * height pixels as B, G, R, A bytes (the framebuffer's
order), alpha 0 or 255.
"""

from __future__ import annotations

import importlib.util
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

from ..mac import cicn

HAPPY_MAC_ID = -20020


def rom_resource(rom: Path, rtype: str, rid: int, tbxi: str | None = None) -> bytes:
    """One resource of the ROM's 68K resource map, through `tbxi dump`."""
    tool = [tbxi or shutil.which("tbxi") or ""]
    if not tool[0]:
        if importlib.util.find_spec("tbxi") is None:        # the image has it as modules only
            raise RuntimeError("tbxi is not installed (pip install tbxi)")
        tool = [sys.executable, "-m", "tbxi"]
    with tempfile.TemporaryDirectory(prefix="encoreos-rom-") as tmp:
        dump = Path(tmp) / "dump"
        res = subprocess.run([*tool, "dump", str(rom), "-o", str(dump)],
                             capture_output=True, text=True, timeout=300)
        if res.returncode != 0:
            raise RuntimeError(f"tbxi dump failed: {res.stderr.strip()[:300]}")
        for romfile in dump.rglob("Romfile"):
            for line in romfile.read_text(errors="replace").splitlines():
                f = dict(x.split("=", 1) for x in line.split() if "=" in x)
                if f.get("type") == rtype and f.get("id") == str(rid) and "src" in f:
                    return (romfile.parent / f["src"]).read_bytes()
    raise LookupError(f"no '{rtype}' {rid} in {rom}")


def to_raw(icon: cicn.ColorIcon) -> bytes:
    out = bytearray(struct.pack(">HH", icon.width, icon.height))
    px = icon.rgba
    for i in range(0, len(px), 4):
        r, g, b, a = px[i:i + 4]
        out += bytes((b, g, r, a))
    return bytes(out)


def happy_mac(rom: Path, tbxi: str | None = None) -> cicn.ColorIcon:
    return cicn.decode(rom_resource(rom, "cicn", HAPPY_MAC_ID, tbxi))


def main(argv: list[str]) -> int:
    """ROM OUT_FILE: used by the session on the person's own disk."""
    if len(argv) != 2:
        print("usage: python3 -m encoreos.pipeline.splash_art ROM OUT_FILE", file=sys.stderr)
        return 2
    out = Path(argv[1])
    try:
        raw = to_raw(happy_mac(Path(argv[0])))
    except (RuntimeError, LookupError, OSError, ValueError, subprocess.SubprocessError) as e:
        print(f"no Happy Mac: {e}", file=sys.stderr)
        return 1
    tmp = out.with_name(out.name + ".new")
    tmp.write_bytes(raw)
    tmp.replace(out)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
