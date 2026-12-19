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
  PC's GPU. 32 MB of video memory: the ATI driver keeps its back buffer
  near the top of a 32 MB card, and with 16 MB every 3D frame was drawn
  off the end of video memory (black screen, Quake III, 2026-12-18).
- ``mac-translation`` and ``mac-mp-all-cores`` are recorded for macrt's
  translation options and Multiprocessing Services work (not applied yet).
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
}

# the emulated Radeon, as ClassicMac/RetroBoot run it (no option ROM: the
# EncoreOS firmware sets the card up; hardware cursor for the ATI driver)
RADEON = "ati-vga,id=gpu,model=r100,vgamem_mb=32,romfile=,guest_hwcursor=on"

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
    notes: list[str] = field(default_factory=list)

    def qemu_args(self) -> list[str]:
        args = ["-cpu", self.cpu, "-m", str(self.memory_mb)]
        if self.net == "nat":
            args += ["-netdev", "user,id=net0", "-device", "virtio-net-pci,netdev=net0"]
        if self.gpu:
            args += ["-vga", "none", "-device", RADEON]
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
    if p["mac-translation"] != "fast":
        notes.append("mac-translation is recorded; macrt's translation options are not applied yet")
    gpu = p["display-gpu"] == "1"
    if p["display-gpu"] not in ("0", "1"):
        notes.append(f"display-gpu={p['display-gpu']!r} not understood; using 0")
    return Machine(mem, cpu, net, gpu, notes)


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
            "-device", "virtio-tablet-pci", "-device", "virtio-keyboard-pci",
            "-drive", f"file={disk},format=raw,if=none,id=hd0",
            "-device", "virtio-blk-pci,drive=hd0",
            "-rtc", "base=localtime", "-name", "encoreos,debug-threads=on"]
    return args + (extra or []), m
