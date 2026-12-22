"""EncoreOS Setup's disk rules (tools/encoreos/setup.py).

Partition tables are real (sgdisk/sfdisk on disk image files); what would
need root (mounting, mkfs on partition nodes, udev) is replaced. Nothing
here touches a real disk.
"""
import json
import os
import shutil
import subprocess

import pytest

from encoreos import setup as S

GIB = S.GIB
needs = pytest.mark.skipif(not (shutil.which("sgdisk") and shutil.which("sfdisk")),
                           reason="sgdisk/sfdisk not installed")


def make_disk(tmp_path, size_gib, parts, label="gpt"):
    """An image file with a partition table: parts = [(start_mib, size_mib, type), ...]."""
    img = tmp_path / "disk.img"
    with open(img, "wb") as f:
        f.truncate(size_gib * GIB)
    if label == "gpt":
        args = ["sgdisk", "-o"]
        for i, (start, size, typ) in enumerate(parts, 1):
            args += [f"-n{i}:{start * 2048}:{(start + size) * 2048 - 1}", f"-t{i}:{typ}"]
        subprocess.run(args + [str(img)], check=True, capture_output=True)
    else:
        script = "label: dos\n" + "".join(f"start={s * 2048}, size={n * 2048}, type=7\n"
                                           for s, n, _ in parts)
        subprocess.run(["sfdisk", "-q", str(img)], input=script, text=True, check=True,
                       capture_output=True)
    return str(img)


def lsblk_disk(path, size_gib, children, model="Test SSD"):
    return {"name": "sdz", "path": path, "size": size_gib * GIB, "type": "disk", "tran": "sata",
            "rm": False, "ro": False, "model": model, "serial": "SN1", "children": children}


def child(path, size_gib, fstype="", parttype="", label=""):
    return {"path": path, "size": int(size_gib * GIB), "fstype": fstype, "parttype": parttype,
            "label": label, "mountpoints": [None]}


def windows_layout(tmp_path, free_gib=40):
    total = 100 + free_gib
    img = make_disk(tmp_path, total, [(1, 100, "EF00"), (101, 16, "0C01"),
                                      (117, 100 * 1024 - 200, "0700"),
                                      (100 * 1024 - 83, 700, "2700")])
    kids = [child(img + "1", 0.1, "vfat", S.T_ESP),
            child(img + "2", 0.016, "", S.T_MSR),
            child(img + "3", 99, "ntfs", "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7", "Windows"),
            child(img + "4", 0.7, "ntfs", S.T_WINRE)]
    return img, lsblk_disk(img, total, kids)


def inside_windows(path, fstype):
    return {"vfat": "windows-boot", "ntfs": "windows"}.get(fstype, "")


@pytest.fixture(autouse=True)
def uefi(monkeypatch, tmp_path):
    efi = tmp_path / "efi"
    efi.mkdir()
    monkeypatch.setenv("ENCOREOS_SETUP_EFI", str(efi))
    return efi


# --- classifying -------------------------------------------------------------------

def test_classify_systems_and_data():
    none = lambda p, f: ""  # noqa: E731
    assert S.classify({"fstype": "BitLocker"}, none)[0] == "bitlocker"
    assert S.classify({"fstype": "crypto_LUKS"}, none)[0] == "luks"
    assert S.classify({"fstype": "LVM2_member"}, none)[0] == "lvm"
    assert S.classify({"fstype": "linux_raid_member"}, none)[0] == "raid"
    assert S.classify({"fstype": "apfs"}, none)[0] == "macos"
    assert S.classify({"fstype": "", "size": 500 * S.MIB}, none)[0] == "unknown"
    assert S.classify({"fstype": "", "size": 16 * S.MIB}, none)[0] == "empty"
    assert S.classify({"fstype": "ntfs", "path": "x"}, lambda p, f: "windows")[0] == "windows"
    assert S.classify({"fstype": "ntfs", "path": "x"}, none)[0] == "data"
    assert S.classify({"fstype": "ext4", "path": "x"}, lambda p, f: "linux")[0] == "linux"
    assert S.classify({"fstype": "ext4", "label": "ENCOREOS-DATA"}, none)[0] == "encoreos-data"
    assert S.classify({"fstype": "weirdfs"}, none)[0] == "unknown"
    for kind in ("bitlocker", "luks", "lvm", "raid", "macos", "unknown", "windows", "linux"):
        assert kind in S.SYSTEM_KINDS


def test_classify_tree(tmp_path):
    esp = tmp_path / "esp"
    (esp / "EFI" / "Microsoft" / "Boot").mkdir(parents=True)
    (esp / "EFI" / "Microsoft" / "Boot" / "bootmgfw.efi").write_bytes(b"")
    assert S.classify_tree(str(esp), "vfat") == "windows-boot"
    win = tmp_path / "win"
    (win / "WINDOWS" / "system32").mkdir(parents=True)
    assert S.classify_tree(str(win), "ntfs") == "windows"
    lin = tmp_path / "lin"
    (lin / "@" / "etc").mkdir(parents=True)
    (lin / "@" / "etc" / "os-release").write_text("ID=fedora\n")
    assert S.classify_tree(str(lin), "btrfs") == "linux"
    plain = tmp_path / "plain"
    plain.mkdir()
    assert S.classify_tree(str(plain), "ntfs") == ""


# --- what Setup offers -------------------------------------------------------------------

@needs
def test_windows_disk_with_free_space(tmp_path):
    img, d = windows_layout(tmp_path, free_gib=40)
    info = S.describe(d, "", True, inside_windows)
    assert info["systems"] == ["Windows"]
    assert set(info["options"]) == {"free"}           # never erase a Windows disk
    assert "Windows is kept" in info["options"]["free"]["text"]
    assert info["free"] >= 39 * GIB
    assert any("not touched" in n for n in info["notes"])


@needs
def test_windows_disk_without_room_explains(tmp_path):
    img, d = windows_layout(tmp_path, free_gib=8)
    info = S.describe(d, "", True, inside_windows)
    assert info["options"] == {}
    assert any("Shrink Volume" in n for n in info["notes"])


@needs
def test_bios_pc_never_adds_to_a_shared_disk(tmp_path):
    img, d = windows_layout(tmp_path, free_gib=40)
    info = S.describe(d, "", False, inside_windows)
    assert info["options"] == {}
    assert any("without UEFI" in n for n in info["notes"])


@needs
def test_mbr_disk_with_data_can_be_erased_not_added_to(tmp_path):
    img = make_disk(tmp_path, 64, [(1, 30 * 1024, "7")], label="dos")
    d = lsblk_disk(img, 64, [child(img + "1", 30, "ntfs", "0x7", "Backup")])
    info = S.describe(d, "", True, lambda p, f: "")
    assert set(info["options"]) == {"erase"}
    assert any("must be erased" in n for n in info["notes"])
    assert "Backup" in info["options"]["erase"]["losing"][0]


@needs
def test_unknown_or_encrypted_partitions_block_erasing(tmp_path):
    img = make_disk(tmp_path, 64, [(1, 30 * 1024, "8300")])
    for kids in ([child(img + "1", 30, "crypto_LUKS")], [child(img + "1", 30, "")]):
        info = S.describe(lsblk_disk(img, 64, kids), "", True, lambda p, f: "")
        assert "erase" not in info["options"]


@needs
def test_empty_disk_and_boot_media(tmp_path):
    img = tmp_path / "empty.img"
    with open(img, "wb") as f:
        f.truncate(64 * GIB)
    d = lsblk_disk(str(img), 64, [])
    info = S.describe(d, "", True, lambda p, f: "")
    assert set(info["options"]) == {"erase"}
    assert info["options"]["erase"]["text"] == "Install on this disk"
    info = S.describe(d, str(img), True, lambda p, f: "")
    assert info["options"] == {} and info.get("is_boot_media")


def test_mounted_disk_is_not_erased(tmp_path):
    d = lsblk_disk("/nonexistent", 64, [dict(child("/nonexistent1", 30, "ext4"), mountpoints=["/mnt"])])
    info = S.describe(d, "", True, lambda p, f: "")
    assert "erase" not in info["options"]


# --- planning and writing ---------------------------------------------------------

class Recorder:
    """Stands in for run(): sgdisk/sfdisk run for real on the image;
    mounting, mkfs, udev and GRUB are recorded."""

    def __init__(self, tamper=None):
        self.calls = []
        self.tamper = tamper

    def __call__(self, args, check=True, input=None):
        self.calls.append(args)
        if args[0] in ("sgdisk", "sfdisk"):
            if self.tamper and args[0] == "sgdisk" and any(a.startswith("-n") for a in args):
                out = subprocess.run(args, capture_output=True, text=True)
                self.tamper(args[-1])
                return out.stdout
            p = subprocess.run(args, capture_output=True, text=True, input=input)
            if check and p.returncode:
                raise S.SetupError(p.stderr)
            return p.stdout
        return ""


@needs
def test_free_space_install_keeps_every_existing_entry(tmp_path, monkeypatch):
    img, d = windows_layout(tmp_path, free_gib=40)
    info = S.describe(d, "", True, inside_windows)
    p = S.plan(info, "free", mac_gb=20)
    before = S.entries(img)
    rec = Recorder()
    monkeypatch.setattr(S, "run", rec)
    monkeypatch.setattr(S, "wait_node", lambda path, timeout=15: None)
    boot, data = S.partition(p, str(tmp_path), open(tmp_path / "log", "w"))
    after = S.entries(img)
    for n, e in before.items():
        assert after[n] == e                         # unchanged, field by field
    new = {n: e for n, e in after.items() if n not in before}
    assert len(new) == 2
    types = sorted(e["type"].lower() for e in new.values())
    assert types == sorted([S.T_ESP, S.T_LINUX])
    esp = next(e for e in new.values() if e["type"].lower() == S.T_ESP)
    assert esp["size"] * 512 == S.ESP_SIZE
    assert S.ESP_SIZE > 2 * 1400 * S.MIB        # two systems, twice as large as today's
    assert boot.endswith("5") and data.endswith("6")
    # the backup of the original table was taken first
    assert os.path.exists(tmp_path / "partition-table.gpt")
    made = [c[0] for c in rec.calls]
    assert "mkfs.vfat" in made and "mkfs.ext4" in made
    assert "wipefs" in made
    # wipefs only ever on the new partitions, never on the disk
    assert all(c[-1] in (boot, data) for c in rec.calls if c[0] == "wipefs")


@needs
def test_changed_entry_is_restored(tmp_path, monkeypatch):
    img, d = windows_layout(tmp_path, free_gib=40)
    p = S.plan(S.describe(d, "", True, inside_windows), "free")
    before = S.entries(img)

    def tamper(dev):     # something renames Windows' partition behind our back
        subprocess.run(["sgdisk", "-c3:oops", dev], check=True, capture_output=True)
    monkeypatch.setattr(S, "run", Recorder(tamper))
    monkeypatch.setattr(S, "wait_node", lambda path, timeout=15: None)
    with pytest.raises(S.SetupError, match="put back"):
        S.partition(p, str(tmp_path), open(tmp_path / "log", "w"))
    assert S.entries(img) == before


@needs
def test_apply_refuses_a_changed_disk(tmp_path, monkeypatch):
    img, d = windows_layout(tmp_path, free_gib=40)
    info = S.describe(d, "", True, inside_windows)
    p = S.plan(info, "free")
    src = tmp_path / "media"
    (src / "encoreos").mkdir(parents=True)
    (src / "encoreos" / "rootfs.squashfs").write_bytes(b"x")
    subprocess.run(["sgdisk", "-c3:renamed", img], check=True, capture_output=True)
    monkeypatch.setattr(S, "boot_media_disk", lambda: "")
    with pytest.raises(S.SetupError, match="changed"):
        S.apply(p, source=str(src), state_dir=str(tmp_path / "w"))


@needs
def test_apply_requires_the_mode_still_offered(tmp_path):
    img, d = windows_layout(tmp_path, free_gib=40)
    p = S.plan(S.describe(d, "", True, inside_windows), "free")
    later = [dict(path=img, options={})]
    with pytest.raises(S.SetupError, match="no longer"):
        S.apply(p, disks=later)


@needs
def test_plan_refuses_modes_not_offered(tmp_path):
    img, d = windows_layout(tmp_path, free_gib=40)
    info = S.describe(d, "", True, inside_windows)
    with pytest.raises(S.SetupError):
        S.plan(info, "erase")


@needs
def test_erase_plan_layout(tmp_path):
    img = tmp_path / "empty.img"
    with open(img, "wb") as f:
        f.truncate(64 * GIB)
    info = S.describe(lsblk_disk(str(img), 64, []), "", False, lambda p, f: "")
    p = S.plan(info, "erase")
    roles = [n["role"] for n in p["new"]]
    assert roles == ["bios", "boot", "data"]
    assert p["new"][1]["end"] - p["new"][1]["start"] == S.ESP_SIZE
    assert p["new"][2]["end"] <= 64 * GIB - S.ALIGN
    json.dumps(p)


def test_free_regions_alignment():
    tbl = {"label": "gpt", "sectorsize": 512, "firstlba": 34, "lastlba": 2 * 1024 * 2048 - 34,
           "partitions": [{"start": 2048, "size": 2048}, {"start": 1000000, "size": 4096}]}
    regs = S.free_regions(tbl, 2 * GIB)
    for a, b in regs:
        assert a % S.ALIGN == 0 and b % S.ALIGN == 0 and b > a
    assert regs[0][0] == 2 * S.MIB


# --- Advanced -------------------------------------------------------------------------

def linux_and_data_layout(tmp_path):
    """Windows-like disk with an old Linux partition (30 GB) after it."""
    img = make_disk(tmp_path, 120, [(1, 100, "EF00"), (101, 16, "0C01"),
                                    (117, 60 * 1024, "0700"), (61 * 1024, 30 * 1024, "8300")])
    kids = [child(img + "1", 0.1, "vfat", S.T_ESP), child(img + "2", 0.016, "", S.T_MSR),
            child(img + "3", 60, "ntfs", "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7", "Windows"),
            child(img + "4", 30, "ext4", S.T_LINUX, "oldlinux")]
    return img, lsblk_disk(img, 120, kids)


def inside_all(path, fstype):
    return {"vfat": "windows-boot", "ntfs": "windows", "ext4": "linux"}.get(fstype, "")


@needs
def test_advanced_replaces_a_chosen_partition(tmp_path, monkeypatch):
    img, d = linux_and_data_layout(tmp_path)
    info = S.describe(d, "", True, inside_all)
    assert info["advanced"]["allowed"]
    p = S.plan_advanced(info, [], "part:4")
    assert p["delete"] == [4] and p["deleting_systems"] == ["Linux"]
    before = S.entries(img)
    monkeypatch.setattr(S, "run", Recorder())
    monkeypatch.setattr(S, "wait_node", lambda path, timeout=15: None)
    boot, data = S.partition(p, str(tmp_path), open(tmp_path / "log", "w"))
    after = S.entries(img)
    for n in ("1", "2", "3"):
        assert after[n] == before[n]
    assert "4" not in after                               # deleted, and its number not reused
    assert after["5"]["type"].lower() == S.T_ESP
    assert after["6"]["type"].lower() == S.T_LINUX
    old = before["4"]
    assert after["5"]["start"] >= old["start"]
    assert after["6"]["start"] + after["6"]["size"] <= old["start"] + old["size"]


@needs
def test_advanced_size_and_limits(tmp_path):
    img, d = linux_and_data_layout(tmp_path)
    info = S.describe(d, "", True, inside_all)
    region = info["regions"][-1]
    p = S.plan_advanced(info, [], f"free:{region[0]}:{region[1]}", size_gb=20)
    total = p["new"][-1]["end"] - p["new"][0]["start"]
    assert total == 20 * GIB
    with pytest.raises(S.SetupError):
        S.plan_advanced(info, [], f"free:{region[0]}:{region[1]}", size_gb=8)
    with pytest.raises(S.SetupError):        # not free: Windows is there
        q = next(x for x in info["partitions"] if x["number"] == 3)
        S.plan_advanced(info, [], f"free:{q['start']}:{q['start'] + q['size']}")
    with pytest.raises(S.SetupError):
        S.plan_advanced(info, [9], "part:4")


def test_advanced_refuses_mounted_and_mbr():
    d = lsblk_disk("/nonexistent", 64, [dict(child("/nonexistent1", 30, "ext4"), mountpoints=["/mnt"])])
    info = S.describe(d, "", True, lambda p, f: "")
    info["partitions"][0]["number"] = 1
    info["advanced"] = {"allowed": True}
    with pytest.raises(S.SetupError, match="in use"):
        S.plan_advanced(info, [1], "part:1")


@needs
def test_raid_member_with_a_table_is_left_alone(tmp_path, monkeypatch):
    img = make_disk(tmp_path, 64, [(1, 30 * 1024, "8300")])
    d = lsblk_disk(img, 64, [child(img + "1", 30, "ext4")])
    d["fstype"] = "linux_raid_member"
    info = S.describe(d, "", True, lambda p, f: "")
    assert info["options"] == {} and not info["advanced"]["allowed"]


@needs
def test_bios_advanced_refused_beside_another_system(tmp_path, monkeypatch):
    img, d = linux_and_data_layout(tmp_path)
    info = S.describe(d, "", True, inside_all)
    monkeypatch.setenv("ENCOREOS_SETUP_EFI", str(tmp_path / "no-such-dir"))
    region = info["regions"][-1]
    with pytest.raises(S.SetupError, match="no longer start"):
        S.plan_advanced(info, [], f"free:{region[0]}:{region[1]}")


def test_bios_own_ignores_only_encoreos():
    disk = {"partitions": [{"kind": "encoreos-boot", "number": 2}, {"kind": "encoreos-data", "number": 3},
                           {"kind": "bios-boot", "label": "BIOS boot", "number": 1}]}
    assert S.disk_is_encoreos_only(disk)
    disk["partitions"].append({"kind": "lvm", "number": 4})
    assert not S.disk_is_encoreos_only(disk)
    assert S.disk_is_encoreos_only(disk, deleting=(4,))
    disk["partitions"][2]["label"] = "BIOS boot partition"     # another system's
    assert not S.disk_is_encoreos_only(disk, deleting=(4,))


def test_truly_empty(tmp_path, monkeypatch):
    f = tmp_path / "part"
    with open(f, "wb") as g:
        g.truncate(200 * 1024 * 1024)
    monkeypatch.setattr(S, "run", lambda args, check=True, input=None: "")
    assert S.truly_empty(str(f))
    with open(f, "r+b") as g:                       # an ext4 backup superblock survives
        g.seek(32768 * 1024 + 56)
        g.write(b"\x53\xef")
    assert not S.truly_empty(str(f))


# --- a live system kept on the stick ------------------------------------------------

def stick_image(tmp_path, stick_gib):
    """The EncoreOS image as the Media Creator writes it (its GPT made for
    the image's own size), on a larger stick."""
    img = make_disk(tmp_path, 1, [(1, 100, "EF00"), (101, 600, "0700")])
    with open(img, "r+b") as f:
        f.truncate(stick_gib * GIB)
    return img


@needs
def test_live_data_partition_added_after_the_image(tmp_path, monkeypatch):
    img = stick_image(tmp_path, 12)
    before = S.entries(img)
    assert S.live_space(img) > 10 * GIB
    rec = Recorder()
    monkeypatch.setattr(S, "run", rec)
    monkeypatch.setattr(S, "wait_node", lambda path, timeout=15: None)
    node = S.live_data(img)
    after = S.entries(img)
    for n, e in before.items():
        assert after[n] == e                         # the image's own entries are untouched
    new = [e for n, e in after.items() if n not in before]
    assert len(new) == 1 and new[0]["name"] == "ENCOREOS-DATA"
    assert new[0]["start"] * 512 >= 701 * S.MIB
    assert node.endswith("3")
    assert ["mkfs.ext4", "-q", "-F", "-L", "ENCOREOS-DATA", node] in rec.calls
    # once there, no second one is offered
    monkeypatch.undo()
    assert S.live_space(img) == 0


@needs
def test_live_data_needs_room(tmp_path, monkeypatch):
    img = stick_image(tmp_path, 6)
    assert S.live_space(img) == 0
    monkeypatch.setattr(S, "run", Recorder())
    with pytest.raises(S.SetupError, match="not enough free space"):
        S.live_data(img)


def test_live_data_never_on_a_cd():
    assert S.live_space("/dev/sr0") == 0
    with pytest.raises(S.SetupError):
        S.live_data("/dev/sr0")


def test_live_region_rules():
    parts = [{"start": 2048, "size": 204800, "name": "ESP"}]
    tbl = {"label": "gpt", "sectorsize": 512, "partitions": parts}
    r = S.live_region(tbl, 16 * GIB)
    assert r and r[0] % S.ALIGN == 0 and r[1] - r[0] > 15 * GIB
    assert S.live_region({**tbl, "label": "dos"}, 16 * GIB) is None
    assert S.live_region({**tbl, "partitions": parts + [{"start": 300000, "size": 10, "name": "ENCOREOS-DATA"}]},
                         16 * GIB) is None


@needs
def test_live_format_only_the_empty_partition_left_for_it(tmp_path, monkeypatch):
    img = make_disk(tmp_path, 2, [(1, 100, "EF00"), (101, 600, "0700"), (702, 1000, "8300")])
    subprocess.run(["sgdisk", "-c3:ENCOREOS-DATA", img], check=True, capture_output=True)
    rec = Recorder()
    monkeypatch.setattr(S, "run", rec)
    monkeypatch.setattr(S, "has_filesystem", lambda node: False)
    node = S.live_format(img)
    assert node.endswith("3") and ["mkfs.ext4", "-q", "-L", "ENCOREOS-DATA", node] in rec.calls
    # anything in it already: left alone
    monkeypatch.setattr(S, "has_filesystem", lambda node: True)
    with pytest.raises(S.SetupError, match="left alone"):
        S.live_format(img)
    # no such partition (a plain image): nothing done
    plain = make_disk(tmp_path / "x" if (tmp_path / "x").mkdir() is None else tmp_path, 1, [(1, 100, "EF00")])
    with pytest.raises(S.SetupError, match="no partition"):
        S.live_format(plain)


def test_carry_copies_the_mac_os_tried_and_grows_it(tmp_path, monkeypatch, capsys):
    src, dst = tmp_path / "live", tmp_path / "pc"
    src.mkdir()
    dst.mkdir()
    img = src / "macos.img"
    with open(img, "wb") as f:              # sparse, with data at both ends
        f.write(b"ER" + bytes(510))
        f.seek(64 * S.MIB - 4)
        f.write(b"tail")
    (src / "macos-rom.bin").write_bytes(b"rom")
    (src / "maclocale").write_text("en_US\n")
    (src / "settings.conf").write_text("net-mode=wifi\nmac-disk-size=2048\n")
    (dst / "settings.conf").write_text("mac-disk-size=20480\ncomputer-name=Den\n")
    (src / "linux-home").mkdir()
    (src / "linux-home" / "note").write_text("x")
    # 8 GB free whatever this computer has: with under 2 GB nothing of the
    # Linux home is carried, and this test failed

    class Room:
        f_bavail, f_frsize = 8 << 10, 1 << 20
    monkeypatch.setattr(S.os, "statvfs", lambda p: Room)
    grown = []
    assert S.carry_into(str(src), str(dst), installed=lambda p: True,
                        grow=lambda p, mb: grown.append(mb) or True)
    out = dst / "macos.img"
    assert out.read_bytes() == img.read_bytes()
    assert os.stat(out).st_blocks * 512 < 16 * S.MIB         # holes kept
    assert (dst / "macos-rom.bin").read_bytes() == b"rom" and not (dst / "macos.img.part").exists()
    assert (dst / "linux-home" / "note").read_text() == "x" and (dst / "maclocale").exists()
    # Setup's choices win over the live system's; the rest comes along
    conf = (dst / "settings.conf").read_text().splitlines()
    assert "net-mode=wifi" in conf and "mac-disk-size=20480" in conf and "mac-disk-size=2048" not in conf
    assert grown == [64 + 8192 - 1024]
    assert "progress 100" in capsys.readouterr().out


def test_carry_tree_keeps_links_modes_and_owners(tmp_path, monkeypatch):
    src = tmp_path / "linux-system"
    (src / "usr").mkdir(parents=True)
    (src / "usr" / "a").write_bytes(b"object" * 1000)
    os.link(src / "usr" / "a", src / "usr" / "b")
    (src / "bin").symlink_to("usr")
    (src / "usr" / "su").write_text("x")
    if os.geteuid() == 0:
        os.chown(src / "usr" / "su", 1234, 4321)
    os.chmod(src / "usr" / "su", 0o4755)
    pc = tmp_path / "pc"
    pc.mkdir()
    monkeypatch.setattr(S, "GIB", 1)            # the room asked for on top
    assert S.carry_tree(str(src), str(pc / "linux-system"), 80, 95, "t")
    out = pc / "linux-system"
    assert os.stat(out / "usr" / "a").st_ino == os.stat(out / "usr" / "b").st_ino
    assert os.readlink(out / "bin") == "usr"
    st = os.stat(out / "usr" / "su")
    assert st.st_mode & 0o7777 == 0o4755
    if os.geteuid() == 0:
        assert (st.st_uid, st.st_gid) == (1234, 4321)
    # one already there is kept, and a tree that does not fit is left out whole
    assert not S.carry_tree(str(src), str(out), 80, 95, "t")
    monkeypatch.setattr(S, "GIB", 1 << 50)
    assert not S.carry_tree(str(src), str(pc / "other"), 80, 95, "t")
    assert not (pc / "other").exists() and not (pc / "other.part").exists()


def test_carry_leaves_out_a_mac_os_not_installed(tmp_path):
    src, dst = tmp_path / "live", tmp_path / "pc"
    src.mkdir()
    dst.mkdir()
    (src / "macos.img").write_bytes(bytes(4096))
    (src / "macos-rom.bin").write_bytes(b"rom")
    assert not S.carry_into(str(src), str(dst), installed=lambda p: False, grow=lambda p, mb: True)
    assert not (dst / "macos.img").exists()
    # and an EncoreOS partition that already has a Mac OS disk keeps it
    (dst / "macos.img").write_bytes(b"mine")
    assert not S.carry_into(str(src), str(dst), installed=lambda p: True, grow=lambda p, mb: True)
    assert (dst / "macos.img").read_bytes() == b"mine"
