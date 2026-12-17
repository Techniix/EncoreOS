# SPDX-License-Identifier: GPL-2.0-or-later
"""Behaviour shared by the HFS and HFS+ readers.

Subclasses fill ``self.nodes`` (CNID -> Node) and implement
``_overflow_extents``; this class provides path lookup, directory listing
and fork reading.
"""

from __future__ import annotations

from typing import Iterator

from .node import Fork, Node
from .source import Source

ROOT_PARENT_ID = 1
ROOT_FOLDER_ID = 2


class Volume:
    kind = "?"

    def __init__(self, src: Source):
        self.src = src
        self.name = ""
        self.block_size = 0
        # Byte offset of allocation block 0 within ``src``. HFS+ uses 0;
        # HFS volumes start their allocation blocks at drAlBlSt sectors.
        self.alloc_base = 0
        self.blessed_folder = 0
        self.finder_info: tuple[int, ...] = ()
        self.nodes: dict[int, Node] = {}
        self._children: dict[int, list[int]] = {}

    # -- construction helpers -------------------------------------------------

    def _index(self) -> None:
        self._children = {}
        for node in self.nodes.values():
            self._children.setdefault(node.parent, []).append(node.cnid)
        for kids in self._children.values():
            kids.sort(key=lambda c: self.nodes[c].name.casefold())

    def _overflow_extents(self, cnid: int, rsrc: bool) -> list[tuple[int, int]]:
        raise NotImplementedError

    def _complete_fork(self, cnid: int, fork: Fork, rsrc: bool) -> Fork:
        """Append overflow extents if the inline ones don't cover the fork."""
        if self.block_size == 0 or fork.size == 0:
            return fork
        needed = -(-fork.size // self.block_size)
        have = sum(count for _, count in fork.extents)
        if have < needed:
            fork.extents = fork.extents + self._overflow_extents(cnid, rsrc)
        return fork

    # -- navigation -----------------------------------------------------------

    @property
    def root(self) -> Node:
        return self.nodes[ROOT_FOLDER_ID]

    def children(self, cnid: int) -> list[Node]:
        return [self.nodes[c] for c in self._children.get(cnid, [])]

    def child(self, cnid: int, name: str) -> Node | None:
        want = name.casefold()
        for node in self.children(cnid):
            if node.name.casefold() == want:
                return node
        return None

    def lookup(self, path: str) -> Node | None:
        """Resolve a colon-separated Mac path relative to the volume root.

        ``"System Folder:Finder"`` and ``":System Folder:Finder"`` both work;
        a leading volume name is accepted too.
        """
        parts = [p for p in path.split(":") if p]
        node = self.root
        if parts and parts[0].casefold() == self.name.casefold():
            if self.child(node.cnid, parts[0]) is None:
                parts = parts[1:]
        for part in parts:
            nxt = self.child(node.cnid, part)
            if nxt is None:
                return None
            node = nxt
        return node

    def path_of(self, node: Node) -> str:
        parts = []
        while node.cnid != ROOT_FOLDER_ID:
            parts.append(node.name)
            parent = self.nodes.get(node.parent)
            if parent is None:
                break
            node = parent
        return ":".join(reversed(parts))

    def walk(self, start: Node | None = None) -> Iterator[Node]:
        """Depth-first walk, folders before their contents."""
        stack = [start or self.root]
        while stack:
            node = stack.pop()
            yield node
            if node.is_dir:
                stack.extend(reversed(self.children(node.cnid)))

    @property
    def system_folder(self) -> Node | None:
        """The blessed System Folder (Finder info word 0), if any."""
        return self.nodes.get(self.blessed_folder) if self.blessed_folder else None

    # -- fork data --------------------------------------------------------------

    def read_fork(self, fork: Fork | None) -> bytes:
        if fork is None or fork.size == 0:
            return b""
        chunks = []
        remaining = fork.size
        for start, count in fork.extents:
            if remaining <= 0:
                break
            length = min(count * self.block_size, remaining)
            chunks.append(
                self.src.read_exact(self.alloc_base + start * self.block_size, length)
            )
            remaining -= length
        if remaining > 0:
            raise EOFError(f"fork extents cover {fork.size - remaining} of {fork.size} bytes")
        return b"".join(chunks)

    def read_data(self, node: Node) -> bytes:
        return self.read_fork(node.data)

    def read_rsrc(self, node: Node) -> bytes:
        return self.read_fork(node.rsrc)
