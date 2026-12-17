# SPDX-License-Identifier: GPL-2.0-or-later
import pytest

from encoreos.mac import appledouble, pef
from encoreos.mac.cfrg import parse_cfrg
from encoreos.mac.rsrc import ResourceFork, build_resource_fork
from encoreos.mac.vers import parse_vers
from pef_builder import build_cfrg, build_pef, build_vers, pef_hash_word


def test_resource_roundtrip():
    raw = build_resource_fork([
        ("STR ", 128, "hello", b"\x02hi"),
        ("STR ", 129, None, b""),
        ("icns", -16455, None, b"x" * 300),
    ])
    fork = ResourceFork(raw)
    assert set(fork.types) == {"STR ", "icns"}
    assert len(fork) == 3
    assert fork.get("STR ", 128).name == "hello"
    assert fork.get("STR ", 128).data == b"\x02hi"
    assert fork.get("STR ", 129).data == b""
    assert fork.get("icns", -16455).data == b"x" * 300
    assert fork.get("STR ", 999) is None


def test_empty_resource_fork():
    assert len(ResourceFork(b"")) == 0


def test_vers():
    v = parse_vers(build_vers("9.2.2", "9.2.2, Copyright fixture"))
    assert (v.major, v.minor, v.bugfix) == (9, 2, 2)
    assert v.short == "9.2.2" and v.long.startswith("9.2.2")
    assert v.numeric == "9.2.2"


def test_cfrg():
    (m,) = parse_cfrg(build_cfrg("Finder", 1))
    assert m.name == "Finder" and m.usage == "application"
    assert m.where == "data fork" and m.architecture == "pwpc"


def test_pef_imports_exports():
    raw = build_pef(
        {"InterfaceLib": [("NewHandle", 2, False), ("GetMe", 1, True)],
         "WeakLib": [("Maybe", 0, False)]},
        exports=[("main", 2), ("gData", 1), ("Zed", 0), ("Alpha", 2), ("Beta", 2)],
        weak_libs={"WeakLib"},
    )
    c = pef.parse(raw)
    assert c.architecture == "pwpc"
    assert [s.kind for s in c.sections] == ["code", "unpacked data", "loader"]
    lib0, lib1 = c.libraries
    assert lib0.name == "InterfaceLib" and not lib0.weak
    assert [(s.name, s.symbol_class, s.weak) for s in lib0.symbols] == [
        ("NewHandle", "tvector", False), ("GetMe", "data", True)]
    assert lib1.weak and lib1.symbols[0].symbol_class == "code"
    assert {e.name for e in c.exports} == {"main", "gData", "Zed", "Alpha", "Beta"}
    assert c.imported_symbol_count == 3


def test_pef_rejects_non_pef():
    with pytest.raises(pef.PEFError):
        pef.parse(b"\0" * 64)


def test_hash_word_length_field():
    assert pef_hash_word(b"NewHandle") >> 16 == 9


@pytest.mark.parametrize("packed,expected", [
    (bytes([0x24]) + b"ABCD", b"ABCD"),                                  # blockCopy
    (bytes([0x03]), b"\0\0\0"),                                         # zero
    (bytes([0x42, 0x02]) + b"xy", b"xyxyxy"),                           # repeatedBlock
    (bytes([0x62, 0x01, 0x02]) + b"CC" + b"a" + b"b", b"CCaCCbCC"),      # interleave copy
    (bytes([0x81, 0x02, 0x02]) + b"pq" + b"rs", b"\0pq\0rs\0"),         # interleave zero
    (bytes([0x20, 0x81, 0x00]) + b"z" * 128, b"z" * 128),               # long count
])
def test_pidata(packed, expected):
    assert pef.unpack_pidata(packed) == expected


def test_pidata_section_through_container():
    packed = bytes([0x24]) + b"ABCD" + bytes([0x03])
    c = pef.parse(build_pef(pidata=packed))
    data_section = c.sections[1]
    assert data_section.kind == "pattern data"
    out = c.section_data(data_section)
    assert out[:7] == b"ABCD\0\0\0" and len(out) == data_section.total_size


def test_appledouble_roundtrip():
    blob = appledouble.build(b"APPLMACS" + b"\0" * 8, b"\0" * 16, b"RSRC")
    parsed = appledouble.parse(blob)
    assert parsed[appledouble.ENTRY_RSRC] == b"RSRC"
    assert parsed[appledouble.ENTRY_FINDER_INFO][:8] == b"APPLMACS"
