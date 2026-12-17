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
from ..mac.cfrg import all_members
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


# Resource types that hold a whole PEF library, named by the resource name.
# Observed on Mac OS 9.2.2 media: the System file keeps shared libraries
# as 'nlib' resources and replacements for ROM libraries (newer
# InterfaceLib, StdCLib, NameRegistryLib...) as 'fovr' ("fragment
# override") resources; extensions such as FireWire Support also use 'nlib'.
NAMED_LIBRARY_TYPES = {"nlib", "fovr"}


def _add_container(out: FragmentSet, name: str, source: str, usage: str,
                   blob: bytes, file_type: str) -> None:
    try:
        container = pef.parse(blob)
    except Exception as exc:  # noqa: BLE001
        out.errors.append(f"{source}: {name!r} unparseable ({exc})")
        return
    out.fragments.append(Fragment(name, source, usage, container, file_type))


def fragments_in_file(mac_path: str, file_type: str, data: bytes, rsrc: bytes,
                      out: FragmentSet) -> None:
    if not rsrc:
        return
    try:
        fork = ResourceFork(rsrc)
    except Exception as exc:  # noqa: BLE001
        out.errors.append(f"{mac_path}: resource fork unreadable ({exc})")
        return

    for rtype in NAMED_LIBRARY_TYPES:
        for res in fork.of_type(rtype):
            if res.name and pef.is_pef(res.data):
                _add_container(out, res.name,
                               f"{mac_path} ['{rtype}' {res.id}]",
                               "import library", res.data, file_type)

    if not data:
        # No data fork: any 'cfrg' here describes another file's code (for
        # example an installer resource pool merged into the System file).
        return
    members, errors = all_members(fork)
    out.errors.extend(f"{mac_path}: {e}" for e in errors)
    for m in members:
        if m.where != "data fork":
            continue  # resource-based fragments are rare on OS 9; noted later
        end = m.offset + m.length if m.length else len(data)
        blob = data[m.offset:end]
        if not pef.is_pef(blob):
            out.errors.append(f"{mac_path}: fragment {m.name!r} is not PEF")
            continue
        _add_container(out, m.name or mac_path.split(":")[-1], mac_path,
                       m.usage, blob, file_type)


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
        # Libraries inside the 4 MB ROM image are 'nlib'/'ndrv' resources;
        # tbxi lists each one in a Romfile with its real name, e.g.
        #   type=nlib   id=5   name=InterfaceLib   src=Rsrc/nlib_5_InterfaceLib.pef
        named: dict[Path, str] = {}
        for romfile in dump.rglob("Romfile"):
            for line in romfile.read_text(errors="replace").splitlines():
                fields = dict(f.split("=", 1) for f in line.split() if "=" in f)
                if fields.get("name") and fields.get("src", "").endswith(".pef"):
                    named[(romfile.parent / fields["src"]).resolve()] = fields["name"]
        for path in sorted(dump.rglob("*.pef")):
            if not path.is_file():
                continue
            blob = path.read_bytes()
            if not pef.is_pef(blob):
                continue
            # Parcels (Parcels.src/<name>.pef) are named after the parcel;
            # ROM resources take their Romfile name.
            name = named.get(path.resolve(), path.name[:-len(".pef")])
            _add_container(out, name, f"Mac OS ROM:{path.relative_to(dump)}",
                           "import library", blob, "rom")
            found += 1
        if found == 0:
            out.errors.append("Mac OS ROM unpacked but held no PEF libraries")
    return True
