# SPDX-License-Identifier: GPL-2.0-or-later
"""Build the oracle's Results volume, with machfs when it is installed.

The Results volume is a small, unpartitioned HFS image that the oracle VM
gets on a USB stick: programs under test write their results to it, and
for snapshot runs it also carries the programs to run (``Run``) and any
input files (``--put``). It is always made from nothing, so the whole
volume can be written in one go - which is what machfs (MIT licence,
pure Python) does well: 16 MB in about 0.01 s, forks and type/creator
kept (evaluated 2026-12-17, see docs/PROJECT.md). With machfs, snapshot
runs need no hfsutils at all.

Without machfs this falls back to hfsutils (``hformat`` plus ``hcopy``),
so nothing changes for a host that only has those. In-place edits of the
CD-sized boot image stay with hfsutils either way: machfs rewrites the
whole volume and does not handle partition maps.

Usage::

    vol = ResultsVolume("Results")
    vol.mkdirs("Run")
    vol.put_macbinary("Run", blob)
    vol.write(path, size_mb=16)
"""

from __future__ import annotations

import time
from dataclasses import dataclass
from pathlib import Path

from ..mac import macbinary
from . import hfsutil


def have_machfs() -> bool:
    import importlib.util
    return importlib.util.find_spec("machfs") is not None


@dataclass
class _Entry:
    folder: tuple[str, ...]
    name: str
    ftype: bytes
    creator: bytes
    data: bytes
    rsrc: bytes
    flags: int


class ResultsVolume:
    """Files and folders for a fresh Results volume, written at once."""

    def __init__(self, name: str = "Results"):
        self.name = name
        self.folders: list[tuple[str, ...]] = []
        self.files: list[_Entry] = []

    @staticmethod
    def _parts(mac_path: str) -> tuple[str, ...]:
        return tuple(p for p in mac_path.split(":") if p)

    def mkdirs(self, mac_path: str) -> None:
        parts = self._parts(mac_path)
        for i in range(1, len(parts) + 1):
            if parts[:i] not in self.folders:
                self.folders.append(parts[:i])

    def put(self, mac_path: str, name: str, ftype: bytes, creator: bytes,
            data: bytes, rsrc: bytes = b"", finder_flags: int = 0) -> None:
        """Add a file to ``mac_path`` ("" is the volume's root)."""
        folder = self._parts(mac_path)
        if folder:
            self.mkdirs(mac_path)
        self.files.append(_Entry(folder, name, ftype, creator, data, rsrc,
                                 finder_flags))

    def put_macbinary(self, mac_path: str, blob: bytes, name: str | None = None) -> None:
        mb = macbinary.decode(blob)
        self.put(mac_path, name or mb.name, mb.file_type, mb.creator, mb.data,
                 mb.rsrc, mb.finder_flags)

    def write(self, path: Path, size_mb: int, use_machfs: bool | None = None) -> Path:
        """Write the volume to ``path`` (replacing it); returns ``path``."""
        if use_machfs is None:
            use_machfs = have_machfs()
        if use_machfs:
            self._write_machfs(Path(path), size_mb)
        else:
            self._write_hfsutils(Path(path), size_mb)
        return Path(path)

    def _write_machfs(self, path: Path, size_mb: int) -> None:
        import machfs

        vol = machfs.Volume()
        vol.name = self.name
        # Mac OS dates count seconds from 1904 (machfs leaves files at 0)
        now = int(time.time()) + 2082844800
        for parts in self.folders:
            parent = vol
            for p in parts[:-1]:
                parent = parent[p]
            if parts[-1] not in parent:
                parent[parts[-1]] = machfs.Folder()
        for e in self.files:
            parent = vol
            for p in e.folder:
                parent = parent[p]
            f = machfs.File()
            f.type, f.creator = e.ftype, e.creator
            f.data, f.rsrc = e.data, e.rsrc
            f.flags = e.flags
            f.crdate = f.mddate = now
            parent[e.name] = f
        # bootable=False: no boot blocks on a data volume; a desktop
        # database lets the Finder show the volume without rebuilding one
        image = vol.write(size=size_mb * 1024 * 1024, desktopdb=True,
                          bootable=False)
        path.write_bytes(image)

    def _write_hfsutils(self, path: Path, size_mb: int) -> None:
        hfsutil.make_volume(path, self.name, size_mb)
        if not self.folders and not self.files:
            return
        with hfsutil.HFSSession(path) as hfs:
            for parts in self.folders:
                hfs.mkdirs(":".join(parts))
            for e in self.files:
                hfs.put(":".join(e.folder), e.name, e.ftype, e.creator, e.data,
                        e.rsrc, e.flags)
