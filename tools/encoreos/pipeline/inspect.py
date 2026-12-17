# SPDX-License-Identifier: GPL-2.0-or-later
"""Identify a Mac OS disc: which volume boots, what System Folder it holds,
and which versions of the key system files it carries.

Install CDs boot from their own System Folder, and that folder already has
a working System, Finder, Mac OS ROM and Appearance. That is enough for the
runtime's first boot target (milestone M3). A full installation comes
later from running Apple's Installer inside the oracle VM (milestone M2).
"""

from __future__ import annotations

from dataclasses import asdict, dataclass, field

from ..disk.image import Image
from ..disk.node import Node
from ..disk.volume import Volume
from ..mac.rsrc import ResourceError, ResourceFork
from ..mac.vers import parse_vers

# Files the runtime needs, by the Finder type/creator that identifies them,
# so localised discs (where names differ) are handled too.
KEY_FILES = {
    "system": ("zsys", "MACS"),
    "finder": ("FNDR", "MACS"),
    "rom": ("tbxi", "chrp"),
}
# Fallback names when type/creator matching fails.
KEY_NAMES = {"system": "System", "finder": "Finder", "rom": "Mac OS ROM"}

SUPPORTED_RUNTIME = {"9.0", "9.0.4", "9.1", "9.2", "9.2.1", "9.2.2"}


@dataclass
class KeyFile:
    role: str
    mac_path: str
    version: str | None
    long_version: str | None


@dataclass
class DiscReport:
    image: str
    layout: str
    volumes: list[dict] = field(default_factory=list)
    boot_volume: str | None = None
    system_folder: str | None = None
    key_files: list[KeyFile] = field(default_factory=list)
    system_version: str | None = None
    installer_items: list[str] = field(default_factory=list)
    notes: list[str] = field(default_factory=list)

    def to_dict(self) -> dict:
        return asdict(self)


def version_of(vol: Volume, node: Node) -> tuple[str | None, str | None]:
    """Read 'vers' 1 (falling back to 'vers' 2) from a file's resource fork."""
    if node.rsrc is None or node.rsrc.size == 0:
        return None, None
    try:
        fork = ResourceFork(vol.read_rsrc(node))
    except (ResourceError, EOFError, Exception):  # noqa: BLE001 - report, don't crash
        return None, None
    for rid in (1, 2):
        res = fork.get("vers", rid)
        if res is not None:
            try:
                v = parse_vers(res.data)
            except ValueError:
                continue
            return v.short or v.numeric, v.long
    return None, None


def find_key_file(vol: Volume, folder: Node, role: str) -> Node | None:
    ftype, creator = KEY_FILES[role]
    for child in vol.children(folder.cnid):
        if not child.is_dir and child.file_type == ftype and child.creator == creator:
            return child
    return vol.child(folder.cnid, KEY_NAMES[role])


def inspect_image(image: Image) -> DiscReport:
    report = DiscReport(image=str(image.path), layout=image.layout)
    for vol in image.volumes:
        report.volumes.append({
            "name": vol.name, "kind": vol.kind, "block_size": vol.block_size,
            "files": sum(1 for n in vol.nodes.values() if not n.is_dir),
            "folders": sum(1 for n in vol.nodes.values() if n.is_dir),
            "blessed": vol.path_of(vol.system_folder) if vol.system_folder else None,
        })
    vol = image.boot_volume
    if vol is None:
        report.notes.append("no HFS or HFS+ volume found")
        return report
    report.boot_volume = vol.name
    folder = vol.system_folder
    if folder is None:
        report.notes.append("no blessed System Folder; is this a bootable disc?")
        return report
    report.system_folder = vol.path_of(folder)

    for role in ("system", "finder", "rom"):
        node = find_key_file(vol, folder, role)
        if node is None:
            report.notes.append(f"{KEY_NAMES[role]} not found in the System Folder")
            continue
        short, long = version_of(vol, node)
        report.key_files.append(KeyFile(role, vol.path_of(node), short, long))
        if role == "system":
            report.system_version = short

    # Top-level items that look like installer payloads (tomes and
    # installer applications), for the oracle-VM installation step.
    for child in vol.children(vol.root.cnid):
        if child.is_dir:
            for sub in vol.children(child.cnid):
                if not sub.is_dir and sub.file_type in ("APPL", "Itom", "tome"):
                    report.installer_items.append(vol.path_of(sub))
        elif child.file_type in ("APPL", "Itom", "tome"):
            report.installer_items.append(vol.path_of(child))

    if report.system_version and report.system_version.split()[0] not in SUPPORTED_RUNTIME:
        report.notes.append(
            f"System {report.system_version} is outside the planned 9.0-9.2.2 range")
    rom = next((k for k in report.key_files if k.role == "rom"), None)
    if rom is None:
        report.notes.append("no 'Mac OS ROM' file: this may be an Old World-only disc")
    return report
