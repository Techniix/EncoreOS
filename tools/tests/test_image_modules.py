# SPDX-License-Identifier: GPL-2.0-or-later
"""Every tools/encoreos module the image runs is installed in the image."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools/encoreos"


def test_modules_the_image_runs_are_installed():
    text = "".join(p.read_text(errors="replace")
                   for d in ("os/buildroot/board", "host/encored/src")
                   for p in (ROOT / d).rglob("*") if p.is_file() and not p.is_symlink())
    used = {m for m in re.findall(r"\bencoreos\.([a-z]+)\b", text) if (TOOLS / f"{m}.py").is_file()}
    assert {"restore", "setup", "update"} <= used
    rules = (ROOT / "os/buildroot/package/encoreos-pytools/encoreos-pytools.mk").read_text()
    installed = set(re.findall(r"\$\(@D\)/([a-z]+)\.py", rules))
    assert used <= installed, f"not in the image: {sorted(used - installed)}"
    # and what those import from the package itself
    for m in used:
        for name in re.findall(r"^\s*from \. import ([\w, ]+)", (TOOLS / f"{m}.py").read_text(), re.M):
            for n in (x.strip().split(" as ")[0] for x in name.split(",")):
                assert n in installed or (TOOLS / n).is_dir(), f"{m} imports {n}"
        # from .mac.rsrc import ...: that file of a folder, or the whole folder
        for folder, n in re.findall(r"^\s*from \.(\w+)\.(\w+) import", (TOOLS / f"{m}.py").read_text(), re.M):
            assert f"$(@D)/{folder}/{n}.py" in rules or re.search(rf"for d in [\w ]*\b{folder}\b", rules), f"{m} imports {folder}.{n}"
