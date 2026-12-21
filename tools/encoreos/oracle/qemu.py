# SPDX-License-Identifier: GPL-2.0-or-later
"""Run the oracle VM: boot an image under QEMU mac99, wait for a guest
program to leave a result on the Results volume, then stop the VM.

The guest writes results to a USB-attached HFS volume. While the VM runs
we poll that volume image with the EncoreOS reader. Mac OS may be halfway
through writing its catalog, so a failed read just means "not yet".
"""

from __future__ import annotations

import json
import os
import shutil
import socket
import subprocess
import tempfile
import time
from dataclasses import dataclass, field
from pathlib import Path

from ..disk import open_image

# ENCOREOS_QEMU selects another build, e.g. a patched macrt/QEMU tree.
QEMU = os.environ.get("ENCOREOS_QEMU", "qemu-system-ppc")
# Machine for the oracle VM. macrt's own machine is "paravirt" (M3); the
# oracle reference stays upstream mac99 with the PMU and USB input.
MACHINE = os.environ.get("ENCOREOS_MACHINE", "mac99,via=pmu")
# classicvirtio's Open Firmware loader with EncoreOS's virtio-input driver
# (guest/classicvirtio, CI artifact). When set, the VM gets a virtio tablet
# and Open Firmware installs the driver before booting Mac OS.
NDRVLOADER = os.environ.get("ENCOREOS_NDRVLOADER")
# Host folder shown in Mac OS as a volume named "Host Files" through
# classicvirtio's 9P driver (needs ENCOREOS_NDRVLOADER from the full
# driver build and a QEMU with VirtFS).
SHARE = os.environ.get("ENCOREOS_SHARE")
# EncoreOS's own firmware for the paravirt machine (guest/firmware) in
# place of OpenBIOS, with the user's "Mac OS ROM" file, which that
# firmware starts directly (it has no disk or file-system code of its own).
# Needs ENCOREOS_MACHINE=paravirt... and ENCOREOS_NDRVLOADER (the virtio
# drivers are taken from the loader image).
FIRMWARE = os.environ.get("ENCOREOS_FIRMWARE")
MACOS_ROM = os.environ.get("ENCOREOS_MACOS_ROM")
# Keys to hold while Mac OS starts (EncoreOS firmware and virtio keyboard
# driver), e.g. "shift" to start with extensions off.
STARTUP_KEYS = os.environ.get("ENCOREOS_STARTUP_KEYS")
# ENCOREOS_VIRTIO_KEYBOARD=1: the keyboard EncoreOS's session uses, a
# virtio keyboard with EncoreOS's driver (from ENCOREOS_NDRVLOADER) in
# place of the machine's USB keyboard (paravirt only), so typing probes
# (oracle run --type) check that path.
VIRTIO_KEYBOARD = os.environ.get("ENCOREOS_VIRTIO_KEYBOARD") == "1"


@dataclass
class RunResult:
    found: dict[str, bytes] = field(default_factory=dict)
    elapsed: float = 0.0
    timed_out: bool = False
    screenshot: Path | None = None
    qemu_log: str = ""


class QMP:
    """Minimal QEMU Machine Protocol client."""

    def __init__(self, path: Path, timeout: float = 30):
        deadline = time.monotonic() + timeout
        while True:
            try:
                self.sock = socket.socket(socket.AF_UNIX)
                self.sock.connect(str(path))
                break
            except OSError:
                if time.monotonic() > deadline:
                    raise
                time.sleep(0.2)
        self.file = self.sock.makefile("rw")
        self.file.readline()  # greeting
        self.command("qmp_capabilities")

    def command(self, name: str, **args) -> dict:
        msg = {"execute": name}
        if args:
            msg["arguments"] = args
        self.file.write(json.dumps(msg) + "\n")
        self.file.flush()
        while True:
            reply = json.loads(self.file.readline())
            if "return" in reply or "error" in reply:
                return reply

    def close(self) -> None:
        try:
            self.sock.close()
        except OSError:
            pass


def qemu_args(boot_image: Path, results_image: Path | None, qmp_path: Path,
              memory_mb: int = 512, incoming: Path | None = None) -> list[str]:
    """Command line for the oracle VM. Without ``results_image`` no USB disk
    is attached at start (snapshots hot-plug it later). ``incoming`` restores
    a saved VM state instead of booting."""
    machine = MACHINE
    if FIRMWARE:
        if not (MACOS_ROM and NDRVLOADER and MACHINE.startswith("paravirt")):
            raise RuntimeError("ENCOREOS_FIRMWARE needs ENCOREOS_MACOS_ROM, "
                               "ENCOREOS_NDRVLOADER and the paravirt machine")
        machine += f",macos-rom={MACOS_ROM},ndrvloader={NDRVLOADER}"
    if VIRTIO_KEYBOARD:
        if not (NDRVLOADER and MACHINE.startswith("paravirt")):
            raise RuntimeError("ENCOREOS_VIRTIO_KEYBOARD needs ENCOREOS_NDRVLOADER and the paravirt machine")
        machine += ",usb-input=off"
    args = [
        QEMU, "-M", machine, "-cpu", "g4", "-m", str(memory_mb),
        "-g", "1024x768x32",
        "-drive", f"file={boot_image},format=raw,media=cdrom,readonly=on",
        "-boot", "d",
        # QEMU's own VGA NDRV (qemu_vga.ndrv) makes Mac OS 9 start at
        # 640x480; the distro QEMU used as the reference doesn't ship it.
        # Off, Mac OS keeps the Open Firmware mode set by -g, as on the
        # reference. EncoreOS's own display driver replaces it in M5.
        "-prom-env", "vga-ndrv?=false",
    ]
    if results_image is not None:
        args += ["-drive", f"id=results,if=none,file={results_image},format=raw",
                 "-device", "usb-storage,drive=results"]
    if FIRMWARE:
        # Mac OS keeps local time in its clock chip (its Date & Time panel
        # holds the time zone); QEMU's default is UTC
        args += ["-bios", FIRMWARE, "-device", "virtio-tablet-pci",
                 "-rtc", "base=localtime"]
        if STARTUP_KEYS:
            args += ["-device", "virtio-keyboard-pci", "-fw_cfg",
                     f"name=opt/encoreos/startup-keys,string={STARTUP_KEYS}"]
    elif NDRVLOADER:
        args += ["-device", f"loader,addr=0x4000000,file={NDRVLOADER}",
                 "-prom-env", "boot-command=init-program go",
                 "-device", "virtio-tablet-pci"]
    if VIRTIO_KEYBOARD and not (FIRMWARE and STARTUP_KEYS):
        args += ["-device", "virtio-keyboard-pci"]
    if SHARE:
        args += ["-fsdev", f"local,id=hostfs,security_model=none,path={SHARE}",
                 "-device", "virtio-9p-pci,fsdev=hostfs,mount_tag=Host Files"]
    # Named threads ("CPU 0/TCG", ...) make per-thread profiles readable.
    args += ["-name", "encoreos,debug-threads=on"]
    args += ["-display", "none", "-qmp", f"unix:{qmp_path},server,nowait"]
    if incoming is not None:
        args += ["-incoming", f"file:{incoming}"]
    return args


def _wait_restored(qmp: "QMP", timeout: float = 60) -> None:
    """After -incoming: wait for the state to load, then resume the VM (it
    was saved stopped)."""
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        status = qmp.command("query-status")["return"]["status"]
        if status == "running":
            return
        if status in ("paused", "postmigrate"):
            mig = qmp.command("query-migrate")["return"].get("status")
            if mig in (None, "completed"):
                qmp.command("cont")
                continue
        time.sleep(0.1)
    raise RuntimeError("restoring the oracle snapshot timed out")


def _hotplug_results(qmp: "QMP", results_image: Path) -> None:
    reply = qmp.command("blockdev-add", driver="raw", **{
        "node-name": "results",
        "file": {"driver": "file", "filename": str(results_image)}})
    if "error" in reply:
        raise RuntimeError(f"blockdev-add: {reply['error']}")
    reply = qmp.command("device_add", driver="usb-storage", drive="results",
                        id="results-dev")
    if "error" in reply:
        raise RuntimeError(f"device_add: {reply['error']}")


def snapshot(boot_image: Path, state: Path, wait: float = 60,
             memory_mb: int = 512) -> float:
    """Boot ``boot_image`` (with the EncoreOS Launcher in Startup Items),
    let Mac OS settle for ``wait`` seconds, then save the stopped VM state to
    ``state``. Returns the seconds it took."""
    if shutil.which(QEMU) is None:
        raise RuntimeError(f"{QEMU} is not installed (apt install qemu-system-ppc)")
    tmp = Path(tempfile.mkdtemp(prefix="encoreos-snap-"))
    qmp_path = tmp / "qmp.sock"
    start = time.monotonic()
    proc = subprocess.Popen(qemu_args(boot_image, None, qmp_path, memory_mb),
                            stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT,
                            stdin=subprocess.DEVNULL)
    qmp = None
    try:
        qmp = QMP(qmp_path)
        time.sleep(wait)
        qmp.command("stop")
        reply = qmp.command("migrate", uri=f"file:{state}")
        if "error" in reply:
            raise RuntimeError(f"migrate: {reply['error']}")
        while True:
            mig = qmp.command("query-migrate")["return"]
            if mig.get("status") == "completed":
                break
            if mig.get("status") == "failed":
                raise RuntimeError(f"saving VM state failed: {mig.get('error-desc')}")
            time.sleep(0.2)
    finally:
        if qmp is not None and proc.poll() is None:
            try:
                qmp.command("quit")
            except OSError:
                pass
            qmp.close()
        try:
            proc.wait(timeout=20)
        except subprocess.TimeoutExpired:
            proc.kill()
        shutil.rmtree(tmp, ignore_errors=True)
    return time.monotonic() - start


# Typing into the guest over QMP (send-key), for probes that read the
# keyboard back (probe/keys). US layout, as on the reference disc.
_SHIFTED = {"!": "1", "@": "2", "#": "3", "$": "4", "%": "5", "^": "6", "&": "7",
            "*": "8", "(": "9", ")": "0", "_": "minus", "+": "equal", "{": "bracket_left",
            "}": "bracket_right", "|": "backslash", ":": "semicolon", '"': "apostrophe",
            "<": "comma", ">": "dot", "?": "slash", "~": "grave_accent"}
_PLAIN = {"-": "minus", "=": "equal", "[": "bracket_left", "]": "bracket_right",
          "\\": "backslash", ";": "semicolon", "'": "apostrophe", ",": "comma",
          ".": "dot", "/": "slash", "`": "grave_accent", " ": "spc", "\n": "ret",
          "\t": "tab"}


def key_chords(text: str) -> list[list[str]]:
    """QEMU qcodes for each key press that types ``text``: a list of chords
    (keys held together). ``{alt-x}``, ``{ctrl-x}`` and ``{cmd-x}`` press x
    with Option, Control or Command (qcodes alt, ctrl, meta_l); ``{ret}``
    is Return."""
    def one(c: str) -> list[str]:
        if c.isalpha() and c.isascii():
            return (["shift"] if c.isupper() else []) + [c.lower()]
        if c.isdigit():
            return [c]
        if c in _SHIFTED:
            return ["shift", _SHIFTED[c]]
        if c in _PLAIN:
            return [_PLAIN[c]]
        raise ValueError(f"no key for {c!r}")
    chords, i = [], 0
    while i < len(text):
        if text[i] == "{":
            end = text.index("}", i)
            token = text[i + 1:end]
            i = end + 1
            if token == "ret":
                chords.append(["ret"])
                continue
            mod, _, rest = token.partition("-")
            held = {"alt": "alt", "ctrl": "ctrl", "cmd": "meta_l"}[mod]
            chords.append([held] + one(rest))
            continue
        chords.append(one(text[i]))
        i += 1
    return chords


def _type(qmp: "QMP", text: str) -> None:
    for chord in key_chords(text):
        reply = qmp.command("send-key", keys=[{"type": "qcode", "data": k} for k in chord],
                            **{"hold-time": 60})
        if "error" in reply:
            raise RuntimeError(f"send-key: {reply['error']}")
        time.sleep(0.15)


def _read_results(results_image: Path, names: list[str]) -> dict[str, bytes]:
    found = {}
    try:
        with open_image(results_image) as image:
            vol = image.boot_volume
            if vol is None:
                return found
            for name in names:
                node = vol.lookup(name)
                if node is not None and not node.is_dir and node.data and node.data.size:
                    found[name] = vol.read_data(node)
    except Exception:  # noqa: BLE001 - catalog mid-update; try again later
        return {}
    return found


def run(boot_image: Path, results_image: Path, expect: list[str],
        timeout: float = 600, poll: float = 10, screenshot: Path | None = None,
        memory_mb: int = 512, state: Path | None = None,
        monitor=None, type_text: str | None = None,
        type_when: str = "probe-keys.ready") -> RunResult:
    """Boot (or, with ``state``, restore a booted snapshot and hot-plug the
    Results volume), wait until every file in ``expect`` exists on the
    Results volume (or ``timeout``), optionally save a screenshot, then stop
    QEMU. ``monitor`` (an ``oracle.profile.Monitor``) measures the window
    from the start of the guest run to the last result. ``type_text`` is
    typed over QMP (see key_chords) once ``type_when`` is on the Results
    volume, then Return."""
    if shutil.which(QEMU) is None:
        raise RuntimeError(f"{QEMU} is not installed (apt install qemu-system-ppc)")
    tmp = Path(tempfile.mkdtemp(prefix="encoreos-oracle-"))
    qmp_path = tmp / "qmp.sock"
    log_path = tmp / "qemu.log"
    result = RunResult()
    start = time.monotonic()
    with open(log_path, "w") as log:
        proc = subprocess.Popen(
            qemu_args(boot_image, None if state else results_image, qmp_path,
                      memory_mb, incoming=state),
            stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
    qmp = None
    try:
        qmp = QMP(qmp_path)
        if state is not None:
            _wait_restored(qmp)
            _hotplug_results(qmp, results_image)
        if monitor is not None:
            monitor.begin(proc.pid)
        while True:
            time.sleep(poll)
            if proc.poll() is not None:
                break
            if type_text is not None and _read_results(results_image, [type_when]):
                time.sleep(1)       # the probe's window has come to the front
                _type(qmp, type_text + "{ret}")
                type_text = None
            result.found = _read_results(results_image, expect)
            if all(name in result.found for name in expect):
                # Give Mac OS a moment to finish flushing, then read again.
                time.sleep(poll)
                result.found = _read_results(results_image, expect) or result.found
                break
            if time.monotonic() - start > timeout:
                result.timed_out = True
                break
        if monitor is not None and proc.poll() is None:
            monitor.end()
        if screenshot is not None and proc.poll() is None:
            ppm = tmp / "screen.ppm"
            qmp.command("screendump", filename=str(ppm))
            time.sleep(1)
            if ppm.exists():
                _ppm_to_png(ppm, screenshot)
                result.screenshot = screenshot
    finally:
        if qmp is not None and proc.poll() is None:
            try:
                qmp.command("quit")
            except OSError:
                pass
            qmp.close()
        try:
            proc.wait(timeout=20)
        except subprocess.TimeoutExpired:
            proc.kill()
        result.elapsed = time.monotonic() - start
        result.qemu_log = log_path.read_text(errors="replace")
        shutil.rmtree(tmp, ignore_errors=True)
    # A final read after QEMU has closed the image is the most reliable.
    final = _read_results(results_image, expect)
    if final:
        result.found.update(final)
    return result


def _ppm_to_png(ppm: Path, png: Path) -> None:
    try:
        from PIL import Image
    except ImportError:
        shutil.copyfile(ppm, png.with_suffix(".ppm"))
        return
    Image.open(ppm).save(png)


def collect(results_image: Path, dest: Path) -> list[Path]:
    """Copy every file at the root of the Results volume into ``dest``."""
    from ..pipeline.extract import linux_name

    dest.mkdir(parents=True, exist_ok=True)
    written = []
    with open_image(results_image) as image:
        vol = image.boot_volume
        if vol is None:
            return written
        for node in vol.children(vol.root.cnid):
            if node.is_dir or node.name in ("Desktop DB", "Desktop DF"):
                continue
            path = dest / linux_name(node.name)
            path.write_bytes(vol.read_data(node))
            written.append(path)
    return written


def idle(boot_image: Path, seconds: float, warmup: float, monitor,
         memory_mb: int = 512, state: Path | None = None) -> None:
    """Boot (or restore ``state``), wait ``warmup`` seconds, then measure
    ``seconds`` of an idle desktop with ``monitor``."""
    tmp = Path(tempfile.mkdtemp(prefix="encoreos-idle-"))
    qmp_path = tmp / "qmp.sock"
    proc = subprocess.Popen(
        qemu_args(boot_image, None, qmp_path, memory_mb, incoming=state),
        stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
    qmp = None
    try:
        qmp = QMP(qmp_path)
        if state is not None:
            _wait_restored(qmp)
        time.sleep(warmup)
        if proc.poll() is not None:
            raise RuntimeError("QEMU exited during warm-up")
        monitor.begin(proc.pid)
        time.sleep(seconds)
        monitor.end()
    finally:
        if qmp is not None and proc.poll() is None:
            try:
                qmp.command("quit")
            except OSError:
                pass
            qmp.close()
        try:
            proc.wait(timeout=20)
        except subprocess.TimeoutExpired:
            proc.kill()
        shutil.rmtree(tmp, ignore_errors=True)
