"""The session script's order of devices: the startup disk's PCI slot
depends on it, and with it whether Mac OS finds the disk at once."""
import re
import subprocess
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


def functions(*names):
    """The named functions of the session, as it has them."""
    text = SESSION.read_text()
    return "".join(re.search(rf"^{n}\(\) \{{\n.*?^\}}\n", text, re.M | re.S).group(0) for n in names)


def start(tmp_path, answer, works):
    """One start with the settings in settings.conf; whether it asked."""
    script = f"""data={tmp_path}
log() {{ :; }}
stop_splash() {{ :; }}
alert() {{ echo asked; return {answer}; }}
{functions("machine_settings", "settings_to_try", "settings_worked")}
settings_to_try
{"settings_worked" if works else ":"}
"""
    out = subprocess.run(["sh", "-c", script], capture_output=True, text=True, check=True)
    assert not out.stderr
    return "asked" in out.stdout


def test_settings_mac_os_does_not_start_with(tmp_path):
    conf = tmp_path / "settings.conf"
    old = "# EncoreOS\nclassic-a=1\ndisplay-gpu=1\nmac-processor=g4\n"
    conf.write_text(old)
    assert not start(tmp_path, 0, works=True)          # the first start
    assert not start(tmp_path, 0, works=True)
    conf.write_text(old.replace("g4", "g3").replace("a=1", "a=2"))
    assert not start(tmp_path, 0, works=False)         # a grey screen; PC switched off
    assert start(tmp_path, 3, works=False)             # asked: try again
    assert "mac-processor=g3" in conf.read_text()
    assert start(tmp_path, 0, works=True)              # asked: the earlier ones
    assert sorted(conf.read_text().split("\n")) == sorted(old.replace("a=1", "a=2").split("\n"))
    assert not start(tmp_path, 0, works=False)         # those again: nothing to ask,
    assert not start(tmp_path, 0, works=False)         # whatever else is wrong


def test_changed_settings_that_work_are_the_good_ones(tmp_path):
    conf = tmp_path / "settings.conf"
    conf.write_text("mac-memory-mb=512\n")
    start(tmp_path, 0, works=True)
    conf.write_text("mac-memory-mb=1024\n")
    assert not start(tmp_path, 0, works=True)
    assert (tmp_path / "settings.good").read_text() == "mac-memory-mb=1024\n"
    assert not (tmp_path / "settings.trying").exists()
    # no settings saved at all, as on a new installation
    conf.unlink()
    assert not start(tmp_path, 0, works=True)


def test_nothing_beside_macrt_holds_the_session_up():
    """$(run_macrt ...) ends when nobody holds its output any more: until
    2027-01-02 the two minutes before an update is confirmed did, and
    Restart or Shut Down sooner than that waited for them."""
    body = functions("run_macrt")
    for end in re.findall(r"^.*[^&]&$", body, re.M):
        assert end.rstrip().endswith(">&2 &"), end
