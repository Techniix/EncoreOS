"""``encoreos oracle install``: install Mac OS 9 from the user's own disc
onto a new virtio disk image, by running Apple's installer in the oracle VM.

Why Apple's installer: the System Folder on an install CD refuses to run
from anything but the original disc, so a bootable hard-disk System has to
be made by the installer itself.

How: QEMU ``mac99`` boots the CD (IDE) with the EncoreOS driver loader,
so Mac OS sees a blank HFS virtio disk ("Macintosh HD") through our block
driver. The installer is then driven like a person would: Tesseract reads
the screen, QMP clicks and types. Buttons are found from nearby text on
the same window, because OCR reads body text reliably but not the bold
button labels. Every step waits for its screen, with a time limit.

The licence: the installer asks the user to agree to Apple's licence for
the software on their disc. ``agree_license`` must be passed explicitly
(``--agree-license``); without it the run stops at the licence screen.
With ``agree_license="user"`` (the EncoreOS first start, where the person
is watching) Apple's own Agree/Disagree dialog stays on screen and the
run waits, without a time limit, until they click Agree themselves.

Tested with the Mac OS 9.2.2 eMac Install CD (English). Other discs and
languages may need different phrases; the steps are listed in ``STEPS``
order below and fail with the text on screen when something differs.
"""

from __future__ import annotations

import shutil
import subprocess
import tempfile
import time
from pathlib import Path

from . import qemu
from .boot import layout_of
from .qemu import QMP
from .screen import Screen, find

# Offsets from an anchor phrase to a button on the same window, in screen
# pixels, measured on 9.2.2's installer at 1024x768.
# Anchors are the phrase's left edge and middle (screen.find).
AGREE_FROM_PROMPT = (256, 50)          # "Click Agree to continue" -> Agree
OPTIONS_FROM_START_TEXT = (148, 200)   # "Click Start to install" -> Options...
DRIVERS_CHECKBOX_FROM_LABEL = (-10, -1)  # "Update Apple Hard Disk Drivers" -> its checkbox

RETRIES = 3   # the installer can fail to read a file from the CD; Start again


def make_blank_hfs(path: Path, size_mb: int, name: str = "Macintosh HD") -> None:
    if shutil.which("hformat") is None:
        raise RuntimeError("hformat (hfsutils) is needed to create the blank disk")
    path.unlink(missing_ok=True)
    with open(path, "wb") as f:
        f.truncate(size_mb * 1024 * 1024)
    subprocess.run(["hformat", "-l", name, str(path)], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


# Aliases the installer puts in Startup Items to run Apple's first-run
# assistants. EncoreOS has its own setup (docs/design/boot-experience.md),
# so they are removed; the assistants themselves stay on the disk.
FIRST_RUN_ALIASES = ("Mac OS Setup Assistant", "AirPort Setup Assistant")


def remove_first_run_aliases(image: Path) -> list[str]:
    """Delete the assistants' aliases from Startup Items (hfsutils)."""
    removed = []
    subprocess.run(["hmount", str(image)], check=True, stdout=subprocess.DEVNULL)
    try:
        listing = subprocess.run(["hls", "-1", ":System Folder:Startup Items"],
                                 capture_output=True, text=True, check=False).stdout.splitlines()
        for name in FIRST_RUN_ALIASES:
            if name in listing:
                subprocess.run(["hdel", f":System Folder:Startup Items:{name}"], check=True)
                removed.append(name)
    finally:
        subprocess.run(["humount"], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return removed


def qemu_args(disc: Path, target: Path, loader: Path, qmp_path: Path) -> list[str]:
    return [
        qemu.QEMU, "-M", "mac99,via=pmu", "-cpu", "g4", "-m", "512",
        "-g", "1024x768x32", "-boot", "d",
        "-prom-env", "vga-ndrv?=false",
        "-prom-env", "boot-command=init-program go",
        "-device", f"loader,addr=0x4000000,file={loader}",
        "-drive", f"file={disc},format=raw,media=cdrom,readonly=on",
        "-device", "virtio-tablet-pci", "-device", "virtio-keyboard-pci",
        "-drive", f"file={target},format=raw,if=none,id=hd0",
        "-device", "virtio-blk-pci,drive=hd0",
        "-display", "none", "-qmp", f"unix:{qmp_path},server,nowait",
    ]


def _log(msg: str) -> None:
    print(f"install: {msg}", flush=True)


def run_installer(scr: Screen, agree_license: bool | str) -> None:
    _, pos = scr.wait_for("Mac OS Install", timeout=300)
    _log("desktop up, opening Mac OS Install")
    scr.click(pos[0] + 20, pos[1], count=2)

    scr.wait_for("Welcome to the Mac OS", timeout=120)
    scr.key("ret")                                     # Continue
    scr.wait_for("Select Destination", timeout=60)
    words = scr.words()
    if find("Destination Disk: Macintosh HD", words) is None:
        raise RuntimeError("the installer did not pick the virtio disk 'Macintosh HD'")
    scr.key("ret")                                     # Select
    scr.wait_for("Important Information", timeout=60)
    scr.key("ret")                                     # Continue
    scr.wait_for("License Agreement", timeout=60)
    if not agree_license:
        raise RuntimeError("stopped at Apple's licence: pass --agree-license to accept it")
    scr.key("ret")                                     # Continue -> Agree dialog
    _, pos = scr.wait_for("Click Agree to continue", timeout=60)
    _log(f"anchor 'Click Agree to continue' at {pos}")
    if agree_license == "user":
        # the person reads Apple's licence and clicks Agree (or Disagree,
        # and Continue again later) themselves
        _log("waiting for the user to agree to Apple's licence")
        _, pos = scr.wait_for("Click Start to install", timeout=10 ** 9, every=2)
    else:
        _log("agreeing to the licence (--agree-license)")
        scr.click(pos[0] + AGREE_FROM_PROMPT[0], pos[1] + AGREE_FROM_PROMPT[1])
        _, pos = scr.wait_for("Click Start to install", timeout=60)
    _log(f"anchor 'Click Start to install' at {pos}")
    scr.click(pos[0] + OPTIONS_FROM_START_TEXT[0], pos[1] + OPTIONS_FROM_START_TEXT[1])
    _, pos = scr.wait_for("Update Apple Hard Disk Drivers", timeout=30)
    _log(f"anchor 'Update Apple Hard Disk Drivers' at {pos}")
    # Leave the virtio disk's partitioning alone: Apple's driver updater
    # only knows Apple-formatted ATA/SCSI disks.
    _log("options: not updating Apple hard disk drivers")
    scr.click(pos[0] + DRIVERS_CHECKBOX_FROM_LABEL[0], pos[1] + DRIVERS_CHECKBOX_FROM_LABEL[1])
    scr.key("ret")                                     # OK

    for attempt in range(1, RETRIES + 1):
        _log(f"starting the installation (attempt {attempt})")
        scr.key("ret")                                 # Start
        phrase, _ = scr.wait_for("installation process has finished",
                                 "Problems were encountered", timeout=1200, every=10)
        if phrase.startswith("installation"):
            break
        _log("the installer could not read a file from the disc; trying again")
        scr.key("ret")                                 # OK
        time.sleep(2)
    else:
        raise RuntimeError(f"installation failed {RETRIES} times reading the disc")

    _log("finished; quitting the installer and shutting down")
    scr.key("ret")                                     # Quit
    time.sleep(5)
    _, pos = scr.wait_for("Special", timeout=60)
    scr.click(pos[0] + 10, pos[1])
    _, pos = scr.wait_for("Shut Down", timeout=30)
    scr.click(pos[0] + 10, pos[1])


def check_disc(disc: Path) -> None:
    """Say at once what would otherwise be five minutes at "Trying cd:"."""
    layout = layout_of(disc)
    if layout.hfs_start is None:
        raise RuntimeError(f"{disc} has no Mac OS volume")
    if not layout.has_drivers:
        raise RuntimeError(
            f"{disc} has no driver partitions, so mac99's firmware cannot start from it. "
            "Make a bootable image of it first: encoreos oracle mkboot DISC OUT --drivers-from OTHER_DISC")


def install(disc: Path, out: Path, loader: Path, size_mb: int = 2048,
            agree_license: bool = False, keep_setup_assistant: bool = False) -> None:
    """Install Mac OS from ``disc`` onto a new HFS image ``out``."""
    check_disc(disc)
    tmp = Path(tempfile.mkdtemp(prefix="encoreos-install-"))
    target = tmp / "target.hfs"
    qmp_path = tmp / "qmp.sock"
    make_blank_hfs(target, size_mb)
    proc = subprocess.Popen(qemu_args(disc, target, loader, qmp_path),
                            stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT,
                            stdin=subprocess.DEVNULL)
    qmp = scr = None
    try:
        qmp = QMP(qmp_path)
        scr = Screen(qmp)
        run_installer(scr, agree_license)
        try:
            proc.wait(timeout=120)      # Shut Down powers the VM off
        except subprocess.TimeoutExpired:
            raise RuntimeError("Mac OS did not power off after Shut Down")
        if not keep_setup_assistant:
            removed = remove_first_run_aliases(target)
            if removed:
                _log("removed from Startup Items: " + ", ".join(removed))
        shutil.move(str(target), out)
        _log(f"done: {out}")
    finally:
        if scr is not None:
            scr.close()
        if proc.poll() is None:
            if qmp is not None:
                try:
                    qmp.command("quit")
                except OSError:
                    pass
            try:
                proc.wait(timeout=20)
            except subprocess.TimeoutExpired:
                proc.kill()
        if qmp is not None:
            qmp.close()
        shutil.rmtree(tmp, ignore_errors=True)


def first_start(qmp_path: Path) -> int:
    """The EncoreOS session's first start (os/buildroot session): macrt is
    showing the user's disc with a blank Macintosh HD; drive Apple's
    installer, let the person agree to Apple's licence themselves, and
    shut down when it is done (the session then adopts the disk).

        python3 -m encoreos.oracle.install QMP_SOCKET
    """
    qmp = scr = None
    try:
        for _ in range(600):                 # macrt may still be starting
            if qmp_path.exists():
                try:
                    qmp = QMP(qmp_path)
                    break
                except OSError:
                    pass
            time.sleep(0.5)
        if qmp is None:
            _log(f"no QMP socket at {qmp_path}")
            return 1
        scr = Screen(qmp)
        run_installer(scr, "user")
        return 0
    except (RuntimeError, TimeoutError) as e:
        # the person can still finish by hand: the installer is on screen
        _log(f"stopped driving the installer: {e}")
        return 1
    finally:
        if scr is not None:
            scr.close()
        if qmp is not None:
            qmp.close()


if __name__ == "__main__":
    import sys
    sys.exit(first_start(Path(sys.argv[1])))
