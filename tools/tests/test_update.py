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


def test_the_newest_release_by_date_and_its_image(boot, tmp_path, monkeypatch):
    def rel(tag, when, image=None, **more):
        assets = [{"name": n, "browser_download_url": f"https://x/{tag}/{n}", "size": 1} for n in (U.BUNDLE, "SHA256SUMS")]
        body = "**New since last week**\n" + (f"Built from: system image {image} (run 1), Media Creator 5df55a3 (run 2)." if image else "")
        return {"tag_name": tag, "published_at": when, "body": body, "assets": assets, **more}

    # the order GitHub gave on 2026-12-22: by name within the day
    rels = [rel("preview-20261222-cf37d6d", "2026-12-22T10:57:00Z", "cf37d6d"),
            rel("preview-20261222-234a9dd", "2026-12-22T22:12:00Z", "fc048cc"),
            rel("preview-20261222-2cedb94", "2026-12-22T17:13:00Z", "40c3519"),
            rel("preview-20261223-aaaaaaa", None, "bbbbbbb", draft=True)]
    monkeypatch.setattr(U, "get", lambda url, timeout=60: json.dumps(rels).encode())
    release = tmp_path / "release"
    monkeypatch.setattr(U, "RELEASE_FILE", str(release))
    release.write_text("40c3519 2026-12-22\n")
    assert U.check()[:3] == ["available", "40c3519 2026-12-22", "preview-20261222-234a9dd"]
    # the image is the one of the newest release, though its tag names another commit
    release.write_text("fc048cc 2026-12-22\n")
    assert U.check()[0] == "up-to-date"
    # releases without the line: the tag's commit
    assert U.image_of(rel("preview-20261220-abc1234", "2026-12-20T00:00:00Z")) == "abc1234"
    assert U.commit_of("preview-20261223-0105-fc048cc") == "fc048cc"


def test_room_is_checked_before_the_download(boot, tmp_path, monkeypatch):
    class St:
        f_frsize = 1 << 20
        f_bavail = 380
    monkeypatch.setattr(U.os, "statvfs", lambda p: St)
    U.check_room(300 << 20, str(tmp_path / "work"))
    with pytest.raises(U.UpdateError, match="startup partition.*640 MB are needed, 380 MB are free"):
        U.check_room(640 << 20, str(tmp_path / "work"))
    # what an earlier update left there makes way: then only the download lacks room
    nxt = boot / "encoreos" / "next" / "encoreos"
    nxt.mkdir(parents=True)
    with open(nxt / "rootfs.squashfs", "wb") as f:
        f.truncate(300 << 20)
    with pytest.raises(U.UpdateError, match="this computer's disk"):
        U.check_room(640 << 20, str(tmp_path / "work"))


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


def test_the_iommu_is_tried_once(tmp_path, monkeypatch):
    monkeypatch.setattr(U, "BOOT", str(tmp_path / "media"))
    monkeypatch.setattr(U, "STATE", str(tmp_path / "update.json"))
    grub = tmp_path / "media" / "boot" / "grub"
    grub.mkdir(parents=True)
    with pytest.raises(U.UpdateError):          # started from the stick
        U.set_iommu("on")
    monkeypatch.setattr(U, "installed", lambda: True)
    (grub / "grubenv").write_text("")
    U.write_env({"encoreos_default": "windows"})
    U.set_iommu("on")
    assert U.read_env() == {"encoreos_default": "windows", "encoreos_iommu": "try"}
    U.write_env({"encoreos_iommu": "tried"})    # GRUB
    U.confirm("quiet intel_iommu=on")
    assert U.read_env() == {"encoreos_iommu": "on"}
    U.set_iommu("on")
    assert U.read_env() == {"encoreos_iommu": "on"}
    U.write_env({"encoreos_iommu": "tried"})
    U.confirm("quiet")                          # it did not get here with it
    assert U.read_env() == {} and (tmp_path / "iommu-failed").exists()
    U.set_iommu("on")                           # once more, asked for
    assert not (tmp_path / "iommu-failed").exists()
    U.set_iommu("off")
    assert U.read_env() == {}


def test_the_boot_partition_is_written_only_while_writable(tmp_path, monkeypatch):
    """It is mounted read-only; a command that forgets that fails on a PC only."""
    monkeypatch.setattr(U, "BOOT", str(tmp_path / "media"))
    monkeypatch.setattr(U, "STATE", str(tmp_path / "update.json"))
    monkeypatch.setattr(U, "installed", lambda: True)
    grub = tmp_path / "media" / "boot" / "grub"
    grub.mkdir(parents=True)
    (grub / "grubenv").write_text("")
    mode = ["ro"]
    monkeypatch.setattr(U.os.path, "ismount", lambda p: str(p) == U.BOOT)
    monkeypatch.setattr(U.subprocess, "run", lambda c, **k: mode.append(c[2].split(",")[1]))
    write = U.write_env

    def checked(env):
        assert mode[-1] == "rw"
        write(env)
    write({"encoreos_iommu": "tried"})
    monkeypatch.setattr(U, "write_env", checked)
    U.confirm("quiet intel_iommu=on")
    assert U.read_env() == {"encoreos_iommu": "on"} and mode[-1] == "ro"
    U.set_iommu("off")
    U.set_iommu("on")
    assert U.read_env() == {"encoreos_iommu": "try"} and mode[-1] == "ro"
    write({"encoreos_try": "tried"})
    U.confirm("quiet")
    assert "encoreos_try" not in U.read_env() and mode[-1] == "ro"
