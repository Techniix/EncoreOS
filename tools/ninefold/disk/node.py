# SPDX-License-Identifier: GPL-2.0-or-later
"""Filesystem-independent view of a catalog entry."""

from __future__ import annotations

from dataclasses import dataclass, field


@dataclass
class Fork:
    """One fork of a file: its logical size and the extents holding it.

    ``extents`` is a list of ``(start_block, block_count)`` in allocation
    blocks, already merged with any overflow-file records, in file order.
    """

    size: int
    extents: list[tuple[int, int]] = field(default_factory=list)


@dataclass
class Node:
    """A file or folder on an HFS or HFS+ volume.

    ``name`` is the display name (NFC Unicode). ``finder_info`` is the raw
    16-byte FInfo/DInfo record; ``ext_finder_info`` is FXInfo/DXInfo.
    """

    cnid: int
    parent: int
    name: str
    is_dir: bool
    finder_info: bytes = b"\0" * 16
    ext_finder_info: bytes = b"\0" * 16
    data: Fork | None = None
    rsrc: Fork | None = None
    create_date: int = 0
    modify_date: int = 0
    valence: int = 0

    @property
    def file_type(self) -> str:
        return _ostype(self.finder_info[0:4]) if not self.is_dir else ""

    @property
    def creator(self) -> str:
        return _ostype(self.finder_info[4:8]) if not self.is_dir else ""

    @property
    def finder_flags(self) -> int:
        return int.from_bytes(self.finder_info[8:10], "big")


def _ostype(raw: bytes) -> str:
    """Render a four-char code; Mac Roman keeps codes like 'APPL' readable."""
    return raw.decode("mac_roman")
