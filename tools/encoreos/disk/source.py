# SPDX-License-Identifier: GPL-2.0-or-later
"""Random-access byte sources.

Volumes are read through a ``Source`` so that a partition or an embedded
HFS+ volume can be presented as if it started at offset 0 of its own file.
"""

from __future__ import annotations

import os
from typing import BinaryIO


class Source:
    """A read-only window ``[base, base + size)`` over a file object."""

    def __init__(self, fh: BinaryIO, base: int = 0, size: int | None = None):
        self._fh = fh
        self.base = base
        if size is None:
            fh.seek(0, os.SEEK_END)
            size = fh.tell() - base
        self.size = size

    def read(self, offset: int, length: int) -> bytes:
        if offset < 0 or length < 0:
            raise ValueError("negative offset or length")
        if offset >= self.size:
            return b""
        length = min(length, self.size - offset)
        self._fh.seek(self.base + offset)
        return self._fh.read(length)

    def read_exact(self, offset: int, length: int) -> bytes:
        data = self.read(offset, length)
        if len(data) != length:
            raise EOFError(
                f"short read at {offset:#x}: wanted {length}, got {len(data)}"
            )
        return data

    def window(self, offset: int, size: int | None = None) -> "Source":
        """A sub-window relative to this one."""
        if size is None:
            size = self.size - offset
        return Source(self._fh, self.base + offset, size)
