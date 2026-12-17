# SPDX-License-Identifier: GPL-2.0-or-later
"""Index of documented Toolbox API names and trap numbers, built from
Multiversal (https://github.com/autc04/multiversal, MIT licence), the
clean-room interface definitions used by Retro68 and Executor.

Multiversal is an optional input: point ``--interfaces`` at a checkout's
``defs`` folder. Without it, the audit still runs and just can't say
whether an import is documented.
"""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path


@dataclass(frozen=True)
class ApiEntry:
    name: str
    header: str           # e.g. "MemoryMgr"
    trap: int | None      # A-line trap word, if the call is a trap
    selector: int | None  # dispatch selector, for selector-based traps


class InterfaceIndex:
    def __init__(self) -> None:
        self.by_name: dict[str, ApiEntry] = {}
        self.by_trap: dict[int, list[ApiEntry]] = {}

    def __len__(self) -> int:
        return len(self.by_name)

    def known(self, name: str) -> ApiEntry | None:
        return self.by_name.get(name)

    def trap_names(self, trap: int) -> list[str]:
        # Toolbox traps ignore the auto-pop bit (0x0400) for dispatch, and
        # OS traps carry flag bits 9-10; normalise both before lookup.
        key = _trap_key(trap)
        return sorted({e.name for e in self.by_trap.get(key, [])})

    @classmethod
    def load(cls, defs_dir: Path) -> "InterfaceIndex":
        import yaml  # PyYAML; only needed when interfaces are supplied

        idx = cls()
        for path in sorted(defs_dir.glob("*.yaml")):
            with open(path, encoding="utf-8") as fh:
                items = yaml.safe_load(fh) or []
            for item in items:
                if not isinstance(item, dict):
                    continue
                for kind in ("function", "funptr"):
                    body = item.get(kind)
                    if not isinstance(body, dict) or "name" not in body:
                        continue
                    trap = body.get("trap")
                    sel = body.get("selector")
                    entry = ApiEntry(
                        body["name"], path.stem,
                        int(trap) if isinstance(trap, int) else None,
                        int(sel) if isinstance(sel, int) else None,
                    )
                    idx.by_name.setdefault(entry.name, entry)
                    if entry.trap is not None:
                        idx.by_trap.setdefault(_trap_key(entry.trap), []).append(entry)
        return idx


_EXTERN_API = None


def add_c_headers(idx: "InterfaceIndex", headers_dir: Path) -> int:
    """Add function names declared in C interface headers.

    Meant for Apple's Universal Interfaces 3.4 (from the user's own MPW or
    CodeWarrior install), which cover OS 8/9 APIs such as the Appearance
    Manager that Multiversal does not. Declarations look like::

        EXTERN_API( OSStatus )
        DrawThemeWindowFrame( ... )

    Only names and the header they come from are recorded.
    """
    import re

    global _EXTERN_API
    if _EXTERN_API is None:
        _EXTERN_API = re.compile(
            r"EXTERN_API(?:_C|_STDCALL)?\s*\(\s*[^)]*\)\s*(\w+)\s*\(")
    added = 0
    for path in sorted(headers_dir.rglob("*.h")):
        text = path.read_text("mac_roman", errors="replace")
        for name in _EXTERN_API.findall(text):
            if name not in idx.by_name:
                idx.by_name[name] = ApiEntry(name, path.stem, None, None)
                added += 1
    return added


def _trap_key(trap: int) -> int:
    if trap & 0x0800:              # Toolbox trap: ignore auto-pop
        return trap & 0xFBFF
    return trap & 0xF8FF           # OS trap: ignore flag bits 9-10
