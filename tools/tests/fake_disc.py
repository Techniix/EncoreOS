# SPDX-License-Identifier: GPL-2.0-or-later
"""A synthetic "Mac OS 9 install CD" with the same shape as a real one:
a blessed System Folder holding System, Finder, Mac OS ROM and a few
libraries. Every byte is made up; the Finder's PEF imports a mix of
documented, private and weak symbols so the audit has something to find.
"""

from __future__ import annotations

import struct

from encoreos.mac.rsrc import build_resource_fork
from pef_builder import build_cfrg, build_pef, build_vers

FINDER_IMPORTS = {
    "InterfaceLib": [("NewHandle", 2, False), ("DisposeHandle", 2, False),
                     ("FinderPrivateCall", 2, False)],
    "AppearanceLib": [("DrawThemeWindowFrame", 2, True)],
    "FinderSecretLib": [("Mystery", 2, False)],
}


def fake_68k_wdef() -> bytes:
    # Not real 68k code: just words, two of which look like A-traps
    # (_NewHandle 0xA122 twice, _DisposeHandle 0xA023 once).
    return b"\x4e\x56\x00\x00" + b"\xa1\x22" * 2 + b"\xa0\x23" + b"\x4e\x75"


def files() -> dict[str, tuple[bytes, bytes, bytes, bytes]]:
    finder_pef = build_pef(FINDER_IMPORTS, exports=[("main", 2)],
                           weak_libs={"AppearanceLib"})
    finder_rsrc = build_resource_fork([
        ("cfrg", 0, None, build_cfrg("Finder", 1)),
        ("vers", 1, None, build_vers("9.2", "9.2, Copyright fixture", 9, 2, 0)),
        ("WDEF", 128, None, fake_68k_wdef()),
    ])
    interface_pef = build_pef(exports=[("NewHandle", 2), ("DisposeHandle", 2)])
    interface_rsrc = build_resource_fork([("cfrg", 0, None, build_cfrg("InterfaceLib", 0))])
    appearance_pef = build_pef(exports=[("DrawThemeWindowFrame", 2)])
    appearance_rsrc = build_resource_fork([("cfrg", 0, None, build_cfrg("AppearanceLib", 0))])
    system_rsrc = build_resource_fork([
        ("vers", 1, None, build_vers("9.2.2", "9.2.2, Copyright fixture")),
        ("STR ", 128, "greeting", b"\x05hello"),
    ])
    rom_rsrc = build_resource_fork([("vers", 1, None, build_vers("9.6.1", "ROM fixture", 9, 6, 1))])
    return {
        "System Folder:System": (b"zsys", b"MACS", b"", system_rsrc),
        "System Folder:Finder": (b"FNDR", b"MACS", finder_pef, finder_rsrc),
        "System Folder:Mac OS ROM": (b"tbxi", b"chrp", b"<CHRP-BOOT>\n" + b"\0" * 4084, rom_rsrc),
        "System Folder:Extensions:InterfaceLib": (b"shlb", b"cfrg", interface_pef, interface_rsrc),
        "System Folder:Extensions:Appearance Lib": (b"shlb", b"appr", appearance_pef, appearance_rsrc),
        "Mac OS 9 Install:Install Mac OS": (b"APPL", b"inst", b"", b""),
        "Read Me/Help": (b"TEXT", b"ttxt", b"slash in name\r", b""),
    }


INTERFACES_YAML = {
    "MemoryMgr.yaml": """
- function:
    name: NewHandle
    trap: 0xA122
- function:
    name: DisposeHandle
    trap: 0xA023
""",
    "Appearance.yaml": """
- function:
    name: DrawThemeWindowFrame
""",
}


def wrap_hfs_around(hfsplus_image: bytes) -> bytes:
    """Put an HFS wrapper (drEmbedSigWord 'H+') in front of an HFS+ image."""
    head = bytearray(4096)
    mdb = bytearray(162)
    mdb[0:2] = b"BD"
    struct.pack_into(">I", mdb, 0x14, 4096)      # drAlBlkSiz
    struct.pack_into(">H", mdb, 0x1C, 8)         # drAlBlSt: 8 sectors = 4096
    mdb[0x24] = 7
    mdb[0x25:0x2C] = b"Wrapper"
    mdb[0x7C:0x7E] = b"H+"
    struct.pack_into(">HH", mdb, 0x7E, 0, len(hfsplus_image) // 4096)
    head[1024:1024 + 162] = mdb
    return bytes(head) + hfsplus_image


def wrap_apm(volume: bytes, declared_block: int = 512, stride: int = 512,
             unit: int = 512) -> bytes:
    """Wrap a volume in an Apple Partition Map, with configurable (and
    deliberately inconsistent) block size conventions."""
    start_bytes = 64 * 512
    assert start_bytes % unit == 0
    total = start_bytes + len(volume)
    out = bytearray(total)
    struct.pack_into(">2sHI", out, 0, b"ER", declared_block, total // declared_block)

    def entry(i: int, start: int, length: int, name: bytes, ptype: bytes) -> None:
        at = stride * (i + 1)
        struct.pack_into(">2sHIII", out, at, b"PM", 0, 2, start // unit, length // unit)
        out[at + 16:at + 16 + len(name)] = name
        out[at + 48:at + 48 + len(ptype)] = ptype

    entry(0, stride, stride * 2, b"Apple", b"Apple_partition_map")
    entry(1, start_bytes, len(volume), b"MacOS", b"Apple_HFS")
    out[start_bytes:] = volume
    return bytes(out)
