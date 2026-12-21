# SPDX-License-Identifier: GPL-2.0-or-later
"""Write to HFS volumes with hfsutils (hformat, hmount, hmkdir, hcopy).

EncoreOS's own disk code is read-only; for the oracle VM we only need to
place a few guest programs and make small scratch volumes, which hfsutils
does well. Each call gets a private HOME, because hfsutils keeps its
"current volume" state in ~/.hcwd and parallel runs would collide.
"""

from __future__ import annotations

import os
import shutil
import subprocess
import tempfile
from pathlib import Path

from ..mac import macbinary

TOOLS = ("hformat", "hmount", "humount", "hmkdir", "hcopy", "hattrib")


class HFSUtilsError(Exception):
    pass


def available() -> bool:
    return all(shutil.which(t) for t in TOOLS)


class HFSSession:
    """One mounted HFS volume (optionally a partition of an APM image)."""

    def __init__(self, image: Path, partition: int | None = None):
        if not available():
            raise HFSUtilsError("hfsutils is not installed (apt install hfsutils)")
        self.image = Path(image)
        self.partition = partition
        self._home = tempfile.mkdtemp(prefix="encoreos-hfsutils-")
        self._env = dict(os.environ, HOME=self._home)

    def run(self, *args: str) -> str:
        res = subprocess.run(args, env=self._env, capture_output=True, text=True,
                             timeout=300, stdin=subprocess.DEVNULL)
        if res.returncode != 0:
            raise HFSUtilsError(f"{args[0]} failed: {(res.stderr or res.stdout).strip()}")
        return res.stdout

    def __enter__(self) -> "HFSSession":
        args = ["hmount", str(self.image)]
        if self.partition is not None:
            args.append(str(self.partition))
        self.run(*args)
        return self

    def __exit__(self, *exc) -> None:
        try:
            self.run("humount")
        finally:
            shutil.rmtree(self._home, ignore_errors=True)

    def mkdirs(self, mac_path: str) -> None:
        parts = [p for p in mac_path.split(":") if p]
        for i in range(1, len(parts) + 1):
            path = ":" + ":".join(parts[:i])
            try:
                self.run("hmkdir", path)
            except HFSUtilsError as exc:
                if "exists" not in str(exc).lower():
                    raise

    def put(self, mac_path: str, name: str, ftype: bytes, creator: bytes,
            data: bytes, rsrc: bytes = b"", finder_flags: int = 0) -> None:
        """Copy a file with both forks to ``mac_path`` (a folder)."""
        with tempfile.NamedTemporaryFile(suffix=".bin", dir=self._home, delete=False) as tmp:
            tmp.write(macbinary.encode(name, ftype, creator, data, rsrc, finder_flags))
        parts = [p for p in mac_path.split(":") if p]
        dest = ":" + ":".join(parts + [name])     # "" is the volume's root
        self.run("hcopy", "-m", tmp.name, dest)

    def put_macbinary(self, mac_path: str, blob: bytes, name: str | None = None) -> None:
        mb = macbinary.decode(blob)
        self.put(mac_path, name or mb.name, mb.file_type, mb.creator, mb.data,
                 mb.rsrc, mb.finder_flags)


def make_volume(path: Path, name: str, size_mb: int) -> Path:
    """Create an empty, unpartitioned HFS volume image."""
    if not available():
        raise HFSUtilsError("hfsutils is not installed (apt install hfsutils)")
    with open(path, "wb") as fh:
        fh.truncate(size_mb * 1024 * 1024)
    home = tempfile.mkdtemp(prefix="encoreos-hfsutils-")
    try:
        env = dict(os.environ, HOME=home)
        for args in (["hformat", "-l", name, str(path)], ["humount"]):
            res = subprocess.run(args, env=env, capture_output=True, text=True,
                                 timeout=120, stdin=subprocess.DEVNULL)
            if res.returncode != 0:
                raise HFSUtilsError(f"{args[0]} failed: {res.stderr.strip()}")
    finally:
        shutil.rmtree(home, ignore_errors=True)
    return path


def hfs_partition_number(image: Path) -> int | None:
    """Partition number to pass to ``hmount``.

    hfsutils counts only HFS partitions (1 = the first HFS partition in the
    map), not every map entry. Returns None for an unpartitioned volume.
    """
    from ..disk import apm
    from ..disk.source import Source

    with open(image, "rb") as fh:
        parts = apm.read_partition_map(Source(fh))
    if not parts:
        return None
    return 1 if any(p.is_hfs for p in parts) else None
