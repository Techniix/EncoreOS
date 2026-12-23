# SPDX-License-Identifier: GPL-2.0-or-later
import os

import pytest

from encoreos import restore as rs

MB = 1 << 20


@pytest.fixture
def data(tmp_path, monkeypatch):
    monkeypatch.setattr(rs, "DATA", str(tmp_path))
    monkeypatch.setattr(rs, "KEEP_FREE", 0)
    disk(tmp_path, b"one")
    (tmp_path / "macos-rom.bin").write_bytes(b"ROM 1")
    return tmp_path


def disk(d, text, size=64 * MB):
    """Reserved in full, written at two places, as the session's mkhfs -r and Mac OS leave it."""
    with open(d / "macos.img", "wb") as f:
        os.posix_fallocate(f.fileno(), 0, size)
        f.seek(5 * MB)
        f.write(text * 1000)
        f.seek(40 * MB)
        f.write(text)
        os.fsync(f.fileno())


def has(path, text):
    with open(path, "rb") as f:
        f.seek(5 * MB)
        return f.read(len(text)) == text


def test_make_copies_only_what_was_written(data):
    i = rs.make("Saved by you")
    p = rs.points()
    assert [x["id"] for x in p] == [i] and p[0]["name"] == "Saved by you"
    img = data / "restore" / f"{i}.img"
    assert img.read_bytes() == (data / "macos.img").read_bytes()
    assert img.stat().st_size == 64 * MB and img.stat().st_blocks * 512 < 2 * MB
    assert (data / "restore" / f"{i}.rom").read_bytes() == b"ROM 1"


def test_going_back_can_itself_be_undone(data):
    first = rs.make("Saved by you")
    disk(data, b"two")
    (data / "macos-rom.bin").write_bytes(b"ROM 2")
    rs.back(first)
    assert has(data / "macos.img", b"one") and (data / "macos-rom.bin").read_bytes() == b"ROM 1"
    newest = rs.points()[0]
    assert newest["name"] == "Before going back" and newest["bytes"] < 2 * MB       # its reservation was given back
    assert (data / "macos.img").stat().st_blocks * 512 >= 64 * MB                   # and the disk's own is whole
    # the disk in use and the points are separate files
    disk_now = data / "macos.img"
    with open(disk_now, "r+b") as f:
        f.seek(5 * MB)
        f.write(b"new")
    assert has(data / "restore" / f"{first}.img", b"one")
    rs.back(newest["id"])
    assert has(disk_now, b"two") and (data / "macos-rom.bin").read_bytes() == b"ROM 2"


def test_a_cut_off_copy_is_no_point_and_is_cleared_away(data, monkeypatch):
    monkeypatch.setattr(rs, "_name", lambda *a: (_ for _ in ()).throw(OSError("power cut")))
    with pytest.raises(rs.RestoreError):
        rs.make("x")
    monkeypatch.undo()
    monkeypatch.setattr(rs, "DATA", str(data))
    (data / "restore/20260101-000000.img").write_bytes(b"half")
    (data / "macos.img.part").write_bytes(b"half")
    assert rs.points() == []
    rs.tidy()
    assert os.listdir(data / "restore") == [] and not (data / "macos.img.part").exists()


def test_going_back_cut_off_leaves_the_disk(data, monkeypatch):
    first = rs.make("Saved by you")
    disk(data, b"two")
    monkeypatch.setattr(rs.os, "replace", lambda a, b, real=os.replace: real(a, b) if b.endswith(".json") else
                        (_ for _ in ()).throw(OSError("power cut")))
    with pytest.raises(OSError):
        rs.back(first)
    assert has(data / "macos.img", b"two")


def test_room(data, monkeypatch):
    a = rs.make("auto 1", "auto")
    b = rs.make("auto 2", "auto")
    c = rs.make("kept", "asked")
    d = rs.make("auto 3", "auto")
    assert [p["id"] for p in rs.points()] == [d, c, b]           # two automatic ones, and the person's
    assert a not in os.listdir(data / "restore")
    # full: the automatic ones go first, the person's never
    left = {"n": 0}
    monkeypatch.setattr(rs, "free", lambda: left["n"] if len(rs.points()) > 1 else 100 * MB)
    rs.make("again", "asked")
    assert [p["name"] for p in rs.points()] == ["again", "kept"]
    monkeypatch.setattr(rs, "free", lambda: 0)
    with pytest.raises(rs.RestoreError, match="not enough room"):
        rs.make("more", "asked")
    with pytest.raises(rs.RestoreError, match="not enough room"):
        rs.ask("make")
    assert [p["name"] for p in rs.points()] == ["again", "kept"]


def test_at_start(data):
    rs.at_start("v1")
    assert [p["name"] for p in rs.points()] == ["First restore point"]
    rs.at_start("v1")
    assert len(rs.points()) == 1
    rs.at_start("v2", auto=False)
    assert len(rs.points()) == 1
    rs.at_start("v3")
    assert rs.points()[0]["name"] == "Before EncoreOS v3"
    rs.ask("make")
    assert rs.asked() == ["make"]
    rs.at_start("v3")
    assert rs.asked() == [] and rs.points()[0]["name"] == "Saved by you"
    first = rs.points()[-1]["id"]
    disk(data, b"two")
    rs.ask("back", first)
    rs.at_start("v3")
    assert has(data / "macos.img", b"one") and rs.points()[0]["name"] == "Before going back"
    with pytest.raises(rs.RestoreError, match="no such"):
        rs.ask("back", "20200101-000000")
    with pytest.raises(rs.RestoreError, match="no such"):
        rs.remove("../macos")


def test_reserved_space_that_was_read_is_not_copied(tmp_path):
    disk = tmp_path / "disk"
    fd = os.open(disk, os.O_RDWR | os.O_CREAT)
    try:
        os.posix_fallocate(fd, 0, 8 << 20)
    except OSError:
        pytest.skip("this file system reserves no space")
    os.pwrite(fd, b"x" * 4096, 1 << 20)
    os.fsync(fd)
    if rs.written(str(disk)) > 1 << 20:
        pytest.skip("this file system does not tell reserved space from written")
    for at in range(0, 8 << 20, 1 << 20):
        os.pread(fd, 1 << 20, at)
    os.close(fd)
    assert rs.written(str(disk)) == 4096


def test_an_automatic_point_without_room_shows_nothing(data, monkeypatch, capsys):
    said = []
    monkeypatch.setattr(rs, "free", lambda: 0)
    rs.at_start("preview-1", True, said.append, said.append)
    assert said == [] and rs.points() == []
    assert "not enough room" in capsys.readouterr().err
