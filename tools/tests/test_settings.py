"""EncoreOS Preferences -> machine settings (encoreos.settings)."""

from encoreos.settings import machine_from, parse_prefs


def test_parse_cr_lines_and_comments():
    p = parse_prefs("# EncoreOS settings\rmac-memory-mb=1024\rmac-processor=g3\r\rbad line\r")
    assert p == {"mac-memory-mb": "1024", "mac-processor": "g3"}


def test_defaults_and_args():
    m = machine_from({}, host_mb=16384)
    assert (m.memory_mb, m.cpu, m.net) == (512, "g4", "nat")
    args = m.qemu_args()
    assert args[:4] == ["-cpu", "g4", "-m", "512"]
    assert "virtio-net-pci,netdev=net0" in args


def test_memory_limits():
    assert machine_from({"mac-memory-mb": "1024"}, host_mb=16384).memory_mb == 1024
    assert machine_from({"mac-memory-mb": "9999"}, host_mb=16384).memory_mb == 1536
    assert machine_from({"mac-memory-mb": "64"}, host_mb=16384).memory_mb == 128
    small = machine_from({"mac-memory-mb": "1536"}, host_mb=2048)
    assert small.memory_mb == 1024 and any("half" in n for n in small.notes)
    bad = machine_from({"mac-memory-mb": "lots"}, host_mb=16384)
    assert bad.memory_mb == 512 and bad.notes


def test_processor_and_network():
    assert machine_from({"mac-processor": "g3"}, host_mb=8192).cpu == "750"
    m = machine_from({"net-mode": "bridged", "mac-translation": "compatible"}, host_mb=8192)
    assert m.net == "nat" and len(m.notes) == 1
    assert m.env()["ENCOREOS_COMPATIBLE"] == "1"
    assert machine_from({}, host_mb=8192).env()["ENCOREOS_COMPATIBLE"] == "0"


def test_every_setting_in_the_control_panel_is_read_by_something():
    # five of them were only stored, for days (found 2026-12-22)
    import re
    from pathlib import Path
    root = Path(__file__).resolve().parents[2]
    panel = (root / "os/controlpanel/encoreos-cp.c").read_text()
    keys = re.findall(r'\{ kSec\w+, kKind\w+, "([a-z0-9-]+)"', panel)
    assert len(keys) > 20
    overlay = root / "os/buildroot/board/encoreos/rootfs-overlay/usr/libexec/encoreos"
    shell = (overlay / "session").read_text() + (root / "iso/init").read_text()
    # services.rs lists every known setting, so there only a use of one counts
    services = (root / "host/encored/src/services.rs").read_text()
    others = "".join(p.read_text() for p in (root / "host/encored/src").glob("*.rs") if p.name != "services.rs")
    own = {"display-advanced"}          # the panel's: shows more of itself
    for k in set(keys) - own:
        used = re.search(rf"setting {k}\b|\^{k}=", shell) or f'get("{k}")' in services or f'"{k}"' in others
        assert used, f"{k} is shown in the control panel, but nothing reads it"


def test_launch_args_apply_settings(tmp_path):
    from encoreos.settings import launch_args

    cmd, m = launch_args(tmp_path / "hd.img", "qemu", "rom", "ldr", "vga.ndrv",
                         prefs={"mac-memory-mb": "768", "mac-processor": "g3"}, extra=["-S"])
    assert cmd[0] == "qemu" and cmd[-1] == "-S"
    assert "paravirt,usb-input=off,macos-rom=rom,ndrvloader=ldr,display-ndrv=vga.ndrv" in cmd
    assert cmd[cmd.index("-m") + 1] == str(m.memory_mb)
    assert cmd[cmd.index("-cpu") + 1] == "750"


def test_display_gpu_gives_the_radeon():
    m = machine_from({}, host_mb=8192)
    assert not m.gpu and "ati-vga" not in " ".join(m.qemu_args())
    m = machine_from({"display-gpu": "1"}, host_mb=8192)
    args = m.qemu_args()
    assert args[args.index("-vga") + 1] == "none"
    dev = args[args.index("-vga") + 3]
    assert dev.startswith("ati-vga,") and "model=r100" in dev and "vgamem_mb=64" in dev
    assert "guest_hwcursor=on" in dev and "refresh_rate=60000" in dev
    assert "-prom-env" not in args                 # auto size: the session decides
    m = machine_from({"display-gpu": "yes"}, host_mb=8192)
    assert not m.gpu and any("display-gpu" in n for n in m.notes)


def test_graphics_settings():
    m = machine_from({"display-gpu": "1", "display-vram-mb": "128", "display-size": "1360x768",
                      "display-refresh": "75", "display-hw-cursor": "0"}, host_mb=8192)
    args = m.qemu_args()
    dev = args[args.index("-vga") + 3]
    assert "vgamem_mb=128" in dev and "xres=1360,yres=768" in dev
    assert "refresh_rate=75000" in dev and "x-vblank-hz=75" in dev and "guest_hwcursor=off" in dev
    assert args[args.index("-prom-env") + 1] == "encoreos-display=1360x768"
    assert not m.notes
    m = machine_from({"display-gpu": "1", "display-vram-mb": "1024", "display-size": "huge",
                      "display-refresh": "1000"}, host_mb=8192)
    assert m.vram_mb == 64 and m.size is None and m.refresh == 60 and len(m.notes) == 3
    m = machine_from({"display-gpu": "1", "display-vram-mb": "16"}, host_mb=8192)
    assert m.vram_mb == 16 and any("too little" in n for n in m.notes)
    m = machine_from({"display-gpu": "1", "display-vram-mb": "32", "display-size": "2048x2100"},
                     host_mb=8192)
    assert any("more video memory" in n for n in m.notes)


def test_standard_display_video_memory_and_ultrawide():
    m = machine_from({"display-size": "3440x1440"}, host_mb=8192)
    args = m.qemu_args()
    dev = args[args.index("-vga") + 3]
    assert dev.startswith("VGA,vgamem_mb=64") and "xres=3440,yres=1440" in dev and not m.notes
    m = machine_from({"display-gpu": "1", "display-size": "3440x1440"}, host_mb=8192)
    assert m.size is None and any("wider" in n for n in m.notes)
    m = machine_from({"display-vram-mb": "16", "display-size": "5120x1440"}, host_mb=8192)
    assert any("more video memory" in n for n in m.notes)


def test_scaling_filter():
    m = machine_from({}, host_mb=8192)
    assert m.env() == {"ENCOREOS_SCALE_FILTER": "sharp-smooth", "ENCOREOS_INTEGER_SCALE": "0", "ENCOREOS_COMPATIBLE": "0"}
    m = machine_from({"display-filter": "sharp", "display-integer-scale": "1"}, host_mb=8192)
    assert m.env() == {"ENCOREOS_SCALE_FILTER": "sharp", "ENCOREOS_INTEGER_SCALE": "1", "ENCOREOS_COMPATIBLE": "0"}
    m = machine_from({"display-filter": "blurry"}, host_mb=8192)
    assert m.filter == "sharp-smooth" and m.notes


def test_texture_quality():
    m = machine_from({"display-gpu": "1", "display-tex-filter": "2", "display-anisotropy": "16"}, host_mb=8192)
    dev = m.qemu_args()[m.qemu_args().index("-vga") + 3]
    assert "x-tex-filter=2" in dev and "x-anisotropy=16" in dev
    dev = machine_from({"display-gpu": "1"}, host_mb=8192).qemu_args()
    assert "x-tex-filter" not in " ".join(dev) and "x-anisotropy" not in " ".join(dev)
    m = machine_from({"display-tex-filter": "9", "display-anisotropy": "3"}, host_mb=8192)
    assert m.tex_filter == 0 and m.anisotropy == 0 and len(m.notes) == 2


def test_the_images_encored_knows_it_is_the_pc():
    """Without ENCORED_PC it takes itself for a test run, and sets neither
    clock nor firewall and hears of no disk (true of every image until
    2027-01-01)."""
    from pathlib import Path
    unit = Path(__file__).resolve().parents[2] / "os/buildroot/board/encoreos/rootfs-overlay/etc/systemd/system/encored.service"
    assert "\nEnvironment=ENCORED_PC=1\n" in unit.read_text()
