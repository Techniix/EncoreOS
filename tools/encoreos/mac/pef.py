# SPDX-License-Identifier: GPL-2.0-or-later
"""PEF (Preferred Executable Format) container parser.

Reference: Inside Macintosh: Mac OS Runtime Architectures, ch. 8
("PEF Structure"). Everything here follows that chapter's field names.

Container header (40 bytes)::

  tag1 'Joy!', tag2 'peff', architecture ('pwpc' | 'm68k'),
  formatVersion, dateTimeStamp, oldDefVersion, oldImpVersion,
  currentVersion (u32 each), sectionCount, instSectionCount (u16),
  reservedA (u32)

Section headers (28 bytes each)::

  nameOffset (s32), defaultAddress, totalSize, unpackedSize, packedSize,
  containerOffset (u32), sectionKind, shareKind, alignment, reservedA (u8)

The loader section begins with a 56-byte header::

  mainSection (s32), mainOffset, initSection (s32), initOffset,
  termSection (s32), termOffset, importedLibraryCount,
  totalImportedSymbolCount, relocSectionCount, relocInstrOffset,
  loaderStringsOffset, exportHashOffset, exportHashTablePower,
  exportedSymbolCount

followed by imported-library descriptions (24 bytes each), the imported
symbol table (u32 each: flags+class in the top byte, string offset in the
low 24 bits), relocation headers (12 bytes each), relocation
instructions, the loader string table, and the export hash table, export
key table and exported symbol table (10 bytes each).
"""

from __future__ import annotations

import struct
from dataclasses import dataclass, field

SECTION_KINDS = {
    0: "code", 1: "unpacked data", 2: "pattern data", 3: "constant",
    4: "loader", 5: "debug", 6: "executable data", 7: "exception",
    8: "traceback",
}
SHARE_KINDS = {1: "process", 4: "global", 5: "protected"}
SYMBOL_CLASSES = {0: "code", 1: "data", 2: "tvector", 3: "toc", 4: "glue"}

IMPORT_WEAK = 0x80          # in the imported symbol's flag bits
LIB_INIT_BEFORE = 0x80      # imported library options
LIB_WEAK = 0x40


class PEFError(Exception):
    pass


@dataclass(frozen=True)
class Section:
    index: int
    name: str | None
    kind: str
    share: str
    default_address: int
    total_size: int
    unpacked_size: int
    packed_size: int
    container_offset: int
    alignment: int


@dataclass(frozen=True)
class ImportedSymbol:
    name: str
    symbol_class: str
    weak: bool


@dataclass
class ImportedLibrary:
    name: str
    old_imp_version: int
    current_version: int
    weak: bool
    init_before: bool
    symbols: list[ImportedSymbol] = field(default_factory=list)


@dataclass(frozen=True)
class ExportedSymbol:
    name: str
    symbol_class: str
    section: int          # -2 absolute, -3 re-exported import, else index
    value: int


@dataclass
class Container:
    architecture: str
    format_version: int
    timestamp: int
    old_def_version: int
    old_imp_version: int
    current_version: int
    sections: list[Section]
    libraries: list[ImportedLibrary]
    exports: list[ExportedSymbol]
    main: tuple[int, int] | None
    init: tuple[int, int] | None
    term: tuple[int, int] | None
    reloc_section_count: int
    raw: bytes = b""

    def section_data(self, section: Section) -> bytes:
        """Return a section's contents, unpacking pattern-initialized data."""
        packed = self.raw[section.container_offset:
                          section.container_offset + section.packed_size]
        if section.kind == "pattern data":
            data = unpack_pidata(packed)
        else:
            data = packed
        # Zero-fill up to totalSize (the tail is the BSS-like part).
        if len(data) < section.total_size:
            data += b"\0" * (section.total_size - len(data))
        return data

    @property
    def imported_symbol_count(self) -> int:
        return sum(len(lib.symbols) for lib in self.libraries)


def _cstring(table: bytes, offset: int) -> str:
    end = table.find(b"\0", offset)
    if end < 0:
        end = len(table)
    return table[offset:end].decode("mac_roman", "replace")


def is_pef(raw: bytes) -> bool:
    return raw[:8] == b"Joy!peff"


def parse(raw: bytes) -> Container:
    if not is_pef(raw):
        raise PEFError("not a PEF container (missing 'Joy!peff')")
    (arch, fmt, stamp, old_def, old_imp, cur, nsect, _ninst, _res) = struct.unpack_from(
        ">4sIIIIIHHI", raw, 8)
    arch = arch.decode("mac_roman")

    headers = []
    for i in range(nsect):
        at = 40 + 28 * i
        headers.append(struct.unpack_from(">iIIIIIBBBB", raw, at))
    names_at = 40 + 28 * nsect

    sections = []
    for i, (name_off, addr, total, unpacked, packed, coff, kind, share, align, _r) in enumerate(headers):
        name = None
        if name_off != -1:
            name = _cstring(raw, names_at + name_off)
        sections.append(Section(
            i, name, SECTION_KINDS.get(kind, f"kind {kind}"),
            SHARE_KINDS.get(share, f"share {share}"), addr, total, unpacked,
            packed, coff, 1 << align,
        ))

    loader = next((s for s in sections if s.kind == "loader"), None)
    container = Container(arch, fmt, stamp, old_def, old_imp, cur, sections,
                          [], [], None, None, None, 0, raw)
    if loader is None:
        return container

    ld = raw[loader.container_offset:loader.container_offset + loader.packed_size]
    if len(ld) < 56:
        raise PEFError("loader section shorter than its header")
    (main_s, main_o, init_s, init_o, term_s, term_o, nlibs, nsyms, nreloc,
     _reloc_instr, strings_off, hash_off, hash_power, nexports) = struct.unpack_from(
        ">iIiIiIIIIIIIII", ld, 0)
    strings = ld[strings_off:hash_off] if hash_off > strings_off else ld[strings_off:]

    container.main = (main_s, main_o) if main_s >= 0 else None
    container.init = (init_s, init_o) if init_s >= 0 else None
    container.term = (term_s, term_o) if term_s >= 0 else None
    container.reloc_section_count = nreloc

    sym_table_at = 56 + 24 * nlibs
    symbols = []
    for i in range(nsyms):
        word = struct.unpack_from(">I", ld, sym_table_at + 4 * i)[0]
        flags_class = word >> 24
        symbols.append(ImportedSymbol(
            _cstring(strings, word & 0xFFFFFF),
            SYMBOL_CLASSES.get(flags_class & 0x0F, f"class {flags_class & 0x0F}"),
            bool(flags_class & IMPORT_WEAK),
        ))

    for i in range(nlibs):
        name_off, old_v, cur_v, count, first, options = struct.unpack_from(
            ">IIIIIB", ld, 56 + 24 * i)
        lib = ImportedLibrary(
            _cstring(strings, name_off), old_v, cur_v,
            bool(options & LIB_WEAK), bool(options & LIB_INIT_BEFORE),
            symbols[first:first + count],
        )
        container.libraries.append(lib)

    # Exports: hash table (2**power u32), key table (nexports u32), then the
    # exported symbol table (10 bytes each). A key's top 16 bits are the
    # name's length; names are not NUL-terminated in the string table.
    keys_at = hash_off + 4 * (1 << hash_power)
    exports_at = keys_at + 4 * nexports
    for i in range(nexports):
        key = struct.unpack_from(">I", ld, keys_at + 4 * i)[0]
        name_len = key >> 16
        class_name, value, sect = struct.unpack_from(">IIh", ld, exports_at + 10 * i)
        name_off = class_name & 0xFFFFFF
        name = ld[strings_off + name_off:strings_off + name_off + name_len].decode(
            "mac_roman", "replace")
        container.exports.append(ExportedSymbol(
            name, SYMBOL_CLASSES.get((class_name >> 24) & 0x0F, "?"), sect, value))
    return container


# -- pattern-initialized data -------------------------------------------------

def _arg(raw: bytes, pos: int) -> tuple[int, int]:
    """Read a variable-length count: 7 bits per byte, high bit = more."""
    value = 0
    while True:
        b = raw[pos]
        pos += 1
        value = (value << 7) | (b & 0x7F)
        if not b & 0x80:
            return value, pos


def unpack_pidata(raw: bytes) -> bytes:
    out = bytearray()
    pos = 0
    while pos < len(raw):
        op = raw[pos]
        pos += 1
        opcode, count = op >> 5, op & 0x1F
        if count == 0:
            count, pos = _arg(raw, pos)
        if opcode == 0:                     # zero
            out += b"\0" * count
        elif opcode == 1:                   # blockCopy
            out += raw[pos:pos + count]
            pos += count
        elif opcode == 2:                   # repeatedBlock
            repeat, pos = _arg(raw, pos)
            block = raw[pos:pos + count]
            pos += count
            out += block * (repeat + 1)
        elif opcode == 3:                   # interleaveRepeatBlockWithBlockCopy
            custom_size, pos = _arg(raw, pos)
            repeat, pos = _arg(raw, pos)
            common = raw[pos:pos + count]
            pos += count
            for _ in range(repeat):
                out += common + raw[pos:pos + custom_size]
                pos += custom_size
            out += common
        elif opcode == 4:                   # interleaveRepeatBlockWithZero
            custom_size, pos = _arg(raw, pos)
            repeat, pos = _arg(raw, pos)
            zeros = b"\0" * count
            for _ in range(repeat):
                out += zeros + raw[pos:pos + custom_size]
                pos += custom_size
            out += zeros
        else:
            raise PEFError(f"unknown pattern-data opcode {opcode}")
    return bytes(out)
