# SPDX-License-Identifier: GPL-2.0-or-later
import subprocess

import pytest

import fake_disc
from fixtures import have, make_hfs_image
from hfsplus_writer import Entry, build_image
from encoreos.disk import open_image

FILES = fake_disc.files()


def hfsplus_entries():
    return [Entry(path, ftype=t, creator=c, data=d, rsrc=r)
            for path, (t, c, d, r) in FILES.items() if "/" not in path]


def check_volume(vol, kind):
    assert vol.kind == kind
    assert vol.system_folder is not None
    assert vol.path_of(vol.system_folder) == "System Folder"
    finder = vol.lookup("System Folder:Finder")
    assert finder.file_type == "FNDR" and finder.creator == "MACS"
    t, c, data, rsrc = FILES["System Folder:Finder"]
    assert vol.read_data(finder) == data
    assert vol.read_rsrc(finder) == rsrc
    assert vol.lookup(":system folder:extensions:interfacelib") is not None
    assert vol.lookup("System Folder:Nope") is None


def fsck(path):
    if not have("fsck.hfsplus"):
        pytest.skip("fsck.hfsplus not installed")
    res = subprocess.run(["fsck.hfsplus", "-n", "-f", str(path)],
                         capture_output=True, text=True)
    assert res.returncode == 0, res.stdout + res.stderr


@pytest.mark.parametrize("fragment,node_size", [(False, 4096), (True, 512)])
def test_hfsplus(tmp_path, fragment, node_size):
    path = tmp_path / "disc.hfsp"
    big = bytes(range(256)) * 200     # 51200 bytes = 13 blocks
    entries = hfsplus_entries() + [Entry("System Folder:Big", data=big, rsrc=big[:9000])]
    path.write_bytes(build_image("Mac OS 9", entries, blessed="System Folder",
                                 fragment=fragment, catalog_node_size=node_size))
    fsck(path)
    with open_image(path) as image:
        assert image.layout == "bare"
        vol = image.boot_volume
        check_volume(vol, "HFS+")
        node = vol.lookup("System Folder:Big")
        assert vol.read_data(node) == big and vol.read_rsrc(node) == big[:9000]
        if fragment:
            assert len(node.data.extents) > 8  # exercised the overflow tree


@pytest.mark.skipif(not have("hformat"), reason="hfsutils not installed")
def test_hfs_from_hfsutils(tmp_path):
    path = make_hfs_image(tmp_path / "disc.hfs", FILES, volume="Mac OS 9 CD",
                          bless="System Folder", workdir=tmp_path)
    with open_image(path) as image:
        vol = image.boot_volume
        check_volume(vol, "HFS")
        assert vol.name == "Mac OS 9 CD"
        # hfsutils stores '/' as-is in the Mac name
        assert vol.lookup("Read Me/Help") is not None


@pytest.mark.skipif(not have("hformat"), reason="hfsutils not installed")
def test_hfs_overflow_extents(tmp_path):
    """Fragment free space so a large file needs more than 3 extents."""
    import os
    env = {"HOME": str(tmp_path), "PATH": os.environ["PATH"]}
    img = tmp_path / "frag.hfs"
    with open(img, "wb") as fh:
        fh.truncate(800 * 1024)

    def run(*a, check=True):
        return subprocess.run(a, cwd=tmp_path, env=env, check=check,
                              capture_output=True).returncode

    run("hformat", "-l", "Frag", str(img))
    small = tmp_path / "small.bin"
    small.write_bytes(b"s" * 1024)
    # Fill the volume completely, then free every other file, so the only
    # free space left is a comb of small holes.
    count = 0
    while run("hcopy", "-r", str(small), f":f{count}", check=False) == 0:
        count += 1
    assert count > 40
    for i in range(0, count, 2):
        run("hdel", f":f{i}")
    big = tmp_path / "big.bin"
    payload = bytes(range(256)) * 80
    big.write_bytes(payload)
    run("hcopy", "-r", str(big), ":big")
    run("humount")
    with open_image(img) as image:
        vol = image.boot_volume
        node = vol.lookup("big")
        assert vol.read_data(node) == payload
        assert len(node.data.extents) > 3, node.data.extents


def test_hfs_wrapper_embedding_hfsplus(tmp_path):
    inner = build_image("Mac OS 9", hfsplus_entries(), blessed="System Folder")
    path = tmp_path / "wrapped.img"
    path.write_bytes(fake_disc.wrap_hfs_around(inner))
    with open_image(path) as image:
        check_volume(image.boot_volume, "HFS+")


@pytest.mark.parametrize("declared,stride,unit", [
    (512, 512, 512),      # consistent
    (2048, 512, 512),     # typical CD master: DDM says 2048, map uses 512
    (2048, 2048, 2048),   # consistent 2048
    (2048, 512, 2048),    # stride 512, block numbers in 2048-byte units
])
def test_apm(tmp_path, declared, stride, unit):
    inner = build_image("Mac OS 9", hfsplus_entries(), blessed="System Folder")
    path = tmp_path / "apm.img"
    path.write_bytes(fake_disc.wrap_apm(inner, declared, stride, unit))
    with open_image(path) as image:
        assert image.layout == "apm"
        assert any(p.type == "Apple_partition_map" for p in image.partitions)
        check_volume(image.boot_volume, "HFS+")


def test_not_a_mac_disc(tmp_path):
    path = tmp_path / "zero.img"
    path.write_bytes(b"\0" * 65536)
    with open_image(path) as image:
        assert image.volumes == []
        assert image.boot_volume is None
