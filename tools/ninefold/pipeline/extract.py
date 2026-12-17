# SPDX-License-Identifier: GPL-2.0-or-later
"""Extract the System Folder (or a whole volume) to a Linux directory.

Output layout::

    <out>/manifest.json         every extracted item, with hashes
    <out>/files/<mac path>      data forks
    <out>/files/._<name>        AppleDouble sidecars: Finder info + rsrc fork

Mac names may contain '/', which Linux can't hold; it becomes ':' (the
same swap macOS makes). Control characters (e.g. the CR in "Icon\\r")
become visible U+2400-range symbols. The manifest records the original
Mac path for every item, so nothing is lost.

The output is a working copy of the user's own disc for this build. It is
never committed or published by the project.
"""

from __future__ import annotations

import hashlib
import json
from dataclasses import dataclass
from pathlib import Path

from ..disk.image import Image
from ..disk.node import Node
from ..disk.volume import Volume
from ..mac import appledouble
from ..mac.cfrg import parse_cfrg
from ..mac.rsrc import ResourceFork
from .inspect import inspect_image, version_of


def linux_name(mac_name: str) -> str:
    out = mac_name.replace("/", ":")
    out = "".join(chr(0x2400 + ord(c)) if ord(c) < 0x20 else c for c in out)
    if out in (".", ".."):
        out = out.replace(".", "\u2024")
    return out


@dataclass
class ExtractResult:
    out_dir: Path
    items: int
    bytes_written: int


def _sha256(data: bytes) -> str | None:
    return hashlib.sha256(data).hexdigest() if data else None


def _fragments(rsrc: bytes) -> list[dict]:
    try:
        fork = ResourceFork(rsrc)
        res = fork.get("cfrg", 0)
        if res is None:
            return []
        return [
            {"name": m.name, "arch": m.architecture, "usage": m.usage,
             "where": m.where, "offset": m.offset, "length": m.length}
            for m in parse_cfrg(res.data)
        ]
    except Exception:  # noqa: BLE001 - malformed cfrg is reported as none
        return []


def extract(image: Image, out_dir: Path, whole_volume: bool = False) -> ExtractResult:
    vol: Volume | None = image.boot_volume
    if vol is None:
        raise ValueError("no Mac volume in this image")
    start: Node | None = vol.root if whole_volume else vol.system_folder
    if start is None:
        raise ValueError("no blessed System Folder (use --all to extract everything)")

    files_dir = out_dir / "files"
    files_dir.mkdir(parents=True, exist_ok=True)
    items = []
    written = 0

    def host_path(node: Node) -> Path:
        parts = []
        n = node
        while n.cnid != 2:
            parts.append(linux_name(n.name))
            n = vol.nodes[n.parent]
        return files_dir.joinpath(*reversed(parts)) if parts else files_dir

    for node in vol.walk(start):
        target = host_path(node)
        entry = {
            "mac_path": vol.path_of(node),
            "path": str(target.relative_to(out_dir)),
            "kind": "folder" if node.is_dir else "file",
            "finder_flags": node.finder_flags,
        }
        if node.is_dir:
            target.mkdir(parents=True, exist_ok=True)
            items.append(entry)
            continue
        target.parent.mkdir(parents=True, exist_ok=True)
        data = vol.read_data(node)
        rsrc = vol.read_rsrc(node)
        target.write_bytes(data)
        written += len(data)
        if rsrc or node.finder_info.strip(b"\0"):
            side = target.with_name("._" + target.name)
            blob = appledouble.build(node.finder_info, node.ext_finder_info, rsrc)
            side.write_bytes(blob)
            written += len(blob)
        short, long = version_of(vol, node)
        entry.update({
            "type": node.file_type, "creator": node.creator,
            "data_size": len(data), "rsrc_size": len(rsrc),
            "data_sha256": _sha256(data), "rsrc_sha256": _sha256(rsrc),
            "version": short, "long_version": long,
            "fragments": _fragments(rsrc) if rsrc else [],
        })
        items.append(entry)

    report = inspect_image(image)
    manifest = {
        "format": "ninefold-extract/1",
        "disc": report.to_dict(),
        "root": vol.path_of(start) or vol.name,
        "items": items,
    }
    with open(out_dir / "manifest.json", "w", encoding="utf-8") as fh:
        json.dump(manifest, fh, indent=2, ensure_ascii=False)
        fh.write("\n")
    return ExtractResult(out_dir, len(items), written)


def iter_extracted(out_dir: Path):
    """Yield (manifest entry, data bytes, rsrc bytes) for extracted files."""
    with open(out_dir / "manifest.json", encoding="utf-8") as fh:
        manifest = json.load(fh)
    for entry in manifest["items"]:
        if entry["kind"] != "file":
            continue
        path = out_dir / entry["path"]
        data = path.read_bytes() if path.exists() else b""
        side = path.with_name("._" + path.name)
        rsrc = b""
        if side.exists():
            rsrc = appledouble.parse(side.read_bytes()).get(appledouble.ENTRY_RSRC, b"")
        yield entry, data, rsrc
