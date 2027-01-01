"""EncoreOS settings from inside Mac OS, applied when Mac OS starts.

The EncoreOS control panel (os/controlpanel) saves "EncoreOS Preferences"
in the Preferences folder as ``key=value`` lines (docs/design/
encoreos-settings.md, rule 10: everything is configured inside EncoreOS).
Settings that change the machine Mac OS runs on can only take effect at
the next start, so whatever starts Mac OS reads them from the Mac disk
first. Later `encored` does this over the Bridge; until then the
launcher here reads the disk image directly with EncoreOS's own HFS/HFS+
reader.

Machine settings and how they are applied:

- ``mac-memory-mb``: guest RAM (``-m``), never more than half the PC's
  memory so Linux programs keep the rest (docs/design/
  native-performance.md), and within what Mac OS 9 uses (128 to 1536 MB).
- ``mac-processor``: ``g4`` (PowerPC 7400 class, AltiVec) or ``g3``
  (PowerPC 750).
- ``net-mode``: ``nat`` (QEMU user networking: the PC's connection) or
  ``bridged`` (a tap device on the PC's network; needs encored to set up,
  so for now it is reported and NAT is used).
- ``display-gpu``: ``1`` gives Mac OS the emulated ATI Radeon R100
  (macrt patch 0011) instead of the paravirtual display, so the ATI
  extensions installed from the user's disc draw OpenGL and RAVE 3D on the
  PC's GPU.
- ``display-vram-mb``: video memory, 16, 32, 64 or 128 MB (default 64),
  for either card; the standard display can then show 3440x1440 and
  5120x1440 natively. 128 MB is the most an R100 addresses (its offset registers
  are 27 bits) and needs macrt's 1.75 GiB PCI window (patch 0012). Below
  32 MB the ATI driver's back buffer falls off the end of video memory and
  3D frames are black (Quake III, 2026-12-18), so 16 is accepted only for
  2D use and reported.
- ``display-size``: ``auto`` (the monitor's size, as the session works it
  out, ultrawide included) or ``WIDTHxHEIGHT``; at most 2048 wide on the
  Radeon (its Mac OS driver's limit). With the Radeon the size becomes the card's
  EDID mode and ``-prom-env encoreos-display=WxH`` for the EncoreOS
  Display extension (guest/display).
- ``display-refresh``: the refresh rate the card's EDID offers, 50 to 240
  Hz (default 60).
- ``display-hw-cursor``: ``1`` (default) lets the ATI driver use the card's
  hardware cursor.
- ``display-filter``: how the Mac screen is scaled to the monitor:
  ``sharp`` (nearest), ``smooth`` (bilinear) or ``sharp-smooth`` (default:
  nearest up to the next whole multiple, then bilinear down; macrt patch
  0013). ``display-integer-scale`` ``1`` scales by whole multiples only,
  with borders. Passed to macrt as ENCOREOS_SCALE_FILTER and
  ENCOREOS_INTEGER_SCALE (``Machine.env``).
- ``display-tex-filter`` (``0`` as the game asks, ``1`` bilinear, ``2``
  trilinear) and ``display-anisotropy`` (``0``, 2, 4, 8, 16): texture
  quality on the Radeon (macrt patch 0014; advanced options in the
  control panel).
- ``mac-translation`` ``compatible`` starts macrt with ENCOREOS_COMPATIBLE=1
  (macrt patch 0029): no shortcuts, QEMU's own translation.
- ``mac-mp-all-cores``, ``net-mode`` ``bridged`` and ``net-appletalk`` are
  not shown in the control panel until something acts on them.
"""

from __future__ import annotations

import os
from dataclasses import dataclass, field
from pathlib import Path

PREFS_PATH = ("Preferences", "EncoreOS Preferences")

DEFAULTS = {
    "mac-memory-mb": "512",
    "mac-processor": "g4",
    "mac-translation": "fast",
    "mac-mp-all-cores": "1",
    "net-mode": "nat",
    "display-gpu": "0",
    "display-vram-mb": "64",
    "display-size": "auto",
    "display-refresh": "60",
    "display-hw-cursor": "1",
    "display-filter": "sharp-smooth",
    "display-integer-scale": "0",
    "display-tex-filter": "0",
    "display-anisotropy": "0",
}

FILTERS = ("sharp", "smooth", "sharp-smooth")

VRAM_SIZES = (16, 32, 64, 128)

# ATI's Mac OS 9 driver ignores the monitor's EDID (and offers only its own
# list) above 2048 pixels wide: 2560x1080 and 3440x1440 failed, 2048 is the
# top of its list (2026-12-18)
RADEON_MAX_WIDTH = 2048



def radeon_device(vram_mb: int = 64, size: tuple[int, int] | None = None,
                  refresh: int = 60, hw_cursor: bool = True,
                  tex_filter: int = 0, anisotropy: int = 0) -> str:
    """The emulated Radeon's -device line (no option ROM: the EncoreOS
    firmware sets the card up). ``size`` becomes the EDID's preferred
    mode."""
    dev = (f"ati-vga,id=gpu,model=r100,vgamem_mb={vram_mb},romfile=,"
           f"guest_hwcursor={'on' if hw_cursor else 'off'},refresh_rate={refresh * 1000},"
           f"x-vblank-hz={refresh}")
    if tex_filter:
        dev += f",x-tex-filter={tex_filter}"
    if anisotropy:
        dev += f",x-anisotropy={anisotropy}"
    if size:
        dev += f",xres={size[0]},yres={size[1]}"
    return dev


def parse_size(text: str) -> tuple[int, int] | None:
    """``WIDTHxHEIGHT`` within what Mac OS 9 and the R100 can show."""
    w, sep, h = text.lower().partition("x")
    if not sep or not w.isdigit() or not h.isdigit():
        return None
    w, h = int(w), int(h)
    if not (640 <= w <= 8192 and 480 <= h <= 4096):
        return None
    return w, h

CPU_MODELS = {"g4": "g4", "g3": "750"}


def parse_prefs(text: str) -> dict[str, str]:
    """``key=value`` lines (CR or LF), '#' comments ignored."""
    out: dict[str, str] = {}
    for line in text.replace("\r", "\n").split("\n"):
        line = line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        k, v = line.split("=", 1)
        out[k.strip()] = v.strip()
    return out


def read_prefs(disk: Path) -> dict[str, str]:
    """The EncoreOS Preferences on a Mac OS disk image ({} if absent)."""
    from .disk.image import open_image

    with open_image(disk) as img:
        vol = img.boot_volume
        if vol is None:
            return {}
        sysf = vol.system_folder
        if sysf is None:
            return {}
        node = sysf
        for name in PREFS_PATH:
            node = vol.child(node.cnid, name)
            if node is None:
                return {}
        return parse_prefs(vol.read_data(node).decode("mac_roman", "replace"))


def host_memory_mb() -> int:
    try:
        return os.sysconf("SC_PAGE_SIZE") * os.sysconf("SC_PHYS_PAGES") // (1 << 20)
    except (ValueError, OSError, AttributeError):
        return 4096


@dataclass
class Machine:
    memory_mb: int
    cpu: str
    net: str
    gpu: bool = False
    vram_mb: int = 64
    size: tuple[int, int] | None = None
    refresh: int = 60
    hw_cursor: bool = True
    filter: str = "sharp-smooth"
    integer_scale: bool = False
    tex_filter: int = 0
    anisotropy: int = 0
    notes: list[str] = field(default_factory=list)
    compatible: bool = False            # Translation: Most compatible

    def env(self) -> dict[str, str]:
        """Environment for macrt: display output (scaling), translation."""
        return {"ENCOREOS_SCALE_FILTER": self.filter,
                "ENCOREOS_INTEGER_SCALE": "1" if self.integer_scale else "0",
                "ENCOREOS_COMPATIBLE": "1" if self.compatible else "0"}

    def qemu_args(self) -> list[str]:
        args = ["-cpu", self.cpu, "-m", str(self.memory_mb)]
        if self.net == "nat":
            args += ["-netdev", "user,id=net0", "-device", "virtio-net-pci,netdev=net0"]
        if self.gpu:
            args += ["-vga", "none", "-device",
                     radeon_device(self.vram_mb, self.size, self.refresh, self.hw_cursor,
                                   self.tex_filter, self.anisotropy)]
            if self.size:
                args += ["-prom-env", f"encoreos-display={self.size[0]}x{self.size[1]}"]
        else:
            # the standard display with the chosen video memory (3440x1440
            # needs more than QEMU's default 16 MB); EncoreOS's qemu_vga.ndrv
            # offers the EDID mode
            dev = f"VGA,vgamem_mb={self.vram_mb},refresh_rate={self.refresh * 1000}"
            if self.size:
                dev += f",xres={self.size[0]},yres={self.size[1]}"
            args += ["-vga", "none", "-device", dev]
        return args


def machine_from(prefs: dict[str, str], host_mb: int | None = None) -> Machine:
    p = {**DEFAULTS, **prefs}
    notes: list[str] = []
    host_mb = host_memory_mb() if host_mb is None else host_mb
    try:
        mem = int(p["mac-memory-mb"])
    except ValueError:
        mem = int(DEFAULTS["mac-memory-mb"])
        notes.append(f"mac-memory-mb={p['mac-memory-mb']!r} not understood; using {mem}")
    mem = max(128, min(mem, 1536))
    if mem > host_mb // 2:
        limit = max(128, host_mb // 2)
        notes.append(f"memory limited to {limit} MB (half of this PC's {host_mb} MB)")
        mem = limit
    cpu = CPU_MODELS.get(p["mac-processor"], "g4")
    if p["mac-processor"] not in CPU_MODELS:
        notes.append(f"mac-processor={p['mac-processor']!r} not understood; using g4")
    net = p["net-mode"]
    if net not in ("nat", "bridged"):
        notes.append(f"net-mode={net!r} not understood; using nat")
        net = "nat"
    if net == "bridged":
        notes.append("bridged networking needs encored (not yet); using nat")
        net = "nat"
    compatible = p["mac-translation"] == "compatible"
    gpu = p["display-gpu"] == "1"
    if p["display-gpu"] not in ("0", "1"):
        notes.append(f"display-gpu={p['display-gpu']!r} not understood; using 0")
    try:
        vram = int(p["display-vram-mb"])
    except ValueError:
        vram = 0
    if vram not in VRAM_SIZES:
        notes.append(f"display-vram-mb={p['display-vram-mb']!r} not understood; using 64")
        vram = 64
    if gpu and vram < 32:
        notes.append("16 MB of video memory is too little for 3D on the Radeon (black frames); use 32 or more")
    size = None
    if p["display-size"] != "auto":
        size = parse_size(p["display-size"])
        if size is None:
            notes.append(f"display-size={p['display-size']!r} not understood; using the monitor's size")
        elif gpu and size[0] > RADEON_MAX_WIDTH:
            notes.append(f"{size[0]}x{size[1]} is wider than ATI's driver allows "
                         f"({RADEON_MAX_WIDTH}); using the monitor's size")
            size = None
        elif size[0] * size[1] * 4 > vram * 2 ** 20 // (2 if gpu else 1):
            notes.append(f"{size[0]}x{size[1]} needs more video memory than {vram} MB"
                         + (" leaves for 3D" if gpu else ""))
    try:
        refresh = int(p["display-refresh"])
    except ValueError:
        refresh = 0
    if not 50 <= refresh <= 240:
        notes.append(f"display-refresh={p['display-refresh']!r} not understood; using 60")
        refresh = 60
    cursor = p["display-hw-cursor"] != "0"
    filt = p["display-filter"]
    if filt not in FILTERS:
        notes.append(f"display-filter={filt!r} not understood; using sharp-smooth")
        filt = "sharp-smooth"
    integer = p["display-integer-scale"] == "1"
    texf = {"0": 0, "1": 1, "2": 2}.get(p["display-tex-filter"])
    if texf is None:
        notes.append(f"display-tex-filter={p['display-tex-filter']!r} not understood; using the game's")
        texf = 0
    aniso = {"0": 0, "2": 2, "4": 4, "8": 8, "16": 16}.get(p["display-anisotropy"])
    if aniso is None:
        notes.append(f"display-anisotropy={p['display-anisotropy']!r} not understood; using off")
        aniso = 0
    return Machine(mem, cpu, net, gpu, vram, size, refresh, cursor, filt, integer, texf, aniso, notes,
                   compatible)


def launch_args(disk: Path, qemu: str, macos_rom: str, ndrvloader: str,
                display_ndrv: str | None = None, prefs: dict[str, str] | None = None,
                extra: list[str] | None = None) -> tuple[list[str], Machine]:
    """The command that starts Mac OS from an installed EncoreOS disk on
    the ``paravirt`` machine with the EncoreOS firmware, honouring the
    machine settings saved by the EncoreOS control panel."""
    m = machine_from(read_prefs(disk) if prefs is None else prefs)
    machine = f"paravirt,usb-input=off,macos-rom={macos_rom},ndrvloader={ndrvloader}"
    if display_ndrv:
        machine += f",display-ndrv={display_ndrv}"
    args = [qemu, "-M", machine, *m.qemu_args(), "-g", "1024x768x32",
            # the startup disk before the input devices, as in the session
            "-drive", f"file={disk},format=raw,if=none,id=hd0",
            "-device", "virtio-blk-pci,drive=hd0",
            "-device", "virtio-tablet-pci", "-device", "virtio-keyboard-pci",
            "-rtc", "base=localtime", "-name", "encoreos,debug-threads=on"]
    return args + (extra or []), m
