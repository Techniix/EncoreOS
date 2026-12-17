# SPDX-License-Identifier: GPL-2.0-or-later
"""Find every code fragment in an extracted System Folder, and every
PowerPC library inside the Mac OS ROM file.

Fragments come from 'cfrg' 0 resources (pointing into the data fork).
The NewWorld ROM's libraries (InterfaceLib's implementation, NameRegistry,
DriverServices and so on) live in its "parcels"; we unpack those with
tbxi (https://github.com/elliotnunn/tbxi, MIT) when it is installed and
scan its output for PEF containers.
"""

from __future__ import annotations

import shutil
import subprocess
import tempfile
from dataclasses import dataclass, field
from pathlib import Path

from ..mac import pef
from ..mac.cfrg import parse_cfrg
from ..mac.rsrc import ResourceFork
from ..pipeline.extract import iter_extracted


@dataclass
class Fragment:
    name: str             # the fragment (library) name CFM links against
    source: str           # where it came from (Mac path or ROM parcel)
    usage: str
    container: pef.Container
    file_type: str = ""


@dataclass
class FragmentSet:
    fragments: list[Fragment] = field(default_factory=list)
    errors: list[str] = field(default_factory=list)

    def providers(self) -> dict[str, list[Fragment]]:
        out: dict[str, list[Fragment]] = {}
        for frag in self.fragments:
            out.setdefault(frag.name, []).append(frag)
        return out


def fragments_in_file(mac_path: str, file_type: str, data: bytes, rsrc: bytes,
                      out: FragmentSet) -> None:
    if not rsrc:
        return
    try:
        fork = ResourceFork(rsrc)
    except Exception as exc:  # noqa: BLE001
        out.errors.append(f"{mac_path}: resource fork unreadable ({exc})")
        return
    res = fork.get("cfrg", 0)
    if res is None:
        return
    try:
        members = parse_cfrg(res.data)
    except ValueError as exc:
        out.errors.append(f"{mac_path}: bad cfrg ({exc})")
        return
    for m in members:
        if m.where != "data fork":
            continue  # resource-based fragments are rare on OS 9; noted later
        end = m.offset + m.length if m.length else len(data)
        blob = data[m.offset:end]
        if not pef.is_pef(blob):
            out.errors.append(f"{mac_path}: fragment {m.name!r} is not PEF")
            continue
        try:
            container = pef.parse(blob)
        except Exception as exc:  # noqa: BLE001
            out.errors.append(f"{mac_path}: fragment {m.name!r} unparseable ({exc})")
            continue
        out.fragments.append(Fragment(m.name or mac_path.split(":")[-1], mac_path,
                                      m.usage, container, file_type))


def scan_extracted(extract_dir: Path) -> FragmentSet:
    out = FragmentSet()
    for entry, data, rsrc in iter_extracted(extract_dir):
        fragments_in_file(entry["mac_path"], entry.get("type", ""), data, rsrc, out)
    return out


def scan_rom(rom_data: bytes, out: FragmentSet, tbxi: str | None = None) -> bool:
    """Unpack the Mac OS ROM with tbxi and add every PEF library found.

    Returns False (and records why) when tbxi is unavailable or fails.
    """
    tbxi = tbxi or shutil.which("tbxi")
    if not tbxi:
        out.errors.append("tbxi not installed: ROM libraries not scanned")
        return False
    with tempfile.TemporaryDirectory(prefix="encoreos-rom-") as tmp:
        rom_path = Path(tmp) / "Mac OS ROM"
        rom_path.write_bytes(rom_data)
        dump = Path(tmp) / "dump"
        res = subprocess.run([tbxi, "dump", str(rom_path), "-o", str(dump)],
                             capture_output=True, text=True, timeout=300)
        if res.returncode != 0:
            out.errors.append(f"tbxi dump failed: {res.stderr.strip()[:300]}")
            return False
        found = 0
        for path in sorted(dump.rglob("*")):
            if not path.is_file():
                continue
            blob = path.read_bytes()
            if not pef.is_pef(blob):
                continue
            try:
                container = pef.parse(blob)
            except Exception as exc:  # noqa: BLE001
                out.errors.append(f"ROM {path.name}: unparseable ({exc})")
                continue
            # Assumption, to confirm on a real ROM: tbxi names each dumped
            # parcel member after the CFM library it registers (for example
            # "NameRegistryLib"). Strip any extension it adds.
            name = path.name.split(".")[0]
            out.fragments.append(Fragment(name, f"Mac OS ROM:{path.relative_to(dump)}",
                                          "import library", container, "rom"))
            found += 1
        if found == 0:
            out.errors.append("Mac OS ROM unpacked but held no PEF libraries")
    return True
