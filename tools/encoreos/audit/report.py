# SPDX-License-Identifier: GPL-2.0-or-later
"""Build the dependency report for one target (by default the Finder).

Output (``imports.json``)::

  target          fragment name and source
  libraries[]     imported library: weak?, provider found?, symbols[]
  symbols[]       name, class, weak, provider, documented, header
  m68k            heuristic trap census of the target's code resources
  summary         counts used to prioritise the probe suite

The report names APIs and counts their use. It deliberately records no
code bytes, offsets into Apple binaries or disassembly, so it can be
shared with people writing clean-room implementations (see
docs/clean-room.md).
"""

from __future__ import annotations

from collections import Counter
from ..mac.rsrc import ResourceFork
from .fragments import Fragment, FragmentSet
from .interfaces import InterfaceIndex
from .m68k import CODE_RESOURCE_TYPES, trap_words


def build_report(target: Fragment, frags: FragmentSet, rsrc: bytes,
                 interfaces: InterfaceIndex | None) -> dict:
    providers = frags.providers()
    exports_by_lib: dict[str, set[str]] = {
        name: {e.name for f in flist for e in f.container.exports}
        for name, flist in providers.items()
    }

    libraries = []
    symbols = []
    by_header: Counter = Counter()
    unresolved_libs = []
    for lib in target.container.libraries:
        provider = providers.get(lib.name)
        exported = exports_by_lib.get(lib.name, set())
        lib_entry = {
            "name": lib.name,
            "weak": lib.weak,
            "provider": [f.source for f in provider] if provider else None,
            "symbol_count": len(lib.symbols),
            "missing_from_provider": 0,
        }
        if not provider:
            unresolved_libs.append(lib.name)
        for sym in lib.symbols:
            api = interfaces.known(sym.name) if interfaces else None
            found = sym.name in exported if provider else None
            if provider and not found:
                lib_entry["missing_from_provider"] += 1
            if api:
                by_header[api.header] += 1
            symbols.append({
                "name": sym.name,
                "library": lib.name,
                "class": sym.symbol_class,
                "weak": sym.weak,
                "exported_by_provider": found,
                "documented": (api is not None) if interfaces else None,
                "header": api.header if api else None,
            })
        libraries.append(lib_entry)

    census: Counter = Counter()
    code_resources = Counter()
    if rsrc:
        try:
            for res in ResourceFork(rsrc):
                if res.type in CODE_RESOURCE_TYPES:
                    code_resources[res.type] += 1
                    census.update(trap_words(res.data))
        except Exception:  # noqa: BLE001 - census is best effort
            pass
    traps = []
    for trap, count in census.most_common():
        names = interfaces.trap_names(trap) if interfaces else []
        traps.append({"trap": f"0x{trap:04X}", "count_upper_bound": count,
                      "names": names})

    documented = sum(1 for s in symbols if s["documented"])
    return {
        "format": "encoreos-imports/1",
        "target": {"fragment": target.name, "source": target.source,
                   "architecture": target.container.architecture,
                   "current_version": target.container.current_version},
        "summary": {
            "libraries": len(libraries),
            "unresolved_libraries": unresolved_libs,
            "imported_symbols": len(symbols),
            "weak_symbols": sum(1 for s in symbols if s["weak"]),
            "documented_symbols": documented if interfaces else None,
            "undocumented_symbols": (len(symbols) - documented) if interfaces else None,
            "by_header": dict(by_header.most_common()),
            "m68k_code_resources": dict(code_resources),
            "distinct_trap_words": len(traps),
        },
        "libraries": libraries,
        "symbols": symbols,
        "m68k": {"note": "heuristic upper bound; confirm with the M4 dynamic trace",
                 "traps": traps},
        "scan_errors": frags.errors,
    }


def markdown_summary(report: dict) -> str:
    s = report["summary"]
    t = report["target"]
    lines = [
        f"# Import audit: {t['fragment']}",
        "",
        f"Source: `{t['source']}` ({t['architecture']})",
        "",
        f"- {s['imported_symbols']} imported symbols from {s['libraries']} libraries "
        f"({s['weak_symbols']} weak)",
    ]
    if s["documented_symbols"] is not None:
        lines.append(f"- {s['documented_symbols']} found in the supplied interface "
                     f"definitions, {s['undocumented_symbols']} not (private, or newer "
                     "than those definitions)")
    if s["unresolved_libraries"]:
        lines.append("- Libraries with no provider on this disc: "
                     + ", ".join(f"`{n}`" for n in s["unresolved_libraries"]))
    lines += ["", "| Library | Symbols | Provider | Missing exports |",
              "| --- | --- | --- | --- |"]
    for lib in sorted(report["libraries"], key=lambda l: -l["symbol_count"]):
        prov = ", ".join(lib["provider"]) if lib["provider"] else "not found"
        lines.append(f"| {lib['name']}{' (weak)' if lib['weak'] else ''} | "
                     f"{lib['symbol_count']} | {prov} | {lib['missing_from_provider']} |")
    if s["by_header"]:
        lines += ["", "Documented imports by Toolbox manager:", ""]
        for header, count in s["by_header"].items():
            lines.append(f"- {header}: {count}")
    if report["m68k"]["traps"]:
        lines += ["", "Most frequent 68k trap words (heuristic upper bound):", ""]
        for trap in report["m68k"]["traps"][:25]:
            names = ", ".join(trap["names"]) or "?"
            lines.append(f"- {trap['trap']} {names}: {trap['count_upper_bound']}")
    if report["scan_errors"]:
        lines += ["", "Scan notes:", ""] + [f"- {e}" for e in report["scan_errors"]]
    return "\n".join(lines) + "\n"
