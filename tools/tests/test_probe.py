# SPDX-License-Identifier: GPL-2.0-or-later
"""Probe generator and diff tool."""

import json
from pathlib import Path

import pytest

from encoreos.probe import diff as pdiff
from encoreos.probe.gen import SpecError, generate, parse, render

REPO = Path(__file__).resolve().parents[2]


def test_parse_and_expand_each():
    suite = parse({
        "suite": "demo",
        "includes": ["FixMath.h"],
        "cases": [
            {"id": "plain", "body": "PR_INT(\"x\", 1);"},
            {"id": "tbl", "each": [[1, 2], [3, 4]], "body": "PR_INT(\"r\", $1 + $2);"},
            {"id": "ten", "each": [list(range(1, 11))], "body": "PR_INT(\"r\", $10 + $1);"},
        ],
    })
    ids = [c.id for c in suite.cases]
    assert ids == ["plain", "tbl.0", "tbl.1", "ten.0"]
    assert "3 + 4" in suite.cases[2].body
    assert "10 + 1" in suite.cases[3].body          # $10 replaced before $1


@pytest.mark.parametrize("raw,message", [
    ({"suite": "Bad Name", "cases": [{"id": "a", "body": "x;"}]}, "suite name"),
    ({"suite": "ok", "cases": []}, "no cases"),
    ({"suite": "ok", "cases": [{"id": "a", "body": ""}]}, "no body"),
    ({"suite": "ok", "cases": [{"id": "a", "body": "x;"}, {"id": "a", "body": "y;"}]}, "duplicate"),
    ({"suite": "ok", "cases": [{"id": "a", "each": [[1]], "body": "$1 + $2;"}]}, "unfilled"),
])
def test_parse_rejects_bad_specs(raw, message):
    with pytest.raises(SpecError, match=message):
        parse(raw)


def test_render_structure():
    suite = parse({"suite": "demo", "includes": ["MacMemory.h"], "prelude": "static int k;",
                   "cases": [{"id": "a", "doc": "has */ inside", "body": "PR_INT(\"x\", k);"}]})
    c = render(suite)
    assert "#include <MacMemory.h>" in c and '#include "probe_rt.h"' in c
    assert "static void case_0(void)" in c
    assert '{ "a", case_0 }' in c and 'pr_open("demo")' in c
    assert "* /" in c and "has */" not in c                # comment can't be closed early


def test_repository_suites_generate(tmp_path):
    specs = sorted((REPO / "probe" / "suites").glob("*.yaml"))
    assert specs, "no suites found"
    written = generate(specs, tmp_path)
    assert len(written) == len(specs)
    total = sum(c.count("static void case_") for c in (p.read_text() for p in written))
    assert total >= 200                                   # the M2 gate's case count


def _run(tmp_path, name, lines):
    path = tmp_path / name
    path.write_text("\n".join(json.dumps(x) for x in lines) + "\n")
    return pdiff.load_run(path)


def test_diff_match_mismatch_and_crash(tmp_path):
    exp = _run(tmp_path, "e.jsonl", [
        {"start": "a"}, {"case": "a", "r": {"x": 1}},
        {"start": "b"}, {"case": "b", "r": {"x": 2, "y": "q"}},
        {"start": "c"}, {"case": "c", "r": {}},
    ])
    act = _run(tmp_path, "a.jsonl", [
        {"start": "a"}, {"case": "a", "r": {"x": 1}},
        {"start": "b"}, {"case": "b", "r": {"x": 3}},
        {"start": "c"},                                   # crashed inside c
    ])
    report = pdiff.diff(exp, act)
    assert report.matched == 1 and report.compared == 2
    fields = {(m.case, m.field) for m in report.mismatches}
    assert fields == {("b", "x"), ("b", "y")}
    assert report.only_expected == ["c"]
    assert report.actual_crash == "c" and not report.clean
    assert "CRASH" in pdiff.format_report(report)


def test_baselines_are_complete_and_self_consistent():
    base = REPO / "probe" / "baselines" / "9.2.2-emac"
    files = sorted(base.glob("probe-*.jsonl"))
    suites = {f.stem for f in (REPO / "probe" / "suites").glob("*.yaml")}
    # standalone probe programs (probe/<name>/ building "probe_<name>",
    # such as probe/keys) have baselines too
    suites |= {d.name for d in (REPO / "probe").iterdir()
               if (d / "CMakeLists.txt").is_file()
               and f"add_application(probe_{d.name}" in (d / "CMakeLists.txt").read_text()}
    # every suite has a baseline, and every baseline belongs to a suite
    assert {f.stem.removeprefix("probe-") for f in files} == suites
    for f in files:
        run = pdiff.load_run(f)
        assert run.crashed_in is None
        assert pdiff.diff(run, run).clean
