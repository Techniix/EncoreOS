# SPDX-License-Identifier: GPL-2.0-or-later
"""Build test disc images with tools that are independent of our readers.

* HFS images come from hfsutils (``hformat``/``hcopy``/``hattrib``), a
  separate implementation, so reader bugs can't cancel out writer bugs.
* HFS+ images come from ``hfsplus_writer`` (our own, test-only) and are
  checked by ``fsck.hfsplus`` from hfsprogs before any reader test uses them.

No Apple software is involved: every file is synthetic.
"""

from __future__ import annotations

import shutil
import struct
import subprocess
from pathlib import Path


def have(tool: str) -> bool:
    return shutil.which(tool) is not None


def crc16_xmodem(data: bytes) -> int:
    crc = 0
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) if crc & 0x8000 else (crc << 1)
            crc &= 0xFFFF
    return crc


def macbinary(name: str, ftype: bytes, creator: bytes, data: bytes, rsrc: bytes) -> bytes:
    """Encode a MacBinary II file (so hcopy -m keeps both forks)."""
    hdr = bytearray(128)
    raw_name = name.encode("mac_roman")
    hdr[1] = len(raw_name)
    hdr[2:2 + len(raw_name)] = raw_name
    hdr[65:69] = ftype
    hdr[69:73] = creator
    struct.pack_into(">II", hdr, 83, len(data), len(rsrc))
    hdr[122] = 129
    hdr[123] = 129
    struct.pack_into(">H", hdr, 124, crc16_xmodem(bytes(hdr[:124])))

    def pad(b: bytes) -> bytes:
        return b + b"\0" * (-len(b) % 128)

    return bytes(hdr) + pad(data) + pad(rsrc)


def run(*args: str, cwd: Path | None = None, env: dict | None = None) -> str:
    res = subprocess.run(
        args, cwd=cwd, env=env, capture_output=True, text=True, timeout=60,
        stdin=subprocess.DEVNULL,
    )
    if res.returncode != 0:
        raise RuntimeError(f"{' '.join(args)} failed: {res.stderr or res.stdout}")
    return res.stdout


def make_hfs_image(path: Path, files: dict[str, tuple[bytes, bytes, bytes, bytes]],
                   volume: str = "Test CD", size_mb: int = 8,
                   bless: str | None = None, workdir: Path | None = None) -> Path:
    """Create an HFS image with hfsutils.

    ``files`` maps a colon path (folders created as needed) to
    ``(type, creator, data, rsrc)``.
    """
    workdir = workdir or path.parent
    env = {"HOME": str(workdir), "PATH": "/usr/bin:/bin:/usr/sbin:/sbin"}
    with open(path, "wb") as fh:
        fh.truncate(size_mb * 1024 * 1024)
    run("hformat", "-l", volume, str(path), cwd=workdir, env=env)
    made = set()
    for mac_path, (ftype, creator, data, rsrc) in files.items():
        parts = mac_path.split(":")
        for i in range(1, len(parts)):
            folder = ":" + ":".join(parts[:i])
            if folder not in made:
                run("hmkdir", folder, cwd=workdir, env=env)
                made.add(folder)
        blob = workdir / "mb.bin"
        blob.write_bytes(macbinary(parts[-1], ftype, creator, data, rsrc))
        run("hcopy", "-m", str(blob), ":" + mac_path, cwd=workdir, env=env)
    if bless:
        run("hattrib", "-b", ":" + bless, cwd=workdir, env=env)
    run("humount", cwd=workdir, env=env)
    return path
