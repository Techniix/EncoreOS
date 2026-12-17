# SPDX-License-Identifier: GPL-2.0-or-later
"""Integrity check for a Mac OS disc image.

Disc images found online are often damaged in ways a filesystem check
can't see: the catalog is intact, but some forks hold zeros or another
file's bytes. Every later stage (extraction, the oracle VM install, the
runtime boot) fails confusingly on such a disc, so ``verify`` reads every
fork once and reports anything that can't be what it claims to be:

* forks that read back as all zeros;
* resource forks that don't parse;
* 'cfrg' fragments whose data isn't a PEF container, or doesn't parse;
* the key boot files (System, Finder, Mac OS ROM) failing any of the above,
  or the ROM's data fork not starting with its Open Firmware boot script.

Damage to a key file makes the disc unusable for EncoreOS; damage
elsewhere is reported but may not matter.
"""

from __future__ import annotations

from dataclasses import asdict, dataclass, field

from ..disk.image import Image
from ..disk.node import Node
from ..disk.volume import Volume
from ..mac import pef
from ..mac.cfrg import all_members
from ..mac.rsrc import ResourceFork
from .inspect import find_key_file

ROM_BOOTSCRIPT_MAGIC = b"<CHRP-BOOT>"


@dataclass
class Problem:
    mac_path: str
    fork: str        # "data", "rsrc" or "fragment"
    issue: str
    key_file: str | None = None


@dataclass
class VerifyReport:
    files_checked: int = 0
    bytes_read: int = 0
    problems: list[Problem] = field(default_factory=list)

    @property
    def key_problems(self) -> list[Problem]:
        return [p for p in self.problems if p.key_file]

    @property
    def usable(self) -> bool:
        return not self.key_problems

    def to_dict(self) -> dict:
        out = asdict(self)
        out["usable"] = self.usable
        return out


def _all_zero(data: bytes) -> bool:
    return data.count(0) == len(data)


def check_file(vol: Volume, node: Node, report: VerifyReport,
               key_role: str | None = None) -> None:
    path = vol.path_of(node)

    def problem(fork: str, issue: str) -> None:
        report.problems.append(Problem(path, fork, issue, key_role))

    try:
        data = vol.read_data(node)
    except Exception as exc:  # noqa: BLE001 - report every failure
        problem("data", f"unreadable ({exc})")
        data = b""
    try:
        rsrc = vol.read_rsrc(node)
    except Exception as exc:  # noqa: BLE001
        problem("rsrc", f"unreadable ({exc})")
        rsrc = b""
    report.bytes_read += len(data) + len(rsrc)

    if data and _all_zero(data):
        problem("data", f"all {len(data)} bytes are zero")
    fork = None
    if rsrc:
        if _all_zero(rsrc):
            problem("rsrc", f"all {len(rsrc)} bytes are zero")
        else:
            try:
                fork = ResourceFork(rsrc)
            except Exception as exc:  # noqa: BLE001
                problem("rsrc", f"does not parse as a resource fork ({exc})")

    # A 'cfrg' in a file with no data fork describes some other file's code.
    # Installer resource pools such as "Big System Morsels" (type 'rsrc')
    # carry the 'cfrg' that gets merged into the System file, so there is
    # nothing in this file to check it against.
    if fork is not None and data:
        members, errors = all_members(fork)
        for err in errors:
            problem("fragment", err)
        if members:
            for m in members:
                if m.where != "data fork":
                    continue
                end = m.offset + m.length if m.length else len(data)
                blob = data[m.offset:end]
                if not pef.is_pef(blob):
                    problem("fragment", f"{m.name or 'fragment'}: data is not PEF")
                    continue
                try:
                    pef.parse(blob)
                except Exception as exc:  # noqa: BLE001
                    problem("fragment", f"{m.name or 'fragment'}: PEF does not parse ({exc})")

    if key_role == "rom" and data and not data.startswith(ROM_BOOTSCRIPT_MAGIC):
        problem("data", "Mac OS ROM data fork lacks its <CHRP-BOOT> boot script")


def verify_image(image: Image, whole_volume: bool = True) -> VerifyReport:
    report = VerifyReport()
    vol = image.boot_volume
    if vol is None:
        report.problems.append(Problem("", "data", "no Mac volume found", "volume"))
        return report

    key_nodes: dict[int, str] = {}
    folder = vol.system_folder
    if folder is not None:
        for role in ("system", "finder", "rom"):
            node = find_key_file(vol, folder, role)
            if node is None:
                report.problems.append(Problem(vol.path_of(folder), "data",
                                               f"{role} file missing", role))
            else:
                key_nodes[node.cnid] = role
    else:
        report.problems.append(Problem("", "data", "no blessed System Folder", "volume"))

    start = vol.root if whole_volume or folder is None else folder
    for node in vol.walk(start):
        if node.is_dir:
            continue
        report.files_checked += 1
        check_file(vol, node, report, key_nodes.get(node.cnid))
    return report
