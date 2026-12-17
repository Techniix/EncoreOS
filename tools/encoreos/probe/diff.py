# SPDX-License-Identifier: GPL-2.0-or-later
"""Compare two probe runs (JSON-lines files written by probe_rt)."""

from __future__ import annotations

import json
from dataclasses import dataclass, field
from pathlib import Path


@dataclass
class RunData:
    results: dict[str, dict] = field(default_factory=dict)   # case -> recorded fields
    started: list[str] = field(default_factory=list)
    crashed_in: str | None = None                            # started but never finished


def load_run(path: Path) -> RunData:
    data = RunData()
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        line = line.strip()
        if not line:
            continue
        try:
            obj = json.loads(line)
        except json.JSONDecodeError:
            continue  # a truncated last line from a crash
        if "start" in obj:
            data.started.append(obj["start"])
        elif "case" in obj:
            data.results[obj["case"]] = obj.get("r", {})
    unfinished = [c for c in data.started if c not in data.results]
    if unfinished:
        data.crashed_in = unfinished[-1]
    return data


@dataclass
class Mismatch:
    case: str
    field: str
    expected: object
    actual: object


@dataclass
class DiffReport:
    compared: int = 0
    matched: int = 0
    mismatches: list[Mismatch] = field(default_factory=list)
    only_expected: list[str] = field(default_factory=list)
    only_actual: list[str] = field(default_factory=list)
    expected_crash: str | None = None
    actual_crash: str | None = None

    @property
    def clean(self) -> bool:
        return not (self.mismatches or self.only_expected or self.only_actual
                    or self.actual_crash)


def diff(expected: RunData, actual: RunData) -> DiffReport:
    report = DiffReport(expected_crash=expected.crashed_in, actual_crash=actual.crashed_in)
    for case, exp in expected.results.items():
        if case not in actual.results:
            report.only_expected.append(case)
            continue
        act = actual.results[case]
        report.compared += 1
        bad = False
        for key in sorted(set(exp) | set(act)):
            if exp.get(key, "<missing>") != act.get(key, "<missing>"):
                report.mismatches.append(Mismatch(case, key, exp.get(key, "<missing>"),
                                                  act.get(key, "<missing>")))
                bad = True
        if not bad:
            report.matched += 1
    report.only_actual = [c for c in actual.results if c not in expected.results]
    return report


def format_report(report: DiffReport, limit: int = 40) -> str:
    lines = [f"{report.matched}/{report.compared} cases match"]
    if report.actual_crash:
        lines.append(f"CRASH: run stopped inside case {report.actual_crash!r}")
    for m in report.mismatches[:limit]:
        lines.append(f"  {m.case} . {m.field}: expected {m.expected!r}, got {m.actual!r}")
    if len(report.mismatches) > limit:
        lines.append(f"  ... {len(report.mismatches) - limit} more")
    if report.only_expected:
        lines.append(f"missing from actual: {', '.join(report.only_expected[:20])}")
    if report.only_actual:
        lines.append(f"not in expected: {', '.join(report.only_actual[:20])}")
    return "\n".join(lines)
