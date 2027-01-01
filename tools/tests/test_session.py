"""The session script's order of devices: the startup disk's PCI slot
depends on it, and with it whether Mac OS finds the disk at once."""
import re
from pathlib import Path

SESSION = (Path(__file__).resolve().parents[2] / "os/buildroot/board/encoreos/"
           "rootfs-overlay/usr/libexec/encoreos/session")


def test_startup_disk_comes_third():
    """Network card (slot 0x0e), graphics card (0x0f), then the disks
    (from 0x10), before anything else with a driver."""
    text = SESSION.read_text()
    start = text.index('"$qemu" \\\n')
    command = text[start:text.index(">&2 &", start)]
    order = [command.index(x) for x in
             ("virtio-net-pci", "$gpu", '"$@"', "virtio-tablet-pci",
              "virtio-keyboard-pci", "$bridge", "$ihd", "$cards",
              "virtio-sound-pci")]
    assert order == sorted(order)
    assert "-device" not in command[:order[0] - len("-device ")]
    # one graphics card, and no other device slipped in with it
    for gpu in re.findall(r'gpu="(.*)"', text):
        assert gpu.startswith("-vga none -device ") and gpu.count("-device") == 1
