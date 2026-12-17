# SPDX-License-Identifier: GPL-2.0-or-later
"""Read-only HFS ("Mac OS Standard") reader.

Master Directory Block at byte 1024 (Inside Macintosh: Files, 2-60):

  0x00 drSigWord 'BD'            0x12 drNmAlBlks (u16)
  0x14 drAlBlkSiz (u32)          0x1C drAlBlSt (u16, in 512-byte sectors)
  0x24 drVN (Str27)              0x5C drFndrInfo[8] (u32 each)
  0x7C drEmbedSigWord            0x7E drEmbedExtent (u16 start, u16 count)
  0x82 drXTFlSize (u32)          0x86 drXTExtRec (3 x u16 pairs)
  0x92 drCTFlSize (u32)          0x96 drCTExtRec (3 x u16 pairs)

If drEmbedSigWord is 'H+', the HFS volume is only a wrapper and the real
volume is HFS+ at drEmbedExtent; ``embedded_hfsplus_offset`` reports where.
"""

from __future__ import annotations

import struct

from .btree import BTree
from .node import Fork, Node
from .source import Source
from .volume import Volume

REC_DIR = 1
REC_FILE = 2

EXTENTS_FILE_ID = 3
CATALOG_FILE_ID = 4


def _ext3(raw: bytes, offset: int) -> list[tuple[int, int]]:
    out = []
    for i in range(3):
        start, count = struct.unpack_from(">HH", raw, offset + 4 * i)
        if count:
            out.append((start, count))
    return out


def decode_name(raw: bytes) -> str:
    return raw.decode("mac_roman")


def embedded_hfsplus_offset(src: Source) -> int | None:
    """Byte offset of an HFS+ volume wrapped inside this HFS volume, if any."""
    mdb = src.read(1024, 162)
    if mdb[0:2] != b"BD" or mdb[0x7C:0x7E] not in (b"H+", b"HX"):
        return None
    al_blk_siz = struct.unpack_from(">I", mdb, 0x14)[0]
    al_bl_st = struct.unpack_from(">H", mdb, 0x1C)[0]
    start, _count = struct.unpack_from(">HH", mdb, 0x7E)
    return al_bl_st * 512 + start * al_blk_siz


class HFSVolume(Volume):
    kind = "HFS"

    def __init__(self, src: Source):
        super().__init__(src)
        mdb = src.read_exact(1024, 162)
        if mdb[0:2] != b"BD":
            raise ValueError(f"not an HFS volume (signature {mdb[0:2]!r})")
        self.block_size = struct.unpack_from(">I", mdb, 0x14)[0]
        self.alloc_base = struct.unpack_from(">H", mdb, 0x1C)[0] * 512
        name_len = mdb[0x24]
        self.name = decode_name(mdb[0x25:0x25 + name_len])
        self.finder_info = struct.unpack_from(">8I", mdb, 0x5C)
        self.blessed_folder = self.finder_info[0]

        xt_size = struct.unpack_from(">I", mdb, 0x82)[0]
        ct_size = struct.unpack_from(">I", mdb, 0x92)[0]
        xt_fork = Fork(xt_size, _ext3(mdb, 0x86))
        ct_fork = Fork(ct_size, _ext3(mdb, 0x96))

        self._overflow: dict[tuple[int, int], list[tuple[int, list]]] = {}
        if xt_size:
            self._load_overflow(BTree(self._fork_reader(xt_fork), 512))
        ct_fork = self._complete_fork(CATALOG_FILE_ID, ct_fork, False)
        self._load_catalog(BTree(self._fork_reader(ct_fork), 512))
        self._index()

    def _fork_reader(self, fork: Fork):
        data_cache: dict[str, bytes] = {}

        def read(offset: int, length: int) -> bytes:
            # HFS B-tree files are small (a few MB at most on a CD), so read
            # the whole fork once and slice it.
            if "all" not in data_cache:
                data_cache["all"] = self.read_fork(fork)
            return data_cache["all"][offset:offset + length]

        return read

    def _load_overflow(self, tree: BTree) -> None:
        for rec in tree.leaf_records_iter():
            key_len = rec[0]
            fork_type = rec[1]
            file_id, start_block = struct.unpack_from(">IH", rec, 2)
            body_at = 1 + key_len
            body_at += body_at & 1
            extents = _ext3(rec, body_at)
            self._overflow.setdefault((file_id, fork_type), []).append(
                (start_block, extents)
            )

    def _overflow_extents(self, cnid: int, rsrc: bool) -> list[tuple[int, int]]:
        records = self._overflow.get((cnid, 0xFF if rsrc else 0x00), [])
        out: list[tuple[int, int]] = []
        for _start, extents in sorted(records, key=lambda r: r[0]):
            out.extend(extents)
        return out

    def _load_catalog(self, tree: BTree) -> None:
        for rec in tree.leaf_records_iter():
            key_len = rec[0]
            if key_len == 0:
                continue  # deleted record
            parent = struct.unpack_from(">I", rec, 2)[0]
            name_len = rec[6]
            name = decode_name(rec[7:7 + name_len])
            body_at = 1 + key_len
            body_at += body_at & 1  # records are word-aligned
            body = rec[body_at:]
            rtype = body[0]
            if rtype == REC_DIR:
                valence, cnid = struct.unpack_from(">HI", body, 4)
                cdate, mdate = struct.unpack_from(">II", body, 10)
                node = Node(
                    cnid=cnid, parent=parent, name=name, is_dir=True,
                    finder_info=body[22:38], ext_finder_info=body[38:54],
                    create_date=cdate, modify_date=mdate, valence=valence,
                )
            elif rtype == REC_FILE:
                cnid = struct.unpack_from(">I", body, 20)[0]
                data_len = struct.unpack_from(">I", body, 26)[0]
                rsrc_len = struct.unpack_from(">I", body, 36)[0]
                cdate, mdate = struct.unpack_from(">II", body, 44)
                # FInfo is 4..20; FXInfo is 56..72 in the file record.
                node = Node(
                    cnid=cnid, parent=parent, name=name, is_dir=False,
                    finder_info=body[4:20], ext_finder_info=body[56:72],
                    create_date=cdate, modify_date=mdate,
                )
                node.data = self._complete_fork(cnid, Fork(data_len, _ext3(body, 74)), False)
                node.rsrc = self._complete_fork(cnid, Fork(rsrc_len, _ext3(body, 86)), True)
            else:
                continue
            self.nodes[node.cnid] = node
        if 2 in self.nodes and not self.name:
            self.name = self.nodes[2].name
