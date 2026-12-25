"""EncoreOS updates with automatic rollback (owner request, 2026-12-19).

An installed EncoreOS keeps its system on its own boot partition
(docs/design/installer.md): /encoreos/rootfs.squashfs and /boot/{vmlinuz,
initrd.gz,grub}. An update is staged beside it in /encoreos/next/ and
tried once:

1. ``install``: download the newest release's ``encoreos-update.tar``
   (tools/build: iso/build-proto.sh UPDATE_TAR), check it against the
   release's SHA256SUMS, unpack it into /encoreos/next/ and set
   ``encoreos_try=next`` in GRUB's environment block.
2. On the next start GRUB sees ``next``, changes it to ``tried`` (saved
   before booting) and starts the new system (``encoreos.system=next``,
   the initramfs takes /encoreos/next/rootfs.squashfs).
3. ``confirm`` (the session, once Mac OS has been running for a while):
   when this start is the new system, its files replace the old ones and
   the environment is cleared. If the new system never got that far, the
   start after it finds ``tried`` and GRUB starts the old system again;
   ``check`` then reports that the update was undone.

    python3 -m encoreos.update check      state TAB current TAB available TAB notes
    python3 -m encoreos.update install    (progress in /var/lib/encoreos/update.json)
    python3 -m encoreos.update confirm

The same environment block holds which system a BIOS PC starts (UEFI PCs
keep that in the firmware; host/encored/src/boot.rs). GRUB reads
``encoreos_once`` (one start, then cleared) or ``encoreos_default``; when
it is ``windows`` and Windows' boot manager is found, GRUB starts it
without showing anything, else EncoreOS (iso/grub.cfg):

    python3 -m encoreos.update bios-systems      id TAB name TAB kind TAB current TAB default, a line each
    python3 -m encoreos.update bios-default ID   encoreos or windows, from now on
    python3 -m encoreos.update bios-next ID      that system at the next start only

It also holds whether the PC starts with Intel's IOMMU on, for PCI cards
given to Mac OS (Real Hardware). Tried once like an update: a PC that does
not get to Mac OS with it starts without it again.

    python3 -m encoreos.update iommu on|off

ENCOREOS_BOOT_MEDIA (the boot partition, default /media/encoreos-boot),
ENCOREOS_UPDATE_REPO (default Techniix/EncoreOS) and ENCOREOS_UPDATE_API
change the places, for tests.
"""
from __future__ import annotations

import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import time
import urllib.request

BOOT = os.environ.get("ENCOREOS_BOOT_MEDIA", "/media/encoreos-boot")
REPO = os.environ.get("ENCOREOS_UPDATE_REPO", "Techniix/EncoreOS")
API = os.environ.get("ENCOREOS_UPDATE_API", "https://api.github.com")
STATE = os.environ.get("ENCOREOS_UPDATE_STATE", "/var/lib/encoreos/update.json")
RELEASE_FILE = os.environ.get("ENCOREOS_RELEASE_FILE", "/etc/encoreos-release")
AGENT = "EncoreOS updater (+https://github.com/Techniix/EncoreOS)"
BUNDLE = "encoreos-update.tar"


class UpdateError(Exception):
    pass


def current_version() -> str:
    try:
        with open(RELEASE_FILE) as f:
            return f.read().strip() or "development"
    except OSError:
        return "development"


def installed() -> bool:
    return os.path.exists(os.path.join(BOOT, "encoreos", "installed"))


def grubenv_path() -> str:
    return os.path.join(BOOT, "boot", "grub", "grubenv")


def read_env() -> dict:
    """GRUB's environment block: 1024 bytes of "name=value" lines."""
    try:
        with open(grubenv_path(), "rb") as f:
            text = f.read().decode("latin-1")
    except OSError:
        return {}
    out = {}
    for line in text.splitlines()[1:]:
        if "=" in line and not line.startswith("#"):
            k, v = line.split("=", 1)
            out[k] = v
    return out


def write_env(env: dict) -> None:
    body = "# GRUB Environment Block\n" + "".join(f"{k}={v}\n" for k, v in env.items())
    if len(body) > 1024:
        raise UpdateError("GRUB environment too large")
    data = (body + "#" * (1024 - len(body))).encode("latin-1")
    path = grubenv_path()
    with open(path + ".new", "wb") as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())
    os.replace(path + ".new", path)


def writable(fn):
    """Run fn with the boot partition mounted read-write (it is read-only
    while EncoreOS runs), and read-only again afterwards."""
    def wrapper(*a, **k):
        remount = os.path.ismount(BOOT)
        if remount:
            subprocess.run(["mount", "-o", "remount,rw", BOOT], check=True)
        try:
            return fn(*a, **k)
        finally:
            if remount:
                os.sync()
                subprocess.run(["mount", "-o", "remount,ro", BOOT], check=False)
    return wrapper


def say(state: str, pct: int = 0, message: str = "") -> None:
    os.makedirs(os.path.dirname(STATE), exist_ok=True)
    with open(STATE + ".part", "w") as f:
        json.dump({"state": state, "percent": pct, "message": message}, f)
    os.replace(STATE + ".part", STATE)


def get(url: str, timeout: int = 60) -> bytes:
    req = urllib.request.Request(url, headers={"User-Agent": AGENT, "Accept": "application/vnd.github+json"})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read()


def newest_release() -> dict | None:
    """The newest release (pre-releases included: EncoreOS ships previews)
    that carries an update bundle. GitHub does not list them by date
    (several of one day come in the order of their names), so the dates
    decide."""
    rels = json.loads(get(f"{API}/repos/{REPO}/releases?per_page=30"))
    rels = [r for r in rels if not r.get("draft")]
    for rel in sorted(rels, key=lambda r: r.get("published_at") or r.get("created_at") or "", reverse=True):
        assets = {a["name"]: a for a in rel.get("assets", [])}
        if BUNDLE in assets and "SHA256SUMS" in assets:
            return {"tag": rel["tag_name"], "image": image_of(rel), "name": rel.get("name") or rel["tag_name"],
                    "notes": (rel.get("body") or "").strip().splitlines()[0:1],
                    "bundle": assets[BUNDLE]["browser_download_url"], "size": assets[BUNDLE]["size"],
                    "sums": assets["SHA256SUMS"]["browser_download_url"]}
    return None


def image_of(rel: dict) -> str:
    """The commit the release's system image was built from. A release may be
    published by a later commit, which is the one in older tags; the notes
    name the image's ("Built from: system image abc1234 (run ...)")."""
    m = re.search(r"system image ([0-9a-f]{7})", rel.get("body") or "")
    return m.group(1) if m else commit_of(rel["tag_name"])


def commit_of(text: str) -> str:
    """The commit in "abc1234 2026-12-20" or "preview-20261220-abc1234"."""
    for part in text.replace("-", " ").split():
        if len(part) >= 7 and all(c in "0123456789abcdef" for c in part.lower()) and not part.isdigit():
            return part[:7].lower()
    return ""


def check() -> list[str]:
    """state: not-installed | up-to-date | available | undone | ready-to-restart."""
    cur = current_version()
    if not installed():
        return ["not-installed", cur, "", "Updates are for EncoreOS installed on this computer."]
    env = read_env()
    try:
        with open(STATE) as f:
            last = json.load(f)
    except (OSError, ValueError):
        last = {}
    if last.get("state") == "undone":
        return ["undone", cur, "", last.get("message", "")]
    if env.get("encoreos_try") == "next":
        return ["ready-to-restart", cur, "", "An update is ready. Restart the computer to use it."]
    rel = newest_release()
    if not rel:
        return ["up-to-date", cur, "", ""]
    if rel["image"] and rel["image"] == commit_of(cur):
        return ["up-to-date", cur, rel["tag"], ""]
    return ["available", cur, rel["tag"], (rel["notes"] or [""])[0][:300]]


def sha256(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def safe_members(tar: tarfile.TarFile):
    """Only boot/ and encoreos/ files and folders, no links or devices,
    nothing outside the bundle."""
    for m in tar.getmembers():
        name = os.path.normpath(m.name)
        if name.startswith(("/", "..")) or not (name.startswith("boot") or name.startswith("encoreos")):
            raise UpdateError(f"unexpected file in the update: {m.name}")
        if not (m.isfile() or m.isdir()):
            raise UpdateError(f"unexpected entry in the update: {m.name}")
        yield m


def check_room(size: int, work: str) -> None:
    """An update is unpacked beside the system that is running, on the boot
    partition, and downloaded to the data partition first: said before
    anything is fetched."""
    os.makedirs(work, exist_ok=True)
    nxt = os.path.join(BOOT, "encoreos", "next")        # an earlier one makes way
    old = sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(nxt) for f in fs)
    for path, have, what in ((BOOT, old, "EncoreOS's startup partition"), (work, 0, "this computer's disk")):
        st = os.statvfs(path)
        free = st.f_bavail * st.f_frsize + have
        if free < size + (16 << 20):
            raise UpdateError(f"there is not enough room on {what} for the update "
                              f"({size >> 20} MB are needed, {free >> 20} MB are free)")


def install(work: str = "/var/lib/encoreos/update") -> None:
    if not installed():
        raise UpdateError("updates are for EncoreOS installed on this computer")
    rel = newest_release()
    if not rel:
        raise UpdateError("there is no update")
    check_room(int(rel["size"] or 0), work)
    bundle = os.path.join(work, BUNDLE)
    say("downloading", 0, f"Downloading EncoreOS {rel['tag']}")
    req = urllib.request.Request(rel["bundle"], headers={"User-Agent": AGENT})
    got = 0
    with urllib.request.urlopen(req, timeout=120) as r, open(bundle + ".part", "wb") as out:
        total = int(r.headers.get("Content-Length") or rel["size"] or 0)
        last = 0.0
        for chunk in iter(lambda: r.read(1 << 20), b""):
            out.write(chunk)
            got += len(chunk)
            if time.time() - last > 1:
                say("downloading", int(80 * got / total) if total else 0, f"Downloading EncoreOS {rel['tag']}")
                last = time.time()
    os.replace(bundle + ".part", bundle)
    say("checking", 82, "Checking the download")
    sums = get(rel["sums"]).decode()
    want = next((ln.split()[0] for ln in sums.splitlines() if ln.split()[-1:] == [BUNDLE]), "")
    if not want or sha256(bundle) != want:
        os.unlink(bundle)
        raise UpdateError("the download is damaged (its checksum does not match)")
    stage(bundle, rel["tag"])
    os.unlink(bundle)
    say("ready", 100, "The update is ready. Restart the computer to use it.")


@writable
def stage(bundle: str, tag: str) -> None:
    say("installing", 85, "Preparing the update")
    nxt = os.path.join(BOOT, "encoreos", "next")
    shutil.rmtree(nxt, ignore_errors=True)
    tmp = nxt + ".part"
    shutil.rmtree(tmp, ignore_errors=True)
    os.makedirs(tmp)
    with tarfile.open(bundle) as t:
        t.extractall(tmp, members=list(safe_members(t)))
    for need in ("encoreos/rootfs.squashfs", "boot/vmlinuz", "boot/initrd.gz", "boot/grub/grub.cfg"):
        if not os.path.exists(os.path.join(tmp, need)):
            raise UpdateError(f"the update has no {need}")
    with open(os.path.join(tmp, "version"), "w") as f:
        f.write(tag + "\n")
    os.sync()
    os.replace(tmp, nxt)
    env = read_env()
    env["encoreos_try"] = "next"
    write_env(env)


@writable
def iommu_failed() -> str:
    """There when the PC did not start with the IOMMU (host/encored/src/realhw.rs)."""
    return os.path.join(os.path.dirname(STATE), "iommu-failed")


def set_iommu(want: str) -> None:
    if want not in ("on", "off"):
        raise UpdateError(f"not on or off: {want}")
    if not installed() or not os.path.exists(grubenv_path()):
        raise UpdateError("EncoreOS is not installed on this PC")
    if want == "off":
        _set_env("encoreos_iommu", "")
        return
    if os.path.exists(iommu_failed()):
        os.unlink(iommu_failed())
    if read_env().get("encoreos_iommu") != "on":
        _set_env("encoreos_iommu", "try")


def confirm(cmdline: str | None = None) -> str:
    """Called once Mac OS has been running: keep the new system."""
    env = read_env()
    if cmdline is None:
        with open("/proc/cmdline") as f:
            cmdline = f.read()
    if env.get("encoreos_iommu") == "tried":
        if "intel_iommu=on" in cmdline.split():
            env["encoreos_iommu"] = "on"
        else:
            env.pop("encoreos_iommu")
            with open(iommu_failed(), "w"):
                pass
        write_env(env)
    running_next = "encoreos.system=next" in cmdline
    nxt = os.path.join(BOOT, "encoreos", "next")
    if not running_next:
        if env.get("encoreos_try") == "tried":
            # the new system did not get here: forget it
            shutil.rmtree(nxt, ignore_errors=True)
            env.pop("encoreos_try", None)
            write_env(env)
            say("undone", 0, "The last update did not start correctly, so EncoreOS went back to the "
                "version before it.")
            return "undone"
        return "nothing"
    # the new system started properly: its files become the system
    moves = [("encoreos/rootfs.squashfs", "encoreos/rootfs.squashfs"), ("boot/vmlinuz", "boot/vmlinuz"),
             ("boot/initrd.gz", "boot/initrd.gz"), ("boot/grub/grub.cfg", "boot/grub/grub.cfg")]
    for src, dst in moves:
        os.replace(os.path.join(nxt, src), os.path.join(BOOT, dst))
    theme = os.path.join(nxt, "boot", "grub", "theme")
    if os.path.isdir(theme):
        shutil.rmtree(os.path.join(BOOT, "boot", "grub", "theme"), ignore_errors=True)
        shutil.move(theme, os.path.join(BOOT, "boot", "grub", "theme"))
    shutil.rmtree(nxt, ignore_errors=True)
    env.pop("encoreos_try", None)
    write_env(env)
    os.sync()
    say("kept", 100, "EncoreOS was updated.")
    return "kept"


BIOS_SYSTEMS = ("encoreos", "windows")


def windows_present() -> bool:
    """A Windows installation on a BIOS PC: an NTFS partition (bootmgr
    lives on one; GRUB looks for it itself before starting it)."""
    try:
        out = subprocess.run(["lsblk", "-rno", "FSTYPE"], capture_output=True, text=True, check=False).stdout
    except OSError:
        return False
    return any(line.strip() == "ntfs" for line in out.splitlines())


def bios_systems() -> list[tuple[str, str, str, bool, bool]]:
    """The systems GRUB can start on its own on this BIOS PC (installed
    EncoreOS only: the environment block lives on its boot partition)."""
    if not installed() or not os.path.exists(grubenv_path()):
        return []
    default = read_env().get("encoreos_default", "encoreos")
    if default not in BIOS_SYSTEMS:
        default = "encoreos"
    out = [("encoreos", "EncoreOS", "encoreos", True, default == "encoreos")]
    if windows_present():
        out.append(("windows", "Windows", "windows", False, default == "windows"))
    return out


@writable
def _set_env(key: str, value: str) -> None:
    env = read_env()
    if value:
        env[key] = value
    else:
        env.pop(key, None)
    write_env(env)


def set_bios(key: str, target: str) -> None:
    if target not in [s[0] for s in bios_systems()]:
        raise UpdateError(f"no such system: {target}")
    # EncoreOS as the default is the same as no default
    _set_env(key, "" if (key == "encoreos_default" and target == "encoreos") else target)


def main(argv=None) -> int:
    argv = sys.argv[1:] if argv is None else argv
    try:
        if argv == ["check"]:
            print("\t".join(check()))
        elif argv == ["install"]:
            try:
                install()
            except (UpdateError, OSError) as e:
                say("failed", 0, f"The update could not be installed: {e}")
                raise
        elif argv == ["confirm"]:
            # a start from the stick or a disc has no update to confirm, and
            # its boot medium cannot be written
            print(confirm() if installed() else "not-installed")
        elif len(argv) == 2 and argv[0] == "iommu":
            set_iommu(argv[1])
        elif argv == ["bios-systems"]:
            for sid, name, kind, cur, dflt in bios_systems():
                print(f"{sid}\t{name}\t{kind}\t{int(cur)}\t{int(dflt)}")
        elif len(argv) == 2 and argv[0] in ("bios-default", "bios-next"):
            set_bios("encoreos_default" if argv[0] == "bios-default" else "encoreos_once", argv[1])
        else:
            print(__doc__)
            return 2
    except UpdateError as e:
        print(f"update: {e}", file=sys.stderr)
        return 1
    except OSError as e:
        print(f"update: {e}", file=sys.stderr)
        return 3
    return 0


if __name__ == "__main__":
    sys.exit(main())
