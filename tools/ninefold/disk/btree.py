# SPDX-License-Identifier: GPL-2.0-or-later
"""Read-only B*-tree walker shared by HFS and HFS+.

Both formats use the same node layout (Inside Macintosh: Files, ch. 2;
Apple TN1150 "HFS Plus Volume Format"):

* a 14-byte node descriptor: fLink, bLink (u32), kind (s8), height (u8),
  numRecords (u16), reserved (u16);
* records packed from offset 14 upward;
* a table of u16 record offsets growing down from the end of the node,
  with one extra entry pointing at free space.

Node 0 is the header node; its first record carries ``firstLeafNode``.
Leaf nodes (kind -1) are chained through ``fLink``. We only ever need a
full scan of the leaves, so no key comparison is implemented here: this
keeps the reader independent of HFS+ case-folding tables and of HFS's
Mac Roman sort order, both of which are easy to get subtly wrong.
"""

from __future__ import annotations

import struct
from typing import Callable, Iterator

NODE_LEAF = -1
NODE_INDEX = 0
NODE_HEADER = 1
NODE_MAP = 2


class BTreeError(Exception):
    pass


class BTree:
    """A B-tree stored in a file whose bytes come from ``read_file``."""

    def __init__(self, read_file: Callable[[int, int], bytes], node_size_hint: int):
        self._read = read_file
        # The header node is always node 0, and its descriptor + header record
        # fit in 512 bytes, so read that much before we know the node size.
        head = read_file(0, 512)
        if len(head) < 14 + 106:
            raise BTreeError("B-tree file too small")
        kind = struct.unpack_from(">b", head, 8)[0]
        if kind != NODE_HEADER:
            raise BTreeError(f"node 0 is kind {kind}, expected header")
        (
            self.depth,
            self.root,
            self.leaf_records,
            self.first_leaf,
            self.last_leaf,
            self.node_size,
            self.max_key_length,
            self.total_nodes,
            self.free_nodes,
        ) = struct.unpack_from(">HIIIIHHII", head, 14)
        if self.node_size not in (512, 1024, 2048, 4096, 8192, 16384, 32768):
            self.node_size = node_size_hint
        hdr = read_file(0, self.node_size)
        # keyCompareType (u8) lives at offset 14 + 37 in the header record;
        # it is only meaningful on HFS+/HFSX.
        self.key_compare_type = hdr[14 + 37] if len(hdr) > 51 else 0

    def node(self, number: int) -> bytes:
        raw = self._read(number * self.node_size, self.node_size)
        if len(raw) != self.node_size:
            raise BTreeError(f"node {number} is truncated")
        return raw

    def records(self, raw: bytes) -> list[bytes]:
        count = struct.unpack_from(">H", raw, 10)[0]
        size = len(raw)
        offsets = [
            struct.unpack_from(">H", raw, size - 2 * (i + 1))[0]
            for i in range(count + 1)
        ]
        out = []
        for i in range(count):
            start, end = offsets[i], offsets[i + 1]
            if not 14 <= start <= end <= size:
                raise BTreeError(f"bad record offsets {start}..{end}")
            out.append(raw[start:end])
        return out

    def leaf_records_iter(self) -> Iterator[bytes]:
        """Yield every leaf record in key order."""
        number = self.first_leaf
        seen = set()
        while number:
            if number in seen:
                raise BTreeError(f"leaf chain loops at node {number}")
            seen.add(number)
            raw = self.node(number)
            kind = struct.unpack_from(">b", raw, 8)[0]
            if kind != NODE_LEAF:
                raise BTreeError(f"node {number} in leaf chain has kind {kind}")
            yield from self.records(raw)
            number = struct.unpack_from(">I", raw, 0)[0]
