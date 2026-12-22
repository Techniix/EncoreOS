# SPDX-License-Identifier: GPL-2.0-or-later
"""EncoreOS's sudo for the Linux system: its arguments (the rest was
checked against encored and Mac OS; docs/PROJECT.md, M9)."""
import importlib.util
import os
from pathlib import Path

import pytest

SRC = Path(__file__).parents[2] / "os/buildroot/board/encoreos/rootfs-overlay/usr/lib/encoreos/linux/sudo.py"
spec = importlib.util.spec_from_file_location("encoreos_sudo", SRC)
sudo = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sudo)


@pytest.mark.parametrize("args,command,env,folder", [
    (["apt", "install", "-y", "nano"], ["apt", "install", "-y", "nano"], [], None),
    (["-E", "-H", "A=b=c", "apt", "x=y"], ["apt", "x=y"], ["A=b=c"], None),
    (["-u", "root", "--", "-odd"], ["-odd"], [], None),
    (["-i"], ["/bin/bash", "-l"], [], "/root"),
    (["-s", "echo", "hi"], ["/bin/bash", "-l", "-c", "echo hi"], [], None),
])
def test_arguments(args, command, env, folder):
    assert sudo.parse(args) == (command, env, folder or os.getcwd())


@pytest.mark.parametrize("args", [["-u", "www-data", "id"], [], ["--nonsense", "id"]])
def test_refusals(args):
    with pytest.raises(SystemExit) as e:
        sudo.parse(args)
    assert e.value.code == 1
