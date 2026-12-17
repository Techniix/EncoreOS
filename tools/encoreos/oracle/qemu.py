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


def qemu_args(boot_image: Path, results_image: Path, qmp_path: Path,
              memory_mb: int = 512) -> list[str]:
    return [
        QEMU, "-M", "mac99,via=pmu", "-cpu", "g4", "-m", str(memory_mb),
        "-g", "1024x768x32",
        "-drive", f"file={boot_image},format=raw,media=cdrom,readonly=on",
        "-boot", "d",
        "-drive", f"id=results,if=none,file={results_image},format=raw",
        "-device", "usb-storage,drive=results",
        "-display", "none",
        "-qmp", f"unix:{qmp_path},server,nowait",
    ]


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
        memory_mb: int = 512) -> RunResult:
    """Boot, wait until every file in ``expect`` exists on the Results volume
    (or ``timeout``), optionally save a screenshot, then stop QEMU."""
    if shutil.which(QEMU) is None:
        raise RuntimeError(f"{QEMU} is not installed (apt install qemu-system-ppc)")
    tmp = Path(tempfile.mkdtemp(prefix="encoreos-oracle-"))
    qmp_path = tmp / "qmp.sock"
    log_path = tmp / "qemu.log"
    result = RunResult()
    start = time.monotonic()
    with open(log_path, "w") as log:
        proc = subprocess.Popen(qemu_args(boot_image, results_image, qmp_path, memory_mb),
                                stdout=log, stderr=subprocess.STDOUT,
                                stdin=subprocess.DEVNULL)
    qmp = None
    try:
        qmp = QMP(qmp_path)
        while True:
            time.sleep(poll)
            if proc.poll() is not None:
                break
            result.found = _read_results(results_image, expect)
            if all(name in result.found for name in expect):
                # Give Mac OS a moment to finish flushing, then read again.
                time.sleep(poll)
                result.found = _read_results(results_image, expect) or result.found
                break
            if time.monotonic() - start > timeout:
                result.timed_out = True
                break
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
