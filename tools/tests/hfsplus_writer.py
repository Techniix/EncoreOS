# SPDX-License-Identifier: GPL-2.0-or-later
"""Minimal HFS+ image writer, for tests only.

Produces a clean, unjournaled HFS+ volume (TN1150) holding folders and
files with data and resource forks. Every image is verified with
``fsck.hfsplus -n`` (hfsprogs) in the test suite, so the reader is tested
against something an independent checker accepts.

Deliberate options for exercising the reader:

* ``fragment``: split each fork's allocation into one-block extents with a
  free block between them, so forks with more than eight extents spill
  into the extents overflow B-tree.
* ``node_size``: a small catalog node size forces multi-level B-trees.

Names must be ASCII here: we sort catalog keys case-insensitively, which
matches HFS+ FastUnicodeCompare only for ASCII.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass, field

BLOCK = 4096
HFS_EPOCH_NOW = 0xE0000000  # an arbitrary fixed date keeps images reproducible


@dataclass
class Entry:
    path: str                      # colon path, e.g. "System Folder:Finder"
    is_dir: bool = False
    ftype: bytes = b"\0\0\0\0"
    creator: bytes = b"\0\0\0\0"
    data: bytes = b""
    rsrc: bytes = b""
    cnid: int = 0
    parent: int = 0
    name: str = ""
    data_ext: list = field(default_factory=list)
    rsrc_ext: list = field(default_factory=list)


def _uni(name: str) -> bytes:
    raw = name.encode("utf-16-be")
    return struct.pack(">H", len(name)) + raw


def _cat_key(parent: int, name: str) -> bytes:
    body = struct.pack(">I", parent) + _uni(name)
    return struct.pack(">H", len(body)) + body


def _sort_key(parent: int, name: str):
    return (parent, name.lower())


def _fork_data(size: int, extents: list) -> bytes:
    total = sum(c for _, c in extents)
    inline = extents[:8]
    out = struct.pack(">QII", size, BLOCK, total)
    for s, c in inline:
        out += struct.pack(">II", s, c)
    out += b"\0" * (8 * (8 - len(inline)))
    return out


class _Alloc:
    def __init__(self, first_free: int, fragment: bool):
        self.next = first_free
        self.fragment = fragment
        self.used: list[tuple[int, int]] = []

    def take(self, nblocks: int) -> list[tuple[int, int]]:
        if nblocks == 0:
            return []
        if not self.fragment:
            ext = [(self.next, nblocks)]
            self.used.append((self.next, nblocks))
            self.next += nblocks
            return ext
        out = []
        for _ in range(nblocks):
            out.append((self.next, 1))
            self.used.append((self.next, 1))
            self.next += 2  # leave a hole so extents can't merge
        return out


def _node(kind: int, height: int, records: list[bytes], node_size: int,
          flink: int = 0, blink: int = 0) -> bytes:
    buf = bytearray(node_size)
    struct.pack_into(">IIbBHH", buf, 0, flink, blink, kind, height, len(records), 0)
    pos = 14
    offsets = []
    for rec in records:
        offsets.append(pos)
        buf[pos:pos + len(rec)] = rec
        pos += len(rec)
    offsets.append(pos)
    if pos + 2 * len(offsets) > node_size:
        raise ValueError("records overflow node")
    for i, off in enumerate(offsets):
        struct.pack_into(">H", buf, node_size - 2 * (i + 1), off)
    return bytes(buf)


def _header_node(node_size: int, total_nodes: int, used_nodes: set[int],
                 depth: int, root: int, leaf_records: int, first_leaf: int,
                 last_leaf: int, max_key_len: int, attributes: int,
                 compare_type: int, clump: int) -> bytes:
    hdr = struct.pack(
        ">HIIIIHHIIHIBBI",
        depth, root, leaf_records, first_leaf, last_leaf, node_size,
        max_key_len, total_nodes, total_nodes - len(used_nodes), 0, clump,
        0, compare_type, attributes,
    ) + b"\0" * 64
    assert len(hdr) == 106
    user = b"\0" * 128
    map_len = node_size - 14 - 106 - 128 - 8
    bitmap = bytearray(map_len)
    for n in used_nodes:
        bitmap[n // 8] |= 0x80 >> (n % 8)
    return _node(1, 0, [hdr, user, bytes(bitmap)], node_size)


def _build_tree(records: list[tuple[bytes, bytes]], node_size: int,
                max_key_len: int, attributes: int, compare_type: int,
                min_nodes: int) -> tuple[bytes, int]:
    """Build a B-tree file from (key, leaf_record) pairs already sorted."""
    nodes: dict[int, bytes] = {}
    next_node = 1

    # Pack leaves.
    leaves: list[list[tuple[bytes, bytes]]] = [[]]
    used = 14 + 2
    for key, rec in records:
        size = len(rec) + 2
        if leaves[-1] and used + size > node_size:
            leaves.append([])
            used = 14 + 2
        leaves[-1].append((key, rec))
        used += size
    if records == []:
        leaves = []

    level: list[tuple[bytes, int]] = []
    leaf_numbers = list(range(next_node, next_node + len(leaves)))
    next_node += len(leaves)
    for i, leaf in enumerate(leaves):
        flink = leaf_numbers[i + 1] if i + 1 < len(leaves) else 0
        blink = leaf_numbers[i - 1] if i > 0 else 0
        nodes[leaf_numbers[i]] = _node(-1, 1, [r for _, r in leaf], node_size, flink, blink)
        level.append((leaf[0][0], leaf_numbers[i]))

    height = 1
    while len(level) > 1:
        height += 1
        groups: list[list[tuple[bytes, int]]] = [[]]
        used = 14 + 2
        for key, child in level:
            size = len(key) + 4 + 2
            if groups[-1] and used + size > node_size:
                groups.append([])
                used = 14 + 2
            groups[-1].append((key, child))
            used += size
        numbers = list(range(next_node, next_node + len(groups)))
        next_node += len(groups)
        new_level = []
        for i, grp in enumerate(groups):
            flink = numbers[i + 1] if i + 1 < len(groups) else 0
            blink = numbers[i - 1] if i > 0 else 0
            recs = [k + struct.pack(">I", c) for k, c in grp]
            nodes[numbers[i]] = _node(0, height, recs, node_size, flink, blink)
            new_level.append((grp[0][0], numbers[i]))
        level = new_level

    root = level[0][1] if level else 0
    depth = height if leaves else 0
    total_nodes = max(min_nodes, next_node)
    # Round the file up to whole allocation blocks.
    per_block = BLOCK // node_size
    total_nodes = -(-total_nodes // per_block) * per_block
    used_nodes = {0} | set(nodes)
    nodes[0] = _header_node(
        node_size, total_nodes, used_nodes, depth, root, len(records),
        leaf_numbers[0] if leaves else 0, leaf_numbers[-1] if leaves else 0,
        max_key_len, attributes, compare_type, BLOCK,
    )
    out = bytearray(total_nodes * node_size)
    for n, raw in nodes.items():
        out[n * node_size:(n + 1) * node_size] = raw
    return bytes(out), total_nodes


def build_image(volume_name: str, entries: list[Entry], blessed: str | None = None,
                size_mb: int = 16, fragment: bool = False,
                catalog_node_size: int = 4096) -> bytes:
    total_blocks = size_mb * 1024 * 1024 // BLOCK

    # Assign CNIDs: folders and files in path order.
    by_path: dict[str, Entry] = {}
    next_id = 16
    for e in sorted(entries, key=lambda e: e.path.count(":")):
        parts = e.path.split(":")
        for i in range(1, len(parts)):
            folder = ":".join(parts[:i])
            if folder not in by_path:
                by_path[folder] = Entry(path=folder, is_dir=True)
        by_path[e.path] = e
    ordered = sorted(by_path.values(), key=lambda e: (e.path.count(":"), e.path))
    for e in ordered:
        e.cnid = next_id
        next_id += 1
        parts = e.path.split(":")
        e.name = parts[-1]
        parent_path = ":".join(parts[:-1])
        e.parent = by_path[parent_path].cnid if parent_path else 2

    # Layout: block 0 = boot blocks + volume header; then allocation file,
    # extents file, catalog file; then fork data; last block = alt header.
    bitmap_blocks = -(-total_blocks // (8 * BLOCK))
    alloc_start = 1
    extents_start = alloc_start + bitmap_blocks
    extents_reserve = 4
    catalog_start = extents_start + extents_reserve
    # Catalog size is computed after building; reserve generously.
    catalog_reserve = 64

    alloc = _Alloc(catalog_start + catalog_reserve, fragment)
    file_count = folder_count = 0
    overflow: list[tuple[bytes, bytes]] = []
    for e in ordered:
        if e.is_dir:
            folder_count += 1
            continue
        file_count += 1
        e.data_ext = alloc.take(-(-len(e.data) // BLOCK))
        e.rsrc_ext = alloc.take(-(-len(e.rsrc) // BLOCK))
        for fork_type, exts in ((0x00, e.data_ext), (0xFF, e.rsrc_ext)):
            spill = exts[8:]
            covered = sum(c for _, c in exts[:8])
            while spill:
                chunk, spill = spill[:8], spill[8:]
                key = struct.pack(">HBBII", 10, fork_type, 0, e.cnid, covered)
                body = b"".join(struct.pack(">II", s, c) for s, c in chunk)
                body += b"\0" * (64 - len(body))
                overflow.append((key, key + body))
                covered += sum(c for _, c in chunk)

    # Catalog records.
    recs: list[tuple[tuple, bytes, bytes]] = []
    children: dict[int, int] = {}
    for e in ordered:
        children[e.parent] = children.get(e.parent, 0) + 1

    def folder_rec(cnid: int, valence: int, dinfo: bytes = b"\0" * 16) -> bytes:
        return (struct.pack(">hHII", 1, 0, valence, cnid)
                + struct.pack(">5I", *([HFS_EPOCH_NOW] * 5))
                + b"\0" * 16 + dinfo + b"\0" * 16 + struct.pack(">II", 0, 0))

    def thread_rec(rtype: int, parent: int, name: str) -> bytes:
        return struct.pack(">hHI", rtype, 0, parent) + _uni(name)

    root_key = _cat_key(1, volume_name)
    recs.append((_sort_key(1, volume_name), root_key, root_key + folder_rec(2, children.get(2, 0))))
    t = _cat_key(2, "")
    recs.append((_sort_key(2, ""), t, t + thread_rec(3, 1, volume_name)))
    for e in ordered:
        key = _cat_key(e.parent, e.name)
        if e.is_dir:
            body = folder_rec(e.cnid, children.get(e.cnid, 0))
            trec = thread_rec(3, e.parent, e.name)
        else:
            finfo = e.ftype + e.creator + b"\0" * 8
            body = (struct.pack(">hHII", 2, 0x0002, 0, e.cnid)
                    + struct.pack(">5I", *([HFS_EPOCH_NOW] * 5))
                    + b"\0" * 16 + finfo + b"\0" * 16 + struct.pack(">II", 0, 0)
                    + _fork_data(len(e.data), e.data_ext)
                    + _fork_data(len(e.rsrc), e.rsrc_ext))
            trec = thread_rec(4, e.parent, e.name)
        recs.append((_sort_key(e.parent, e.name), key, key + body))
        tk = _cat_key(e.cnid, "")
        recs.append((_sort_key(e.cnid, ""), tk, tk + trec))
    recs.sort(key=lambda r: r[0])

    catalog, cat_nodes = _build_tree(
        [(k, r) for _, k, r in recs], catalog_node_size, 516, 6, 0xCF,
        min_nodes=8 * BLOCK // catalog_node_size,
    )
    cat_blocks = len(catalog) // BLOCK
    if cat_blocks > catalog_reserve:
        raise ValueError("catalog larger than reserved space")

    overflow.sort(key=lambda r: struct.unpack_from(">BIi", r[0], 2))
    extents, _ = _build_tree(overflow, BLOCK, 10, 2, 0, min_nodes=1)
    extents_blocks = len(extents) // BLOCK
    if extents_blocks > extents_reserve:
        raise ValueError("extents tree too big for the fixture layout")

    img = bytearray(total_blocks * BLOCK)

    def put(start_block: int, data: bytes) -> None:
        img[start_block * BLOCK:start_block * BLOCK + len(data)] = data

    put(extents_start, extents)
    put(catalog_start, catalog)
    for e in ordered:
        for data, exts in ((e.data, e.data_ext), (e.rsrc, e.rsrc_ext)):
            pos = 0
            for s, c in exts:
                put(s, data[pos:pos + c * BLOCK])
                pos += c * BLOCK

    used = [(0, 1), (alloc_start, bitmap_blocks), (extents_start, extents_blocks),
            (catalog_start, cat_blocks), (total_blocks - 1, 1)] + alloc.used
    bitmap = bytearray(bitmap_blocks * BLOCK)
    used_count = 0
    for s, c in used:
        for b in range(s, s + c):
            bitmap[b // 8] |= 0x80 >> (b % 8)
            used_count += 1
    put(alloc_start, bitmap)

    blessed_id = by_path[blessed].cnid if blessed else 0
    vh = bytearray(512)
    struct.pack_into(">2sHI4sI", vh, 0, b"H+", 4, 0x100, b"10.0", 0)
    struct.pack_into(">4I", vh, 16, *([HFS_EPOCH_NOW] * 4))
    struct.pack_into(">IIIIIIIIIIQ", vh, 32, file_count, folder_count, BLOCK,
                     total_blocks, total_blocks - used_count, alloc.next,
                     BLOCK, BLOCK, next_id, 1, 1)
    struct.pack_into(">8I", vh, 0x50, blessed_id, 0, 0, 0, 0, 0, 0, 0)
    vh[0x70:0x70 + 80] = _fork_data(len(bitmap), [(alloc_start, bitmap_blocks)])
    vh[0xC0:0xC0 + 80] = _fork_data(len(extents), [(extents_start, extents_blocks)])
    vh[0x110:0x110 + 80] = _fork_data(len(catalog), [(catalog_start, cat_blocks)])
    img[1024:1024 + 512] = vh
    img[len(img) - 1024:len(img) - 512] = vh
    return bytes(img)
