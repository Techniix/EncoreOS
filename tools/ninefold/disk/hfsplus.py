# SPDX-License-Identifier: GPL-2.0-or-later
"""Read-only HFS+ / HFSX reader (Apple TN1150).

Volume header at byte 1024:

  0x00 signature 'H+' or 'HX'      0x28 blockSize (u32)
  0x2C totalBlocks (u32)           0x50 finderInfo[8] (u32 each)
  0x70 allocationFile ForkData     0xC0 extentsFile ForkData
  0x110 catalogFile ForkData       0x160 attributesFile, 0x1B0 startupFile

A ForkData is logicalSize (u64), clumpSize (u32), totalBlocks (u32) and
eight (startBlock, blockCount) u32 pairs.

finderInfo[0] is the blessed System Folder's directory ID, which is how the
Mac OS finds the folder to boot from regardless of its (localised) name.
"""

from __future__ import annotations

import struct
import unicodedata

from .btree import BTree
from .node import Fork, Node
from .source import Source
from .volume import Volume

EXTENTS_FILE_ID = 3
CATALOG_FILE_ID = 4

REC_FOLDER = 1
REC_FILE = 2
REC_FOLDER_THREAD = 3
REC_FILE_THREAD = 4

FORK_DATA = 0x00
FORK_RSRC = 0xFF


def parse_fork(raw: bytes, offset: int) -> Fork:
    size = struct.unpack_from(">Q", raw, offset)[0]
    extents = []
    for i in range(8):
        start, count = struct.unpack_from(">II", raw, offset + 16 + 8 * i)
        if count:
            extents.append((start, count))
    return Fork(size, extents)


def decode_name(raw: bytes) -> str:
    """HFS+ stores names as decomposed UTF-16BE; present them as NFC.

    The Finder lets users type '/', which Unix paths can't hold; callers that
    write to Linux map it themselves (see pipeline.extract).
    """
    return unicodedata.normalize("NFC", raw.decode("utf-16-be", "replace"))


class HFSPlusVolume(Volume):
    kind = "HFS+"

    def __init__(self, src: Source):
        super().__init__(src)
        vh = src.read_exact(1024, 512)
        sig = vh[0:2]
        if sig not in (b"H+", b"HX"):
            raise ValueError(f"not an HFS+ volume (signature {sig!r})")
        self.kind = "HFSX" if sig == b"HX" else "HFS+"
        self.version = struct.unpack_from(">H", vh, 2)[0]
        self.block_size, self.total_blocks = struct.unpack_from(">II", vh, 0x28)
        self.finder_info = struct.unpack_from(">8I", vh, 0x50)
        self.blessed_folder = self.finder_info[0]
        self.file_count, self.folder_count = struct.unpack_from(">II", vh, 0x20)

        self._extents_fork = parse_fork(vh, 0xC0)
        self._catalog_fork = parse_fork(vh, 0x110)

        # The extents overflow file can never itself overflow (TN1150), so its
        # inline extents are complete. Build it first: the catalog may need it.
        self._overflow: dict[tuple[int, int], list[tuple[int, int, int]]] = {}
        if self._extents_fork.size:
            ext_tree = BTree(self._fork_reader(self._extents_fork), 4096)
            self._load_overflow(ext_tree)

        self._catalog_fork = self._complete_fork(CATALOG_FILE_ID, self._catalog_fork, False)
        catalog = BTree(self._fork_reader(self._catalog_fork), 4096)
        self._load_catalog(catalog)
        self._index()

    # -- private --------------------------------------------------------------

    def _fork_reader(self, fork: Fork):
        """Random access into a fork without reading all of it."""

        def read(offset: int, length: int) -> bytes:
            out = bytearray()
            pos = 0
            bs = self.block_size
            for start, count in fork.extents:
                ext_len = count * bs
                if offset < pos + ext_len and length > 0:
                    inner = max(0, offset - pos)
                    take = min(ext_len - inner, length)
                    out += self.src.read(start * bs + inner, take)
                    offset += take
                    length -= take
                pos += ext_len
                if length <= 0:
                    break
            return bytes(out)

        return read

    def _load_overflow(self, tree: BTree) -> None:
        for rec in tree.leaf_records_iter():
            key_len = struct.unpack_from(">H", rec, 0)[0]
            fork_type, _pad, file_id, start_block = struct.unpack_from(">BBII", rec, 2)
            body = rec[2 + key_len:]
            extents = []
            for i in range(8):
                s, c = struct.unpack_from(">II", body, 8 * i)
                if c:
                    extents.append((s, c))
            self._overflow.setdefault((file_id, fork_type), []).append(
                (start_block, extents)
            )

    def _overflow_extents(self, cnid: int, rsrc: bool) -> list[tuple[int, int]]:
        records = self._overflow.get((cnid, FORK_RSRC if rsrc else FORK_DATA), [])
        out: list[tuple[int, int]] = []
        for _start, extents in sorted(records, key=lambda r: r[0]):
            out.extend(extents)
        return out

    def _load_catalog(self, tree: BTree) -> None:
        for rec in tree.leaf_records_iter():
            key_len = struct.unpack_from(">H", rec, 0)[0]
            parent = struct.unpack_from(">I", rec, 2)[0]
            name_len = struct.unpack_from(">H", rec, 6)[0]
            name = decode_name(rec[8:8 + 2 * name_len])
            body = rec[2 + key_len:]
            rtype = struct.unpack_from(">h", body, 0)[0]
            if rtype == REC_FOLDER:
                valence, cnid = struct.unpack_from(">II", body, 4)
                cdate, mdate = struct.unpack_from(">II", body, 12)
                node = Node(
                    cnid=cnid, parent=parent, name=name, is_dir=True,
                    finder_info=body[48:64], ext_finder_info=body[64:80],
                    create_date=cdate, modify_date=mdate, valence=valence,
                )
            elif rtype == REC_FILE:
                cnid = struct.unpack_from(">I", body, 8)[0]
                cdate, mdate = struct.unpack_from(">II", body, 12)
                node = Node(
                    cnid=cnid, parent=parent, name=name, is_dir=False,
                    finder_info=body[48:64], ext_finder_info=body[64:80],
                    create_date=cdate, modify_date=mdate,
                )
                node.data = self._complete_fork(cnid, parse_fork(body, 88), False)
                node.rsrc = self._complete_fork(cnid, parse_fork(body, 168), True)
            else:
                continue  # thread records only mirror what we already have
            self.nodes[node.cnid] = node
        if 2 in self.nodes:
            self.name = self.nodes[2].name
