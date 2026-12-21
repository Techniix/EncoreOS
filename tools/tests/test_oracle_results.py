# SPDX-License-Identifier: GPL-2.0-or-later
"""The Results volume reads back the same with machfs and with hfsutils."""

import pytest

from encoreos.disk.image import open_image
from encoreos.mac import macbinary
from encoreos.oracle import hfsutil
from encoreos.oracle.results import ResultsVolume, have_machfs

WAYS = [pytest.param(True, marks=pytest.mark.skipif(not have_machfs(), reason="no machfs")),
        pytest.param(False, marks=pytest.mark.skipif(not hfsutil.available(),
                                                     reason="no hfsutils"))]


@pytest.mark.parametrize("use_machfs", WAYS)
def test_results_volume_round_trip(tmp_path, use_machfs):
    vol = ResultsVolume("Results")
    vol.put("", "ispcheck.auto", b"TEXT", b"ttxt", b"go\r")
    blob = macbinary.encode("Probe", b"APPL", b"EnPr", b"", b"RSRC" * 100, 0)
    vol.mkdirs("Run")
    vol.put_macbinary("Run", blob)
    path = vol.write(tmp_path / "r.hfs", 16, use_machfs=use_machfs)
    assert path.stat().st_size == 16 * 1024 * 1024
    with open_image(path) as image:
        v = image.boot_volume
        assert v is not None and v.name == "Results"
        auto = v.lookup("ispcheck.auto")
        assert v.read_data(auto) == b"go\r"
        run = v.lookup("Run")
        assert run is not None and run.is_dir
        app = v.lookup("Run:Probe")
        assert app is not None and not app.is_dir
        assert (app.file_type, app.creator) == ("APPL", "EnPr")
        assert app.rsrc.size == 400
