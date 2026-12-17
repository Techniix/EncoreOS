# SPDX-License-Identifier: GPL-2.0-or-later
"""Build small synthetic PEF containers for tests (no Apple code involved).

The layout follows Mac OS Runtime Architectures ch. 8, including the export
hash words, so ``encoreos.mac.pef`` is tested against spec-shaped input.
"""

from __future__ import annotations

import struct


def pef_hash_word(name: bytes) -> int:
    """PEF export hash (PEFComputeHashWord in PEFBinaryFormat.h)."""
    value = 0
    for b in name:
        value = ((value << 1) - (value >> 16)) & 0xFFFFFFFF
        value ^= b
    return ((len(name) << 16) | ((value ^ (value >> 16)) & 0xFFFF)) & 0xFFFFFFFF


def build_pef(imports: dict[str, list[tuple[str, int, bool]]] | None = None,
              exports: list[tuple[str, int]] | None = None,
              weak_libs: set[str] | None = None,
              code: bytes = b"\x4e\x80\x00\x20" * 4,      # blr x4
              data: bytes = b"\0" * 16,
              pidata: bytes | None = None,
              arch: bytes = b"pwpc") -> bytes:
    """``imports``: library -> [(symbol, class, weak)];
    ``exports``: [(symbol, class)] (all in section 1, value 0)."""
    imports = imports or {}
    exports = exports or []
    weak_libs = weak_libs or set()

    strings = bytearray()

    def add_string(s: str, terminate: bool = True) -> int:
        off = len(strings)
        strings.extend(s.encode("mac_roman"))
        if terminate:
            strings.append(0)
        return off

    lib_descs = bytearray()
    sym_table = bytearray()
    first = 0
    for lib, syms in imports.items():
        name_off = add_string(lib)
        options = 0x40 if lib in weak_libs else 0
        lib_descs += struct.pack(">IIIIIBBH", name_off, 0, 0, len(syms), first, options, 0, 0)
        for sym, klass, weak in syms:
            off = add_string(sym)
            flags = (0x80 if weak else 0) | klass
            sym_table += struct.pack(">I", (flags << 24) | off)
        first += len(syms)

    export_offs = [(add_string(name, terminate=False), name, klass) for name, klass in exports]

    nlibs = len(imports)
    nsyms = first
    nexports = len(exports)
    power = 0
    while (1 << power) < max(1, nexports):
        power += 1

    header_len = 56
    reloc_headers = b""
    reloc_instr_off = header_len + len(lib_descs) + len(sym_table) + len(reloc_headers)
    strings_off = reloc_instr_off  # no relocation instructions
    hash_off = strings_off + len(strings)
    hash_off += (-hash_off) % 4

    # Hash table: chain counts/first indexes. We sort exports by bucket so
    # each bucket's chain is contiguous, as the spec requires.
    buckets: dict[int, list] = {}
    for off, name, klass in export_offs:
        hw = pef_hash_word(name.encode("mac_roman"))
        idx = (hw ^ (hw >> power)) & ((1 << power) - 1) if power else 0
        buckets.setdefault(idx, []).append((hw, off, name, klass))
    hash_table = bytearray()
    key_table = bytearray()
    sym_exports = bytearray()
    index = 0
    for b in range(1 << power):
        chain = buckets.get(b, [])
        hash_table += struct.pack(">I", (len(chain) << 18) | index)
        for hw, off, _name, klass in chain:
            key_table += struct.pack(">I", hw)
            sym_exports += struct.pack(">IIh", (klass << 24) | off, 0, 1)
            index += 1

    loader = bytearray(struct.pack(
        ">iIiIiIIIIIIIII", -1, 0, -1, 0, -1, 0, nlibs, nsyms, 0,
        reloc_instr_off, strings_off, hash_off, power, nexports))
    loader += lib_descs + sym_table + reloc_headers + strings
    loader += b"\0" * (hash_off - len(loader))
    loader += hash_table + key_table + sym_exports

    if pidata is not None:
        sections = [(b"code", 0, code), (b"data", 2, pidata), (None, 4, bytes(loader))]
    else:
        sections = [(b"code", 0, code), (b"data", 1, data), (None, 4, bytes(loader))]

    names = bytearray()
    headers = bytearray()
    body = bytearray()
    body_start = 40 + 28 * len(sections)
    name_offsets = []
    for name, _k, _b in sections:
        if name is None:
            name_offsets.append(-1)
        else:
            name_offsets.append(len(names))
            names += name + b"\0"
    body_start += len(names)
    body_start += (-body_start) % 16
    pos = body_start
    for i, (name, kind, blob) in enumerate(sections):
        total = len(blob) if kind != 2 else 64
        headers += struct.pack(">iIIIIIBBBB", name_offsets[i], 0, total, total,
                               len(blob), pos, kind, 1 if kind != 0 else 4, 4, 0)
        body += blob + b"\0" * ((-len(blob)) % 16)
        pos = body_start + len(body)

    container = struct.pack(">4s4s4sIIIIIHHI", b"Joy!", b"peff", arch, 1, 0, 0, 0,
                            0x00010000, len(sections), 2, 0)
    raw = bytearray(container) + headers + names
    raw += b"\0" * (body_start - len(raw))
    raw += body
    return bytes(raw)


def build_cfrg(name: str, usage: int, length: int = 0, offset: int = 0) -> bytes:
    raw_name = name.encode("mac_roman")
    member = bytearray(struct.pack(">4sHBBIIIHBBIIIHHH", b"pwpc", 0, 0, 0, 0x00010000,
                                   0, 0, 0, usage, 1, offset, length, 0, 0, 0, 0))
    member += bytes([len(raw_name)]) + raw_name
    member += b"\0" * ((-len(member)) % 4)
    struct.pack_into(">H", member, 40, len(member))
    header = struct.pack(">IIIIIIII", 0, 0, 1, 0, 0, 0, 0, 1)
    return header + bytes(member)


def build_vers(short: str, long: str, major: int = 9, minor: int = 2, bug: int = 2) -> bytes:
    def bcd(v: int) -> int:
        return ((v // 10) << 4) | (v % 10)

    s = short.encode("mac_roman")
    lg = long.encode("mac_roman")
    return bytes([bcd(major), (minor << 4) | bug, 0x80, 0]) + b"\0\0" + \
        bytes([len(s)]) + s + bytes([len(lg)]) + lg
