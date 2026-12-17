# SPDX-License-Identifier: GPL-2.0-or-later
"""Open a disc image and find the Mac volumes inside it."""

from __future__ import annotations

from dataclasses import dataclass, field
from pathlib import Path
from typing import BinaryIO

from . import apm
from .hfs import HFSVolume, embedded_hfsplus_offset
from .hfsplus import HFSPlusVolume
from .source import Source
from .volume import Volume


@dataclass
class Image:
    path: Path
    layout: str                     # "apm", "bare" or "none"
    partitions: list = field(default_factory=list)
    volumes: list[Volume] = field(default_factory=list)
    _fh: BinaryIO | None = None

    def close(self) -> None:
        if self._fh:
            self._fh.close()
            self._fh = None

    def __enter__(self) -> "Image":
        return self

    def __exit__(self, *exc) -> None:
        self.close()

    @property
    def boot_volume(self) -> Volume | None:
        """The first volume with a blessed System Folder, else the first one."""
        for vol in self.volumes:
            if vol.system_folder is not None:
                return vol
        return self.volumes[0] if self.volumes else None


def open_volume(src: Source) -> Volume | None:
    """Open whatever HFS-family volume starts at ``src`` offset 0."""
    sig = src.read(1024, 2)
    if sig in (b"H+", b"HX"):
        return HFSPlusVolume(src)
    if sig == b"BD":
        inner = embedded_hfsplus_offset(src)
        if inner is not None:
            return HFSPlusVolume(src.window(inner))
        return HFSVolume(src)
    return None


def open_image(path: str | Path) -> Image:
    path = Path(path)
    fh = open(path, "rb")
    src = Source(fh)
    image = Image(path=path, layout="none", _fh=fh)

    parts = apm.read_partition_map(src)
    if parts:
        image.layout = "apm"
        image.partitions = parts
        for part in parts:
            if not part.is_hfs:
                continue
            vol = open_volume(src.window(part.start, part.length))
            if vol is not None:
                image.volumes.append(vol)
    if not image.volumes:
        vol = open_volume(src)
        if vol is not None:
            image.layout = "bare" if image.layout == "none" else image.layout
            image.volumes.append(vol)
    return image
