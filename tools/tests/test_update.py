"""EncoreOS updates (tools/encoreos/update.py) on a stand-in boot partition."""
import io
import json
import tarfile

import pytest

from encoreos import update as U


@pytest.fixture
def boot(tmp_path, monkeypatch):
    b = tmp_path / "boot"
    (b / "boot" / "grub").mkdir(parents=True)
    (b / "encoreos").mkdir()
    (b / "encoreos" / "installed").write_text("x")
    (b / "encoreos" / "rootfs.squashfs").write_text("old system")
    (b / "boot" / "vmlinuz").write_text("old kernel")
    head = "# GRUB Environment Block\n"
    (b / "boot" / "grub" / "grubenv").write_text(head + "#" * (1024 - len(head)))
    monkeypatch.setattr(U, "BOOT", str(b))
    monkeypatch.setattr(U, "STATE", str(tmp_path / "update.json"))
    return b


def bundle(path, extra=None):
    with tarfile.open(path, "w") as t:
        files = {"encoreos/rootfs.squashfs": b"new system", "boot/vmlinuz": b"new kernel",
                 "boot/initrd.gz": b"initrd", "boot/grub/grub.cfg": b"cfg", "boot/grub/theme/t.txt": b"t"}
        files.update(extra or {})
        for name, data in files.items():
            ti = tarfile.TarInfo(name)
            ti.size = len(data)
            t.addfile(ti, io.BytesIO(data))


def test_env_roundtrip(boot):
    U.write_env({"encoreos_try": "next"})
    data = (boot / "boot" / "grub" / "grubenv").read_bytes()
    assert len(data) == 1024
    assert U.read_env() == {"encoreos_try": "next"}


def test_stage_try_and_keep(boot, tmp_path):
    b = tmp_path / "u.tar"
    bundle(b)
    U.stage(str(b), "preview-20261220-abc1234")
    assert U.read_env()["encoreos_try"] == "next"
    assert (boot / "encoreos" / "next" / "encoreos" / "rootfs.squashfs").read_text() == "new system"
    # GRUB tried it ("tried"); this start is the new system: keep it
    U.write_env({"encoreos_try": "tried"})
    assert U.confirm("quiet encoreos.system=next") == "kept"
    assert (boot / "encoreos" / "rootfs.squashfs").read_text() == "new system"
    assert (boot / "boot" / "vmlinuz").read_text() == "new kernel"
    assert not (boot / "encoreos" / "next").exists()
    assert "encoreos_try" not in U.read_env()


def test_failed_update_is_undone(boot, tmp_path):
    b = tmp_path / "u.tar"
    bundle(b)
    U.stage(str(b), "preview-20261220-abc1234")
    U.write_env({"encoreos_try": "tried"})          # it never confirmed
    assert U.confirm("quiet") == "undone"
    assert (boot / "encoreos" / "rootfs.squashfs").read_text() == "old system"
    assert not (boot / "encoreos" / "next").exists()
    assert json.loads((tmp_path / "update.json").read_text())["state"] == "undone"
    assert U.confirm("quiet") == "nothing"


def test_bundle_contents_are_checked(boot, tmp_path):
    for extra in ({"../etc/passwd": b"x"}, {"usr/bin/evil": b"x"}):
        b = tmp_path / "bad.tar"
        bundle(b, extra)
        with pytest.raises(U.UpdateError):
            U.stage(str(b), "t")
    b = tmp_path / "link.tar"
    with tarfile.open(b, "w") as t:
        ti = tarfile.TarInfo("boot/vmlinuz")
        ti.type = tarfile.SYMTYPE
        ti.linkname = "/etc/shadow"
        t.addfile(ti)
    with pytest.raises(U.UpdateError):
        U.stage(str(b), "t")


def test_commit_of():
    assert U.commit_of("preview-20261220-abc1234") == "abc1234"
    assert U.commit_of("abc1234 2026-12-20") == "abc1234"
    assert U.commit_of("development") == ""


def test_bios_systems_and_default(boot, monkeypatch):
    monkeypatch.setattr(U, "windows_present", lambda: True)
    assert [s[0] for s in U.bios_systems()] == ["encoreos", "windows"]
    assert U.bios_systems()[0][4] is True          # EncoreOS is the default
    U.set_bios("encoreos_default", "windows")
    assert U.read_env()["encoreos_default"] == "windows"
    assert [s[4] for s in U.bios_systems()] == [False, True]
    U.set_bios("encoreos_once", "encoreos")
    assert U.read_env()["encoreos_once"] == "encoreos"
    U.set_bios("encoreos_default", "encoreos")      # back to no default at all
    assert "encoreos_default" not in U.read_env()
    with pytest.raises(U.UpdateError):
        U.set_bios("encoreos_default", "../etc")
    # an update in progress is kept beside it
    U.write_env({"encoreos_try": "next"})
    U.set_bios("encoreos_default", "windows")
    assert U.read_env() == {"encoreos_try": "next", "encoreos_default": "windows"}


def test_bios_systems_without_windows_or_install(boot, monkeypatch):
    monkeypatch.setattr(U, "windows_present", lambda: False)
    assert [s[0] for s in U.bios_systems()] == ["encoreos"]
    with pytest.raises(U.UpdateError):
        U.set_bios("encoreos_default", "windows")
    (boot / "encoreos" / "installed").unlink()
    assert U.bios_systems() == []
