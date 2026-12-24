# SPDX-License-Identifier: GPL-2.0-or-later
"""Oracle VM tooling that can be tested without QEMU or Apple software:
MacBinary, the hfsutils session, and boot-image composition."""

import struct

import pytest

import fake_disc
from fixtures import have
from hfsplus_writer import Entry, build_image
from encoreos.disk import open_image
from encoreos.mac import macbinary
from encoreos.oracle import boot, hfsutil

needs_hfsutils = pytest.mark.skipif(not have("hformat"), reason="hfsutils not installed")


def test_macbinary_roundtrip():
    blob = macbinary.encode("Read Me", b"TEXT", b"ttxt", b"hello", b"rsrc!", 0x0100)
    mb = macbinary.decode(blob)
    assert (mb.name, mb.file_type, mb.creator, mb.data, mb.rsrc, mb.finder_flags) == \
        ("Read Me", b"TEXT", b"ttxt", b"hello", b"rsrc!", 0x0100)
    assert len(blob) % 128 == 0
    with pytest.raises(ValueError):
        macbinary.decode(b"\x01" * 200)


@needs_hfsutils
def test_hfs_session_put_and_read_back(tmp_path):
    vol = hfsutil.make_volume(tmp_path / "r.hfs", "Results", 4)
    with hfsutil.HFSSession(vol) as hfs:
        hfs.mkdirs("System Folder:Startup Items")
        hfs.mkdirs("System Folder:Startup Items")          # idempotent
        hfs.put("System Folder:Startup Items", "Probe", b"APPL", b"EnCo", b"code", b"res")
    with open_image(vol) as image:
        v = image.boot_volume
        assert v.name == "Results"
        node = v.lookup("System Folder:Startup Items:Probe")
        assert node.file_type == "APPL" and node.creator == "EnCo"
        assert v.read_data(node) == b"code" and v.read_rsrc(node) == b"res"


def _donor(tmp_path):
    """An APM disc with a fake driver partition in front of its volume."""
    entries = [Entry("Donor Folder:File", ftype=b"TEXT", creator=b"ttxt", data=b"x")]
    img = bytearray(fake_disc.wrap_apm(build_image("Donor", entries), 512, 512, 512))
    # Turn the map's spare room into a third entry: an "Apple_Driver_ATAPI"
    # partition holding recognisable bytes, as on real Apple CDs.
    at = 512 * 3
    struct.pack_into(">2sHIII", img, at, b"PM", 0, 3, 40, 8)
    img[at + 16:at + 25] = b"Macintosh"
    img[at + 48:at + 66] = b"Apple_Driver_ATAPI"
    for i in (1, 2):
        struct.pack_into(">I", img, 512 * i + 4, 3)       # pmMapBlkCnt = 3 entries
    img[40 * 512:48 * 512] = b"DRVR" * 1024
    path = tmp_path / "donor.img"
    path.write_bytes(bytes(img))
    return path


def test_compose_puts_target_volume_behind_donor_drivers(tmp_path):
    target_entries = [Entry(p, ftype=t, creator=c, data=d, rsrc=r)
                      for p, (t, c, d, r) in fake_disc.files().items() if "/" not in p]
    target = tmp_path / "target.iso"                       # bare volume, like the eMac CD
    target.write_bytes(build_image("Mac OS 9", target_entries, blessed="System Folder"))
    assert boot.layout_of(target).has_apm is False

    out = boot.compose(target, tmp_path / "boot.img", _donor(tmp_path))
    layout = boot.layout_of(out)
    assert layout.has_apm and layout.has_drivers
    with open_image(out) as image:
        vol = image.boot_volume
        assert vol.name == "Mac OS 9" and vol.system_folder is not None
        assert any(p.type == "Apple_Driver_ATAPI" for p in image.partitions)
    raw = out.read_bytes()
    assert raw[40 * 512:40 * 512 + 8] == b"DRVRDRVR"     # driver bytes kept as is
    vol_bytes = target.read_bytes()
    assert raw[layout.hfs_start:layout.hfs_start + len(vol_bytes)] == vol_bytes


def test_compose_requires_a_driver_donor(tmp_path):
    target = tmp_path / "bare.iso"
    target.write_bytes(build_image("Bare", []))
    with pytest.raises(boot.ComposeError, match="driver partitions"):
        boot.compose(target, tmp_path / "out.img")


def test_compose_copies_discs_that_already_have_drivers(tmp_path):
    donor = _donor(tmp_path)
    out = boot.compose(donor, tmp_path / "copy.img")
    assert out.read_bytes() == donor.read_bytes()


def test_qemu_args_attach_results_volume_over_usb(tmp_path):
    from encoreos.oracle.qemu import qemu_args

    args = qemu_args(tmp_path / "b.img", tmp_path / "r.hfs", tmp_path / "q.sock")
    joined = " ".join(args)
    assert "mac99,via=pmu" in joined and "usb-storage,drive=results" in joined
    assert "media=cdrom,readonly=on" in joined


def test_qemu_args_snapshot_restore_has_no_usb_and_incoming(tmp_path):
    from encoreos.oracle.qemu import qemu_args
    args = qemu_args(tmp_path / "b.img", None, tmp_path / "q.sock",
                     incoming=tmp_path / "vm.state")
    assert "usb-storage,drive=results" not in " ".join(args)
    assert args[args.index("-incoming") + 1] == f"file:{tmp_path / 'vm.state'}"


class _FakeQMP:
    def __init__(self, statuses):
        self.statuses = list(statuses)
        self.sent = []

    def command(self, name, **kw):
        self.sent.append(name)
        if name == "query-status":
            return {"return": {"status": self.statuses.pop(0)}}
        if name == "query-migrate":
            return {"return": {"status": "completed"}}
        return {"return": {}}


def test_wait_restored_resumes_a_vm_saved_stopped():
    from encoreos.oracle.qemu import _wait_restored
    q = _FakeQMP(["inmigrate", "postmigrate", "running"])
    _wait_restored(q, timeout=5)
    assert "cont" in q.sent


def test_hotplug_adds_block_node_then_usb_device(tmp_path):
    from encoreos.oracle.qemu import _hotplug_results
    q = _FakeQMP([])
    _hotplug_results(q, tmp_path / "r.hfs")
    assert q.sent[:2] == ["blockdev-add", "device_add"]


def test_qemu_args_machine_is_selectable(tmp_path, monkeypatch):
    from encoreos.oracle import qemu
    monkeypatch.setattr(qemu, "MACHINE", "paravirt")
    args = qemu.qemu_args(tmp_path / "b.img", None, tmp_path / "q.sock")
    assert args[args.index("-M") + 1] == "paravirt"


def test_qemu_args_ndrvloader_adds_loader_and_tablet(tmp_path, monkeypatch):
    from encoreos.oracle import qemu
    monkeypatch.setattr(qemu, "NDRVLOADER", "/x/ndrvloader")
    args = " ".join(qemu.qemu_args(tmp_path / "b.img", None, tmp_path / "q.sock"))
    assert "loader,addr=0x4000000,file=/x/ndrvloader" in args
    assert "boot-command=init-program go" in args and "virtio-tablet-pci" in args


def test_qemu_args_share_adds_9p(tmp_path, monkeypatch):
    from encoreos.oracle import qemu
    monkeypatch.setattr(qemu, "SHARE", "/srv/mac")
    args = " ".join(qemu.qemu_args(tmp_path / "b.img", None, tmp_path / "q.sock"))
    assert "local,id=hostfs,security_model=none,path=/srv/mac" in args
    assert "virtio-9p-pci,fsdev=hostfs,mount_tag=Host Files" in args


def test_qemu_args_encoreos_firmware(tmp_path, monkeypatch):
    from encoreos.oracle import qemu
    monkeypatch.setattr(qemu, "MACHINE", "paravirt,usb-input=off")
    monkeypatch.setattr(qemu, "NDRVLOADER", "/x/ndrvloader")
    monkeypatch.setattr(qemu, "MACOS_ROM", "/x/rom")
    monkeypatch.setattr(qemu, "FIRMWARE", "/x/fw.elf")
    args = qemu.qemu_args(tmp_path / "b.img", None, tmp_path / "q.sock")
    m = args[args.index("-M") + 1]
    assert m == "paravirt,usb-input=off,macos-rom=/x/rom,ndrvloader=/x/ndrvloader"
    assert args[args.index("-bios") + 1] == "/x/fw.elf"
    assert "loader,addr=0x4000000,file=/x/ndrvloader" not in " ".join(args)
    assert args[args.index("-rtc") + 1] == "base=localtime"


def test_qemu_args_encoreos_firmware_needs_rom(tmp_path, monkeypatch):
    import pytest
    from encoreos.oracle import qemu
    monkeypatch.setattr(qemu, "MACHINE", "paravirt")
    monkeypatch.setattr(qemu, "NDRVLOADER", "/x/ndrvloader")
    monkeypatch.setattr(qemu, "MACOS_ROM", None)
    monkeypatch.setattr(qemu, "FIRMWARE", "/x/fw.elf")
    with pytest.raises(RuntimeError):
        qemu.qemu_args(tmp_path / "b.img", None, tmp_path / "q.sock")


def test_qemu_args_startup_keys(tmp_path, monkeypatch):
    from encoreos.oracle import qemu
    monkeypatch.setattr(qemu, "MACHINE", "paravirt")
    monkeypatch.setattr(qemu, "NDRVLOADER", "/x/ndrvloader")
    monkeypatch.setattr(qemu, "MACOS_ROM", "/x/rom")
    monkeypatch.setattr(qemu, "FIRMWARE", "/x/fw.elf")
    monkeypatch.setattr(qemu, "STARTUP_KEYS", "shift")
    args = qemu.qemu_args(tmp_path / "b.img", None, tmp_path / "q.sock")
    assert args[args.index("-fw_cfg") + 1] == "name=opt/encoreos/startup-keys,string=shift"
    assert "virtio-keyboard-pci" in args


def test_install_says_which_disc_cannot_start(tmp_path):
    from encoreos.oracle import install

    install.check_disc(_donor(tmp_path))
    bare = tmp_path / "bare.hfs"
    bare.write_bytes(build_image("Bare", []))
    with pytest.raises(RuntimeError, match="mkboot"):
        install.check_disc(bare)
    empty = tmp_path / "empty.img"
    empty.write_bytes(bytes(8192))
    with pytest.raises(RuntimeError, match="no Mac OS volume"):
        install.check_disc(empty)
