# SPDX-License-Identifier: GPL-2.0-or-later
import json
import os

import pytest

from encoreos import backup as bk
from encoreos import restore as rs

MB = 1 << 20
UUID = "6A4A-46C5"


@pytest.fixture
def pc(tmp_path, monkeypatch):
    """A data partition with Macintosh HD, and a USB disk mounted beside it."""
    data, stick, uuids = tmp_path / "data", tmp_path / "USB STICK", tmp_path / "by-uuid"
    for d in (data, stick, uuids):
        d.mkdir()
    dev = tmp_path / "sdb1"
    dev.write_bytes(b"")
    (uuids / UUID).symlink_to(dev)
    mounts = tmp_path / "mounts"
    mounts.write_text(f"/dev/none / ext4 rw 0 0\n{dev} {str(stick).replace(' ', chr(92) + '040')} vfat rw,relatime 0 0\n")
    # the devices of this test are not under /dev
    monkeypatch.setattr(bk, "MOUNTS", str(mounts))
    monkeypatch.setattr(bk, "BY_UUID", str(uuids))
    monkeypatch.setattr(bk, "_mounted", lambda: [(str(dev), str(stick), True)])
    monkeypatch.setattr(bk, "SPARE", 0)
    monkeypatch.setattr(rs, "DATA", str(data))
    monkeypatch.setattr(rs, "KEEP_FREE", 0)
    monkeypatch.setenv("ENCOREOS_PC_DISKS", f"{dev}\tUSB STICK\n")
    write(data / "macos.img", b"one")
    (data / "macos-rom.bin").write_bytes(b"ROM 1")
    return data, stick, dev


def write(path, text):
    with open(path, "wb") as f:
        os.posix_fallocate(f.fileno(), 0, 64 * MB)
        f.seek(5 * MB)
        f.write(text * 1000)
        f.seek(20 * MB)
        f.write(os.urandom(6 * MB))         # does not get smaller
        f.seek(40 * MB)
        f.write(text)
        os.fsync(f.fileno())


def back_up(dev):
    rs.ask("backup", str(dev))
    assert rs.asked() == ["backup", UUID]
    steps, said = [], []
    rs.at_start("", False, steps.append, said.append)
    assert said == ["Backing up Macintosh HD..."]
    assert steps == sorted(steps) and steps[-1] == 99
    return rs.backups()[0]


def test_there_and_back_on_another_pc(pc, monkeypatch, capsys):
    data, stick, dev = pc
    monkeypatch.setattr(bk, "FILE", 5 * MB)     # several files
    before = (data / "macos.img").read_bytes()
    b = back_up(dev)
    folder = stick / "EncoreOS Backups" / b["id"].split("/")[1]
    files = sorted(p.name for p in folder.iterdir())
    assert files == ["disk.000", "disk.001", "index.json", "rom.bin"]
    assert all(p.stat().st_size <= 5 * MB for p in folder.iterdir())
    assert 6 * MB < b["bytes"] < 7 * MB
    # Mac OS's list has it beside the restore points
    rs.make("Saved by you")
    capsys.readouterr()
    rs.main(["list"])
    lines = capsys.readouterr().out.splitlines()
    assert len(lines) == 3 and any(line.startswith(f"point\t{b['id']}\t") and line.endswith("\tBackup on USB STICK") for line in lines)

    write(data / "macos.img", b"two")
    (data / "macos-rom.bin").write_bytes(b"ROM 2")
    rs.ask("back", b["id"])
    rs.at_start("", False)
    assert (data / "macos.img").read_bytes() == before
    assert (data / "macos-rom.bin").read_bytes() == b"ROM 1"
    assert rs.points()[0]["name"] == "Before going back"
    rs.remove(b["id"])
    assert rs.backups() == [] and list((stick / "EncoreOS Backups").iterdir()) == []


def test_a_damaged_backup_changes_nothing(pc):
    data, stick, dev = pc
    b = back_up(dev)
    f = next((stick / "EncoreOS Backups").iterdir()) / "disk.000"
    raw = bytearray(f.read_bytes())
    raw[len(raw) // 2] ^= 1
    f.write_bytes(raw)
    now = (data / "macos.img").read_bytes()
    with pytest.raises(bk.BackupError, match="damaged"):
        rs.back(b["id"])
    assert (data / "macos.img").read_bytes() == now and rs.points() == []
    assert not (data / "macos.img.part").exists() and not (data / "macos-rom.bin.new").exists()


def test_a_disk_that_loses_what_it_was_given_is_noticed(pc, monkeypatch):
    data, stick, dev = pc
    monkeypatch.setattr(bk, "_forget", lambda f: (f.flush(), f.seek(100), f.write(b"\0\0\0\0"), f.flush()))
    with pytest.raises(bk.BackupError, match="damaged"):
        bk.make(UUID, str(data / "macos.img"), str(data / "macos-rom.bin"), rs.pieces)
    assert rs.backups() == [] and list((stick / "EncoreOS Backups").iterdir()) == []


def test_a_cut_off_backup_is_none_and_goes_with_the_next(pc):
    data, stick, dev = pc
    old = stick / "EncoreOS Backups" / "20250101-000000"
    old.mkdir(parents=True)
    (old / "disk.000").write_bytes(b"half")
    (stick / "EncoreOS Backups" / "my notes").mkdir()       # not ours
    assert rs.backups() == []
    back_up(dev)
    assert not old.exists() and (stick / "EncoreOS Backups" / "my notes").exists()


def test_no_room_or_no_disk(pc, monkeypatch):
    data, stick, dev = pc
    monkeypatch.setattr(bk, "SPARE", 1 << 60)
    with pytest.raises(bk.BackupError, match="not enough room on this disk"):
        rs.ask("backup", str(dev))
    monkeypatch.setattr(bk, "SPARE", 0)
    monkeypatch.setattr(bk, "_mounted", lambda: [(str(dev), str(stick), False)])
    with pytest.raises(bk.BackupError, match="cannot write"):
        rs.ask("backup", str(dev))
    rs.cancel()
    os.unlink(os.path.join(bk.BY_UUID, UUID))
    with pytest.raises(bk.BackupError, match="not connected"):
        rs.back(f"{UUID}/20260101-000000")
    with pytest.raises(rs.RestoreError, match="no such"):
        rs.back("../../etc/20260101-000000")


def test_one_from_a_newer_version_is_left_alone(pc):
    data, stick, dev = pc
    b = back_up(dev)
    index = next((stick / "EncoreOS Backups").iterdir()) / "index.json"
    d = json.loads(index.read_text())
    index.write_text(json.dumps({**d, "format": 2}))
    assert rs.backups() == []
    with pytest.raises(bk.BackupError):
        rs.back(b["id"])
