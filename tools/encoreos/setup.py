"""EncoreOS Setup's disk work: reading disks, planning, installing.

docs/design/installer.md has the rules. The short version: existing
partitions are never changed; disks that may hold an operating system are
never erased; free-space installs only on GPT disks on UEFI PCs; EncoreOS
brings its own EFI system partition; the person confirms a plan, the disk
is read again before writing and must match it, and afterwards every
existing partition entry is compared with the saved copy (restored on any
difference).

Commands (run as root in the live system; JSON on stdout):

    python3 -m encoreos.setup probe
    python3 -m encoreos.setup plan DISK MODE [--mac-gb N] > plan.json
    python3 -m encoreos.setup apply plan.json     (progress lines)

MODE is free, erase or replace. `apply` prints "progress PCT TEXT" lines
and finally "done DATA-PARTITION" or "failed TEXT".

Keeping a live system on the EncoreOS stick itself (docs/design/
live-session.md):

    python3 -m encoreos.setup live-space    (bytes free at the stick's end)
    python3 -m encoreos.setup live-data     ("done PARTITION" or "failed TEXT")
    python3 -m encoreos.setup live-format   (formats the partition the Media
                                             Creator left for it: "done PARTITION")
    python3 -m encoreos.setup carry LIVE-DIR DATA-PARTITION
                                            (after apply, with Mac OS stopped: the
                                             live system's Mac OS disk, ROM file and
                                             settings onto the new partition, the disk
                                             grown to the size chosen; "progress" lines,
                                             then "carried 1" or "carried 0")

`live-data` only ever adds one ENCOREOS-DATA partition in the empty space
after the last partition of the disk EncoreOS started from, never touches
an existing entry, and restores the saved table on any failure.

Everything that touches a disk goes through `run()`, so the tests replace
it and use disk image files; nothing here is ever tried on a real disk by
the test suite.
"""
from __future__ import annotations

import hashlib
import re
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time

GIB = 1024 ** 3
MIB = 1024 ** 2
MIN_FREE = 16 * GIB          # boot partition + EncoreOS data + a Mac OS disk
# kernel, initramfs and two system images: an update is stored beside the
# running system (update.py). One is 640 MB (2026-12) and will grow.
ESP_SIZE = 4 * GIB
BIOS_BOOT = 1 * MIB
ALIGN = 1 * MIB

# GPT partition type GUIDs (lower case, as sfdisk prints them)
T_ESP = "c12a7328-f81f-11d2-ba4b-00a0c93ec93b"
T_BIOS = "21686148-6449-6e6f-744e-656564454649"
T_LINUX = "0fc63daf-8483-4772-8e79-3d69d8477de4"
T_MSR = "e3c9e316-0b5c-4db8-817d-f92df00215ae"
T_WINRE = "de94bba4-06d1-4d40-a16a-bfd50179d6ac"
T_APFS = "7c3457ef-0000-11aa-aa11-00306543ecac"
T_HFSP = "48465300-0000-11aa-aa11-00306543ecac"
T_LVM = "e6d6d379-f507-44c2-a23c-238f2a3df928"
T_RAID = "a19d880f-05fc-4d3b-a006-743f0f84911e"
T_SWAP = "0657fd6d-a4ab-43c4-84e5-0933c84b4f4f"
T_LUKS = "ca7d7ccb-63ed-4c53-861c-1742536059cc"
T_STORAGE_SPACES = "e75caf8f-f680-4cee-afa3-b001e56efc2d"
T_LDM_META = "5808c8aa-7e8f-42e0-85d2-e1e90434cfb3"
T_LDM_DATA = "af9b60a0-1431-4f62-bc68-3311714a69ad"

# kinds that make a disk "may hold a system": never erased by Setup
SYSTEM_KINDS = {"windows", "windows-boot", "windows-recovery", "bitlocker", "linux",
                "luks", "lvm", "raid", "swap", "macos", "unknown", "encoreos-boot",
                "encoreos-data", "storage-spaces", "dynamic-disk", "zfs",
                # every GPT Windows disk has Microsoft's reserved partition,
                # and an EFI system partition means some system starts from
                # this disk: both block erasing even when the contents
                # could not be looked at
                "windows-reserved", "esp", "unreadable", "linux-boot", "disk-signature",
                "bios-boot"}


class SetupError(Exception):
    """A step failed. `stage` says what the disk looks like afterwards:
    "nothing" (nothing written), "restored" (EncoreOS's partitions were
    taken away again, the table is as before), "partial" (the disk was
    changed; Replace on the same disk finishes the job)."""

    def __init__(self, msg, stage="nothing"):
        super().__init__(msg)
        self.stage = stage


def run(args, check=True, input=None):
    """Run a command; the tests replace this."""
    p = subprocess.run(args, input=input, capture_output=True, text=True)
    if check and p.returncode != 0:
        raise SetupError(f"{args[0]} failed: {(p.stderr or p.stdout).strip()[:300]}")
    return p.stdout


# --- reading disks ------------------------------------------------------------

def uefi() -> bool:
    return os.path.isdir(os.environ.get("ENCOREOS_SETUP_EFI", "/sys/firmware/efi"))


def boot_media_disk() -> str:
    """The disk EncoreOS is running from (never a destination)."""
    media = os.environ.get("ENCOREOS_BOOT_MEDIA", "/media/encoreos-boot")
    src = ""
    for line in run(["findmnt", "-n", "-o", "SOURCE", "--target", media], check=False).splitlines():
        src = line.strip()
    if not src.startswith("/dev/"):
        return ""
    parent = run(["lsblk", "-n", "-d", "-o", "PKNAME", src], check=False).strip()
    return "/dev/" + parent if parent else src


def table(dev: str) -> dict:
    """The partition table (sfdisk JSON), or an empty one."""
    if not os.path.exists(dev):
        return {}
    out = run(["sfdisk", "-J", dev], check=False)
    try:
        return json.loads(out)["partitiontable"]
    except (ValueError, KeyError):
        return {}


def fingerprint(dev: str, size: int, serial: str) -> str:
    """What must not change between the plan and writing: the disk's size,
    serial and the bytes of both partition table areas."""
    h = hashlib.sha256(f"{size}:{serial}".encode())
    if not os.path.exists(dev):
        return h.hexdigest()
    with open(dev, "rb") as f:
        h.update(f.read(34 * 4096))
        if size > 34 * 4096 * 2:
            f.seek(size - 34 * 4096)
            h.update(f.read(34 * 4096))
    return h.hexdigest()


def look_inside(path: str, fstype: str) -> str:
    """What a file system holds, by mounting it read-only: 'windows',
    'windows-boot' (Microsoft's EFI boot manager), 'linux', 'macos',
    'encoreos-boot', 'esp' (another EFI partition), or ''. The tests
    replace this."""
    if fstype not in ("ntfs", "vfat", "ext4", "ext3", "ext2", "btrfs", "xfs", "hfsplus"):
        return ""
    mnt = tempfile.mkdtemp(prefix="encoreos-setup-")
    # Never write while looking: the block device itself is set read-only
    # first (journals and logs are otherwise replayed even by "ro" mounts,
    # which corrupts a hibernated system), and the file systems are told
    # not to replay as well
    opts = {"ext4": "ro,noload", "ext3": "ro,noload", "ext2": "ro", "btrfs": "ro,nologreplay",
            "xfs": "ro,norecovery", "ntfs": "ro", "vfat": "ro", "hfsplus": "ro"}[fstype]
    kind = "ntfs3" if fstype == "ntfs" else fstype
    was_ro = subprocess.run(["blockdev", "--getro", path], capture_output=True, text=True).stdout.strip() == "1"
    try:
        if not was_ro and subprocess.run(["blockdev", "--setro", path], capture_output=True).returncode:
            return "unreadable"
        if subprocess.run(["mount", "-t", kind, "-o", opts, path, mnt],
                          capture_output=True).returncode != 0:
            return "unreadable"
        try:
            return classify_tree(mnt, fstype)
        finally:
            subprocess.run(["umount", mnt], capture_output=True)
    finally:
        if not was_ro:
            subprocess.run(["blockdev", "--setrw", path], capture_output=True)
        try:
            os.rmdir(mnt)
        except OSError:
            pass


def _lexists_ci(root: str, *parts: str) -> bool:
    """As _exists_ci, but the last part may be a link (NixOS's os-release
    points outside the file system; following it would find ours)."""
    if not _exists_ci(root, *parts[:-1]):
        return False
    cur = root
    for part in parts[:-1]:
        names = {n.lower(): n for n in os.listdir(cur)}
        cur = os.path.join(cur, names[part.lower()])
    try:
        return parts[-1].lower() in {n.lower() for n in os.listdir(cur)}
    except OSError:
        return False


def _exists_ci(root: str, *parts: str) -> bool:
    """A path exists, ignoring case (FAT and NTFS names)."""
    cur = root
    for part in parts:
        try:
            names = {n.lower(): n for n in os.listdir(cur)}
        except OSError:
            return False
        if part.lower() not in names:
            return False
        cur = os.path.join(cur, names[part.lower()])
    return True


def classify_tree(mnt: str, fstype: str) -> str:
    # Windows first: nothing of Windows' is ever taken for EncoreOS's
    if _exists_ci(mnt, "EFI", "Microsoft") or _exists_ci(mnt, "bootmgr") or \
            _exists_ci(mnt, "Boot", "BCD"):
        return "windows-boot"         # an EFI partition or "System Reserved"
    if fstype == "vfat" and _exists_ci(mnt, "encoreos", "rootfs.squashfs"):
        return "encoreos-boot"
    if fstype == "vfat":
        return "esp" if _exists_ci(mnt, "EFI") else ""
    if fstype == "ntfs":
        return "windows" if _exists_ci(mnt, "Windows", "System32") else ""
    if fstype == "hfsplus":
        return "macos" if _exists_ci(mnt, "System", "Library", "CoreServices") else ""
    for sub in ("", "@", "root", "@rootfs"):
        base = os.path.join(mnt, sub) if sub else mnt
        if _lexists_ci(base, "etc", "os-release") or _lexists_ci(base, "usr", "lib", "os-release"):
            return "linux"
    # a Linux /boot partition
    if _exists_ci(mnt, "grub") or _exists_ci(mnt, "grub2") or _exists_ci(mnt, "loader", "entries") or \
            any(n.lower().startswith("vmlinuz") for n in _listdir(mnt)):
        return "linux-boot"
    return ""


def _listdir(path: str) -> list:
    try:
        return os.listdir(path)
    except OSError:
        return []


def fill_from_blkid(p: dict) -> None:
    """lsblk takes file system and partition types from udev's database;
    when that is missing (early boot, no udev), ask blkid's low-level
    probe, which reads the disk itself."""
    if (p.get("fstype") and p.get("parttype")) or not os.path.exists(p.get("path", "")):
        return
    out = run(["blkid", "-p", "-o", "export", p["path"]], check=False)
    kv = {}
    for line in out.splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            # export format escapes spaces and other characters with "\"
            kv[k] = re.sub(r"\\(.)", r"\1", v)
    if not p.get("fstype") and kv.get("TYPE"):
        p["fstype"] = kv["TYPE"]
    if not p.get("label") and kv.get("LABEL"):
        p["label"] = kv["LABEL"]
    if not p.get("parttype") and kv.get("PART_ENTRY_TYPE"):
        p["parttype"] = kv["PART_ENTRY_TYPE"]
    if not p.get("partlabel") and kv.get("PART_ENTRY_NAME"):
        p["partlabel"] = kv["PART_ENTRY_NAME"]


def classify(part: dict, inside) -> tuple[str, str]:
    """(kind, label for people) of one partition (lsblk fields)."""
    fstype = (part.get("fstype") or "").lower()
    ptype = (part.get("parttype") or "").lower()
    label = part.get("label") or part.get("partlabel") or ""
    if fstype == "bitlocker":
        return "bitlocker", "Windows (BitLocker)"
    if fstype == "crypto_luks" or ptype == T_LUKS:
        return "luks", "Encrypted (Linux)"
    if fstype == "lvm2_member" or ptype == T_LVM:
        return "lvm", "Linux (LVM)"
    if fstype.endswith("raid_member") or ptype == T_RAID:
        return "raid", "RAID member"
    if fstype == "swap" or ptype == T_SWAP:
        return "swap", "Linux swap"
    if fstype == "zfs_member":
        return "zfs", "ZFS"
    if fstype == "apfs" or ptype == T_APFS:
        return "macos", "macOS"
    if ptype == T_STORAGE_SPACES:
        return "storage-spaces", "Windows Storage Spaces"
    if ptype in (T_LDM_META, T_LDM_DATA):
        return "dynamic-disk", "Windows dynamic disk"
    if ptype == T_MSR:
        return "windows-reserved", "Microsoft reserved"
    if ptype in (T_WINRE, "0x27"):
        return "windows-recovery", "Windows recovery"
    if ptype == T_BIOS:
        return "bios-boot", "BIOS boot"
    if label == "ENCOREOS-DATA" and fstype == "ext4":
        return "encoreos-data", "EncoreOS"
    # Setup's own partitions left unformatted by a run that stopped: Replace
    # finishes them (they hold nothing)
    plabel = part.get("partlabel") or ""
    if plabel == "EncoreOS" and ptype == T_LINUX and not fstype:
        return "encoreos-data-new", "EncoreOS (unfinished)"
    if plabel == "EncoreOS boot" and ptype == T_ESP and not fstype:
        return "encoreos-boot-new", "EncoreOS boot (unfinished)"
    found = inside(part.get("path", ""), fstype) if fstype else ""
    # Setup's own boot partition, also when an earlier run stopped before
    # its files were copied (then "replace" finishes the job)
    if found == "" and fstype == "vfat" and ptype == T_ESP and \
            (part.get("partlabel") or "") == "EncoreOS boot":
        found = "encoreos-boot"
    if found == "encoreos-boot":
        if ptype == T_ESP and (part.get("partlabel") or "") == "EncoreOS boot":
            return "encoreos-boot", "EncoreOS boot"
        found = "esp"              # EncoreOS's files somewhere else: not ours to write
    if found == "windows-boot":
        return "windows-boot", "Windows startup (EFI)"
    if found in ("windows", "linux", "macos"):
        return found, {"windows": "Windows", "linux": "Linux", "macos": "macOS"}[found]
    if found == "linux-boot":
        return "linux-boot", "Linux startup files"
    if found == "unreadable":
        return "unreadable", (label or fstype.upper()) + " (could not be read)"
    if ptype == T_ESP or found == "esp":
        return "esp", "EFI system"
    if fstype in ("ext4", "ext3", "ext2", "btrfs", "xfs", "f2fs", "jfs", "reiserfs"):
        # a Linux file system that is not a root file system (or could not
        # be mounted): data, but possibly /home of a system: handled as data
        return "data", label or fstype
    if fstype in ("ntfs", "vfat", "exfat", "hfsplus", "hfs", "udf", "iso9660"):
        return "data", label or fstype.upper()
    if not fstype:
        return ("empty", "") if part.get("size", 0) < 64 * MIB else ("unknown", "Unknown")
    return "unknown", fstype


def free_regions(tbl: dict, size: int) -> list[tuple[int, int]]:
    """Unallocated byte ranges (aligned to 1 MiB) of a partition table."""
    ss = int(tbl.get("sectorsize", 512))
    if tbl.get("label") == "gpt":
        first = int(tbl.get("firstlba", 34)) * ss
        last = (int(tbl.get("lastlba", size // ss - 34)) + 1) * ss
    elif tbl.get("label") == "dos":
        first, last = ss, size
    else:
        first, last = ALIGN, size - ALIGN
    used = sorted((int(p["start"]) * ss, (int(p["start"]) + int(p["size"])) * ss)
                  for p in tbl.get("partitions", []))
    out = []
    pos = first
    for s, e in used + [(last, last)]:
        a = -(-pos // ALIGN) * ALIGN
        b = (min(s, last) // ALIGN) * ALIGN
        if b - a >= ALIGN:
            out.append((a, b))
        pos = max(pos, e)
    return out


def human(n: int) -> str:
    if n >= 1000 * GIB:
        return f"{n / (1024 * GIB):.1f} TB"
    if n >= GIB:
        return f"{n / GIB:.0f} GB"
    return f"{max(1, n // MIB)} MB"


def flag(v) -> bool:
    """lsblk prints booleans as true/false, or as "0"/"1" in older versions."""
    return v is True or str(v).strip() in ("1", "true")


def disk_signature(path: str) -> str:
    """A file system or RAID/LVM signature on the whole disk (no partition
    table): mdadm and Intel RST members, LVM/LUKS/btrfs on the bare disk,
    "superfloppy" USB disks."""
    if not os.path.exists(path):
        return ""
    out = run(["blkid", "-p", "-o", "export", path], check=False)
    kv = dict(line.split("=", 1) for line in out.splitlines() if "=" in line)
    return kv.get("TYPE", "")


def gpt_problems(path: str) -> str:
    """What sgdisk's verification finds wrong with a GPT disk (a misplaced
    or damaged backup header, overlapping entries...): sgdisk would
    silently "repair" these when adding partitions, which can destroy RAID
    metadata kept at the end of the disk. Empty when all is well."""
    out = run(["sgdisk", "-v", path], check=False)
    if "No problems found" in out:
        return ""
    lines = [ln.strip() for ln in out.splitlines() if ln.strip() and not ln.startswith(("Caution", "*"))]
    return lines[0] if lines else "problems were found"


def busy(path: str) -> bool:
    """In use although not mounted: an open LUKS volume, an active LVM
    volume, an assembled md array (holders), or anything holding the
    device exclusively (O_EXCL fails with EBUSY)."""
    base = os.path.join("/sys/class/block", os.path.basename(path), "holders")
    if _listdir(base):
        return True
    if not os.path.exists(path) or not path.startswith("/dev/"):
        return False
    try:
        fd = os.open(path, os.O_RDONLY | os.O_EXCL)
    except OSError:
        return True
    os.close(fd)
    return False


def secure_boot() -> bool:
    var = os.environ.get("ENCOREOS_SETUP_EFIVARS", "/sys/firmware/efi/efivars") + \
        "/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c"
    try:
        with open(var, "rb") as f:
            data = f.read()
        return len(data) >= 5 and data[4] == 1
    except OSError:
        return False


def hidden_disks() -> bool:
    """Intel VMD/RST in RAID mode: its disks are not visible to Linux, so
    Windows' disk may be missing from the list."""
    return bool(_listdir("/sys/bus/pci/drivers/vmd")) and any(
        n.startswith("0000:") for n in _listdir("/sys/bus/pci/drivers/vmd"))


def probe(inside=look_inside) -> list[dict]:
    """Every disk that could be a destination, with what is on it and
    what Setup may do with it."""
    raw = json.loads(run(["lsblk", "-J", "-b", "-o",
                          "NAME,PATH,SIZE,TYPE,TRAN,RM,RO,MODEL,SERIAL,PTTYPE,PARTTYPE,"
                          "PARTLABEL,FSTYPE,LABEL,UUID,MOUNTPOINTS"]))
    media = boot_media_disk()
    is_uefi = uefi()
    disks = []
    for d in raw.get("blockdevices", []):
        test_loop = d.get("type") == "loop" and os.environ.get("ENCOREOS_SETUP_TEST_LOOP") == "1"
        if (d.get("type") != "disk" and not test_loop) or flag(d.get("ro")) or int(d.get("size") or 0) < 4 * GIB:
            continue
        name = d.get("name", "")
        if name.startswith("loop") and os.environ.get("ENCOREOS_SETUP_TEST_LOOP") == "1":
            pass                            # tests on loop devices only
        elif name.startswith(("loop", "ram", "zram", "sr", "fd", "md", "dm-")):
            continue
        disks.append(describe(d, media, is_uefi, inside))
    return disks


def describe(d: dict, media: str, is_uefi: bool, inside) -> dict:
    path = d["path"]
    size = int(d["size"])
    tbl = table(path)
    parts = []
    mounted = []
    ss = int(tbl.get("sectorsize", 512)) if tbl else 512
    starts = {q.get("node"): int(q["start"]) * ss for q in tbl.get("partitions", [])}
    for p in d.get("children", []) or []:
        p = dict(p)
        p["size"] = int(p.get("size") or 0)
        fill_from_blkid(p)
        kind, what = classify(p, inside)
        mps = [m for m in (p.get("mountpoints") or []) if m]
        if not mps and busy(p.get("path", "")):
            mps = ["(in use)"]
        if mps:
            mounted.append(p["path"])
        parts.append({"path": p["path"], "size": p["size"], "kind": kind, "what": what,
                      "start": starts.get(p["path"], -1), "number": part_number(p["path"]),
                      "label": p.get("label") or p.get("partlabel") or "",
                      "fstype": p.get("fstype") or "", "mounted": mps})
    systems = sorted({p["what"] for p in parts if p["kind"] in
                      ("windows", "linux", "macos", "bitlocker", "luks", "encoreos-data")})
    if any(p["kind"] in ("windows-boot", "windows-reserved", "windows-recovery") for p in parts) \
            and "Windows" not in systems and "Windows (BitLocker)" not in systems:
        systems.append("Windows")
    free = free_regions(tbl, size) if tbl or not parts else []
    largest = max(free, key=lambda r: r[1] - r[0], default=(0, 0))
    largest_size = largest[1] - largest[0]
    blockers = sorted({p["what"] for p in parts if p["kind"] in SYSTEM_KINDS})
    has_encoreos = any(p["kind"] in ("encoreos-boot", "encoreos-boot-new") for p in parts) and \
        any(p["kind"] in ("encoreos-data", "encoreos-data-new") for p in parts)
    model = (d.get("model") or "").strip() or ("USB disk" if d.get("tran") == "usb" else "Disk")
    files = [f"{p['label'] or p['what']} ({(p['fstype'] or '').upper()}, {human(p['size'])})"
             for p in parts if p["kind"] == "data"]
    info = {
        "contents": ", ".join(files[:2]) + (" and more" if len(files) > 2 else ""),
        "path": path, "name": model, "size": size, "size_text": human(size),
        "serial": (d.get("serial") or "").strip(), "removable": flag(d.get("rm")) or d.get("tran") == "usb",
        "transport": d.get("tran") or "", "table": tbl.get("label", ""), "partitions": parts,
        "systems": systems, "free": largest_size, "free_text": human(largest_size) if largest_size else "",
        "free_region": list(largest), "options": {}, "notes": [],
        "regions": [list(r) for r in free if r[1] - r[0] >= GIB],
        "sectorsize": ss, "advanced": {},
    }
    opts = info["options"]
    notes = info["notes"]
    if path == media:
        notes.append("EncoreOS is running from this disk.")
        info["is_boot_media"] = True
        return info
    if any(p["kind"] == "bitlocker" for p in parts) or "Windows (BitLocker)" in systems:
        notes.append("Windows on this disk uses BitLocker. Have your BitLocker recovery key at hand "
                     "before installing.")
    # what lsblk says and what the partition table says must agree, and a
    # disk without a table must carry no signature, or nothing is offered
    sig = d.get("fstype") or disk_signature(path)
    table_parts = len(tbl.get("partitions", []))
    member = sig.endswith("_raid_member") or sig in ("LVM2_member", "crypto_LUKS", "zfs_member")
    if sig and (not tbl or member):
        info["partitions"].append({"path": path, "size": size, "kind": "disk-signature",
                                   "what": f"{sig} on the whole disk", "label": "", "fstype": sig,
                                   "mounted": [], "start": 0, "number": 0})
        info["systems"] = systems = systems + [f"{sig} (whole disk)"]
        notes.append(f"This disk is used as a whole ({sig}), so EncoreOS Setup will not change it.")
        info["advanced"] = {"allowed": False, "text": "This disk is used as a whole."}
        return info
    if table_parts != len(parts):
        notes.append("This disk's partitions could not be read consistently, so EncoreOS Setup will "
                     "not change it. Restart the computer and try again.")
        info["advanced"] = {"allowed": False, "text": "The partitions could not be read consistently."}
        return info
    problems = gpt_problems(path) if tbl.get("label") == "gpt" else ""
    if problems:
        notes.append("This disk's partition table has a problem (" + problems.rstrip(".") +
                     "), so EncoreOS Setup will not add to it. Check the disk with the other "
                     "system's tools first.")
    # free space: GPT on UEFI, enough room, nothing mounted that we would
    # have to touch (we touch nothing existing, so mounts are fine)
    if not is_uefi:
        why = "This computer starts without UEFI, so EncoreOS needs a disk of its own."
    elif tbl.get("label") != "gpt":
        why = "To install EncoreOS on this disk, it must be erased." if parts else ""
    elif largest_size < MIN_FREE:
        why = (f"There is not enough free space (EncoreOS needs at least {human(MIN_FREE)}). "
               "To make room, shrink a partition with the other system's own tools "
               "(in Windows: Disk Management, Shrink Volume), then start Setup again.")
    elif len(tbl.get("partitions", [])) > 125:
        why = "This disk's partition table is full."
    else:
        why = ""
    if problems:
        why = why or "problem"
    if parts and not why:
        opts["free"] = {"text": f"Install in the free space ({human(largest_size)}); " +
                        (f"{' and '.join(systems)} {'is' if len(systems) == 1 else 'are'} kept"
                         if systems else "the partitions on it are kept")}
    elif why and why != "problem" and parts and not has_encoreos:
        notes.append(why)
    # erase: only disks without anything that may hold a system
    if blockers:
        if systems:
            notes.append(f"{' and '.join(systems)} and {'its' if len(systems) == 1 else 'their'} "
                         "files on this disk are not touched.")
        else:
            notes.append("This disk has partitions EncoreOS Setup cannot identify, so it will "
                         "not erase it.")
    elif mounted:
        notes.append("This disk is in use.")
    else:
        opts["erase"] = {"text": "Erase this disk and install" if parts else "Install on this disk",
                         "losing": [f"{p['what']} ({p['fstype'] or 'unformatted'}, {human(p['size'])})"
                                    for p in parts if p["kind"] != "empty"]}
    if has_encoreos:
        unfinished = any(p["kind"].endswith("-new") for p in parts)
        opts["replace"] = {"text": "Finish installing EncoreOS on this disk" if unfinished else
                           "Replace the EncoreOS on this disk (your Mac OS disk is kept)"}
    # Advanced (owner request): the person deletes partitions and places
    # EncoreOS by hand; GPT disks only (MBR: erase the disk instead)
    if problems:
        info["advanced"] = {"allowed": False, "text": "The partition table has a problem."}
    elif tbl.get("label") == "gpt" or not parts:
        info["advanced"] = {"allowed": True, "text": ""}
    else:
        info["advanced"] = {"allowed": False,
                            "text": "Advanced options need a GPT disk; this disk uses MBR."}
    return info


# --- planning -----------------------------------------------------------------

def disk_is_encoreos_only(disk: dict, deleting=()) -> bool:
    """Nothing on the disk but EncoreOS's own partitions (and Setup's BIOS
    boot partition): only then may the disk's BIOS boot code be written."""
    for q in disk["partitions"]:
        if q.get("number") in deleting:
            continue
        if q["kind"] in ("encoreos-boot", "encoreos-data", "encoreos-boot-new", "encoreos-data-new"):
            continue
        if q["kind"] == "bios-boot" and q.get("label") == "BIOS boot":
            continue
        if q["kind"] in SYSTEM_KINDS:
            return False
    return True


def plan(disk: dict, mode: str, mac_gb: int | None = None) -> dict:
    """What `apply` will do on a disk from probe(), for the person to
    confirm. Raises SetupError if the mode is not offered for the disk."""
    if mode not in disk.get("options", {}):
        raise SetupError(f"'{mode}' is not possible on {disk.get('name')}")
    p = {"version": 1, "disk": disk["path"], "name": disk["name"], "mode": mode,
         "bios_own": disk_is_encoreos_only(disk),
         "size": disk["size"], "serial": disk.get("serial", ""), "uefi": uefi(),
         "keep": [q["path"] for q in disk["partitions"]] if mode != "erase" else [],
         "new": [], "mac_gb": mac_gb}
    if mode == "free":
        a, b = disk["free_region"]
        p["new"] = [
            {"role": "boot", "start": a, "end": a + ESP_SIZE, "type": T_ESP, "name": "EncoreOS boot"},
            {"role": "data", "start": a + ESP_SIZE, "end": b, "type": T_LINUX, "name": "EncoreOS"},
        ]
        p["summary"] = (f"EncoreOS will use {human(b - a)} of free space on {disk['name']}. " +
                        (f"{', '.join(disk['systems'])} and its files are not changed."
                         if disk["systems"] else "The partitions already on it are not changed."))
    elif mode == "erase":
        end = (disk["size"] - ALIGN) // ALIGN * ALIGN
        a = ALIGN
        p["new"] = [
            {"role": "bios", "start": a, "end": a + BIOS_BOOT, "type": T_BIOS, "name": "BIOS boot"},
            {"role": "boot", "start": a + BIOS_BOOT, "end": a + BIOS_BOOT + ESP_SIZE,
             "type": T_ESP, "name": "EncoreOS boot"},
            {"role": "data", "start": a + BIOS_BOOT + ESP_SIZE, "end": end, "type": T_LINUX,
             "name": "EncoreOS"},
        ]
        p["losing"] = disk["options"]["erase"]["losing"]
        p["summary"] = (f"{disk['name']} will be erased and EncoreOS installed on it." +
                        (" Everything on it will be lost." if p["losing"] else ""))
    else:
        boot = next(q for q in disk["partitions"] if q["kind"] in ("encoreos-boot", "encoreos-boot-new"))
        data = next(q for q in disk["partitions"] if q["kind"] in ("encoreos-data", "encoreos-data-new"))
        p["replace"] = {"boot": boot["path"], "data": data["path"],
                        "format_boot": boot["kind"] == "encoreos-boot-new",
                        "format_data": data["kind"] == "encoreos-data-new"}
        p["summary"] = (f"The EncoreOS system on {disk['name']} will be replaced. "
                        "Your Mac OS disk, settings and Linux applications are kept.")
    if mode in ("free", "erase"):
        data = p["new"][-1]
        if data["end"] - data["start"] < MIN_FREE - ESP_SIZE - BIOS_BOOT:
            raise SetupError("not enough space")
    p["fingerprint"] = fingerprint(disk["path"], disk["size"], disk.get("serial", ""))
    return p


def plan_advanced(disk: dict, delete: list[int], target: str, size_gb: int | None = None,
                  mac_gb: int | None = None) -> dict:
    """Advanced: delete the given partitions, then put EncoreOS at the start
    of `target` ("free:START:END" in bytes, or "part:N", a partition that
    is deleted to make the space), `size_gb` of it or all of it."""
    if not disk.get("advanced", {}).get("allowed"):
        raise SetupError(disk.get("advanced", {}).get("text") or "not possible on this disk")
    if disk.get("is_boot_media"):
        raise SetupError("EncoreOS is running from this disk")
    by_num = {q["number"]: q for q in disk["partitions"]}
    delete = sorted(set(delete))
    kind, _, rest = target.partition(":")
    if kind == "part":
        n = int(rest)
        if n not in by_num:
            raise SetupError(f"there is no partition {n}")
        if n not in delete:
            delete.append(n)
    if len(delete) > 8:
        raise SetupError("delete at most 8 partitions at a time, so that every one can be listed "
                         "before installing")
    for n in delete:
        q = by_num.get(n)
        if not q:
            raise SetupError(f"there is no partition {n}")
        if q["mounted"]:
            raise SetupError(f"{q['what'] or q['path']} is in use and cannot be deleted")
    # the free space once the deletions are done
    ss = disk.get("sectorsize", 512)
    tbl = {"label": "gpt", "sectorsize": ss,
           "firstlba": 34 if ss == 512 else 6, "lastlba": disk["size"] // ss - (34 if ss == 512 else 6),
           "partitions": [{"start": q["start"] // ss, "size": q["size"] // ss}
                          for q in disk["partitions"] if q["number"] not in delete and q["start"] >= 0]}
    regions = free_regions(tbl, disk["size"])
    if kind == "part":
        q = by_num[int(rest)]
        a0, b0 = q["start"], q["start"] + q["size"]
    elif kind == "free":
        a0, b0 = (int(x) for x in rest.split(":"))
    else:
        raise SetupError("no place for EncoreOS was chosen")
    region = next(((a, b) for a, b in regions if a <= a0 + ALIGN and b0 <= b + ALIGN), None)
    if not region:
        raise SetupError("that place is not free space")
    a = max(region[0], -(-a0 // ALIGN) * ALIGN)
    b = min(region[1], b0)
    if size_gb:
        b = min(b, a + size_gb * GIB)
    if not uefi() and not disk_is_encoreos_only(disk, delete):
        raise SetupError("on this computer (no UEFI) EncoreOS's startup code replaces the disk's own, "
                         "so the other systems on this disk would no longer start. Delete them too, "
                         "or install EncoreOS on a disk of its own.")
    # never reuse a BIOS boot partition Setup did not make
    need_bios = not uefi() and not any(q["kind"] == "bios-boot" and q.get("label") == "BIOS boot"
                                       for q in disk["partitions"] if q["number"] not in delete)
    new = []
    if need_bios:
        new.append({"role": "bios", "start": a, "end": a + BIOS_BOOT, "type": T_BIOS, "name": "BIOS boot"})
        a += BIOS_BOOT
    new.append({"role": "boot", "start": a, "end": a + ESP_SIZE, "type": T_ESP, "name": "EncoreOS boot"})
    new.append({"role": "data", "start": a + ESP_SIZE, "end": b, "type": T_LINUX, "name": "EncoreOS"})
    if b - a - ESP_SIZE < MIN_FREE - ESP_SIZE:
        raise SetupError(f"EncoreOS needs at least {human(MIN_FREE)} there")
    gone = [by_num[n] for n in delete]
    p = {"version": 1, "disk": disk["path"], "name": disk["name"], "mode": "advanced",
         "size": disk["size"], "serial": disk.get("serial", ""), "uefi": uefi(),
         "delete": delete, "new": new, "mac_gb": mac_gb, "bios_code": not uefi(),
         "bios_own": True,
         "deleting": [f"{q['what'] or q['label'] or 'Partition'} ({q['fstype'] or 'unformatted'}, "
                      f"{human(q['size'])})" for q in gone],
         "deleting_systems": sorted({q["what"] for q in gone if q["kind"] in SYSTEM_KINDS}),
         "keep": [q["path"] for q in disk["partitions"] if q["number"] not in delete]}
    s = f"EncoreOS will use {human(b - new[0]['start'])} on {disk['name']}."
    if gone:
        s += " " + str(len(gone)) + (" partition" if len(gone) == 1 else " partitions") + \
             " will be deleted, with everything on " + ("it." if len(gone) == 1 else "them.")
    else:
        s += " No partition is deleted."
    if p["bios_code"]:
        s += " The disk's startup code is replaced by EncoreOS's."
    p["summary"] = s
    p["fingerprint"] = fingerprint(disk["path"], disk["size"], disk.get("serial", ""))
    return p


# --- applying -------------------------------------------------------------------

def say(pct: int, text: str) -> None:
    print(f"progress {pct} {text}", flush=True)


# ------------------------------------------------- a live system on the stick

LIVE_MIN = 8 * GIB            # a Mac OS disk, room for files, EncoreOS's own


def live_region(tbl: dict, size: int, entries_n: int = 128) -> tuple[int, int] | None:
    """Where a data partition for the live system may go on the stick
    EncoreOS started from: the empty space after its last partition, up to
    the end of the disk (the stick is larger than the image written to it,
    so the GPT's backup header first moves to the disk's real end). None
    when the table is not GPT, already holds a data partition, has no free
    entry, or the space is under LIVE_MIN."""
    if tbl.get("label") != "gpt":
        return None
    parts = tbl.get("partitions", [])
    if len(parts) >= entries_n:
        return None
    if any(p.get("name") == "ENCOREOS-DATA" for p in parts):
        return None
    ss = int(tbl.get("sectorsize", 512))
    end_used = max([(int(p["start"]) + int(p["size"])) * ss for p in parts] + [ss * 34])
    start = -(-end_used // ALIGN) * ALIGN
    end = ((size - 33 * ss) // ALIGN) * ALIGN      # the backup entries and header at the end
    if end - start < LIVE_MIN:
        return None
    return (start, end)


def disk_size(dev: str) -> int:
    out = run(["blockdev", "--getsize64", dev], check=False).strip()
    return int(out) if out.isdigit() else os.path.getsize(dev) if os.path.isfile(dev) else 0


def live_space(dev: str | None = None) -> int:
    dev = dev if dev is not None else boot_media_disk()
    if not dev or os.path.basename(dev).startswith("sr"):
        return 0                                    # a CD or DVD: nothing to write
    r = live_region(table(dev), disk_size(dev))
    return r[1] - r[0] if r else 0


def live_data(dev: str | None = None) -> str:
    """Add the live system's data partition at the end of the stick and
    format it. Returns its node."""
    dev = dev if dev is not None else boot_media_disk()
    if not dev or os.path.basename(dev).startswith("sr"):
        raise SetupError("EncoreOS is not running from a stick it can keep files on")
    size = disk_size(dev)
    before = entries(dev)
    r = live_region(table(dev), size)
    if not r:
        raise SetupError("there is not enough free space on this stick (8 GB or more is needed)")
    work = tempfile.mkdtemp(prefix="encoreos-live-")
    backup = os.path.join(work, "table.bak")
    run(["sgdisk", f"--backup={backup}", dev])
    try:
        # the image's backup GPT sits where the image ended: move it to the
        # disk's end, then add the one new partition in the space after
        run(["sgdisk", "-e", dev])
        start, end = r
        ss = int(table(dev).get("sectorsize", 512))
        run(["sgdisk", "-n", f"0:{start // ss}:{end // ss - 1}", "-t", "0:8300", "-c", "0:ENCOREOS-DATA", dev])
        run(["partx", "-a", dev], check=False)
        after = entries(dev)
        for num, e in before.items():
            if after.get(num) != e:
                raise SetupError("the stick's partitions changed unexpectedly; the table was restored")
        new = [n for n in after if n not in before]
        if len(new) != 1:
            raise SetupError("the new partition was not found; the table was restored")
        node = part_node(dev, int(new[0]))
        wait_node(node)
        check_node(node, start, end)
        run(["mkfs.ext4", "-q", "-F", "-L", "ENCOREOS-DATA", node])
        return node
    except (SetupError, subprocess.CalledProcessError) as e:
        run(["sgdisk", f"--load-backup={backup}", dev], check=False)
        run(["partx", "-u", dev], check=False)
        raise e if isinstance(e, SetupError) else SetupError(plain(e))
    finally:
        shutil.rmtree(work, ignore_errors=True)


def has_filesystem(node: str) -> bool:
    """Any signature at all (a file system, RAID, LUKS...): then it is not
    the empty partition the Media Creator left."""
    out = run(["blkid", "-p", "-o", "export", node], check=False)
    return any(line.startswith(("TYPE=", "PTTYPE=")) for line in out.splitlines())


def live_format(dev: str | None = None) -> str:
    """The Media Creator adds an empty partition named ENCOREOS-DATA after
    the image on a stick; at the first start it is formatted here. Only
    that partition, only on the disk EncoreOS started from, only when it
    holds no signature of any kind."""
    dev = dev if dev is not None else boot_media_disk()
    if not dev or os.path.basename(dev).startswith("sr"):
        raise SetupError("EncoreOS is not running from a stick")
    tbl = table(dev)
    if tbl.get("label") != "gpt":
        raise SetupError("the stick has no partition for EncoreOS's files")
    found = [p for p in tbl.get("partitions", []) if p.get("name") == "ENCOREOS-DATA"
             and str(p.get("type", "")).lower() == T_LINUX]
    if len(found) != 1:
        raise SetupError("the stick has no partition for EncoreOS's files")
    node = found[0]["node"]
    if has_filesystem(node):
        raise SetupError("the stick's partition for EncoreOS already holds something; it was left alone")
    run(["mkfs.ext4", "-q", "-L", "ENCOREOS-DATA", node])
    return node


def entries(dev: str) -> dict:
    """Partition entries by number, every field that matters."""
    out = {}
    for p in table(dev).get("partitions", []):
        # the number after the last non-digit (sda3, nvme0n1p3, disk.img3)
        node = p["node"]
        i = len(node)
        while i and node[i - 1].isdigit():
            i -= 1
        num = node[i:]
        out[num] = {k: p.get(k) for k in ("start", "size", "type", "uuid", "name", "attrs")}
    return out


def part_number(path: str) -> int:
    i = len(path)
    while i and path[i - 1].isdigit():
        i -= 1
    return int(path[i:]) if i < len(path) else 0


def part_node(dev: str, num: int) -> str:
    return f"{dev}p{num}" if dev[-1].isdigit() else f"{dev}{num}"


def check_node(node: str, start: int, end: int) -> None:
    base = os.path.join("/sys/class/block", os.path.basename(node))
    if not os.path.isdir(base):
        return                          # an image file in the tests
    with open(os.path.join(base, "start")) as f:
        s0 = int(f.read()) * 512
    with open(os.path.join(base, "size")) as f:
        n = int(f.read()) * 512
    if s0 != start or s0 + n != end:
        raise SetupError(f"{node} is not where it was planned; nothing was formatted", "partial")


def wait_node(path: str, timeout: float = 15) -> None:
    end = time.time() + timeout
    while not os.path.exists(path):
        if time.time() > end:
            raise SetupError(f"{path} did not appear")
        run(["udevadm", "settle"], check=False)
        time.sleep(0.25)


def apply(p: dict, source: str | None = None, state_dir: str | None = None,
          disks: list | None = None) -> str:
    """Do a confirmed plan. Returns the EncoreOS data partition.
    `disks` is a fresh probe(); the mode must still be offered there."""
    dev = p["disk"]
    if disks is not None:
        now = next((d for d in disks if d["path"] == dev), None)
        ok = now and (now.get("advanced", {}).get("allowed") if p["mode"] == "advanced"
                      else p["mode"] in now.get("options", {}))
        if not ok:
            raise SetupError("this disk can no longer be used that way; nothing was written")
    source = source or os.environ.get("ENCOREOS_BOOT_MEDIA", "/media/encoreos-boot")
    say(1, "Checking the disk")
    if not os.path.exists(dev):
        raise SetupError(f"{dev} is not there any more; nothing was written")
    if not os.path.exists(os.path.join(source, "encoreos", "rootfs.squashfs")):
        raise SetupError("the EncoreOS system was not found on the startup disk")
    if fingerprint(dev, p["size"], p["serial"]) != p["fingerprint"]:
        raise SetupError("the disk changed since it was chosen; nothing was written. "
                         "Choose the destination again.")
    if dev == boot_media_disk():
        raise SetupError("EncoreOS is running from this disk")
    for n in p.get("delete", []):
        node = part_node(dev, int(n))
        if busy(node) or node in open("/proc/mounts").read().split():
            raise SetupError(f"partition {n} is in use; nothing was written")
    work = state_dir or tempfile.mkdtemp(prefix="encoreos-setup-")
    os.makedirs(work, exist_ok=True)
    log = open(os.path.join(work, "setup.log"), "a")
    log.write(json.dumps(p) + "\n")
    stage = "nothing"
    try:
        if p["mode"] == "replace":
            stage = "partial"
            boot, data = p["replace"]["boot"], p["replace"]["data"]
            # finishing a run that stopped: only Setup's own empty partitions
            if p["replace"].get("format_boot"):
                run(["mkfs.vfat", "-F", "32", "-n", "ENCOREOS", boot])
            if p["replace"].get("format_data"):
                if not truly_empty(data):
                    raise SetupError("the EncoreOS partition looks damaged rather than empty, so it "
                                     "was not formatted. It may still hold your Mac OS disk: check "
                                     "it with a Linux system (e2fsck) before trying again.")
                run(["mkfs.ext4", "-q", "-F", "-L", "ENCOREOS-DATA", data])
        else:
            stage = "partial"
            boot, data = partition(p, work, log)
        say(30, "Copying EncoreOS")
        install_boot(boot, dev, p, source, work, data)
        say(90, "Saving a record of the installation")
        settings = {}
        if p.get("mac_gb"):
            settings["mac-disk-size"] = str(int(p["mac_gb"]) * 1024)
        if p.get("computer_name"):
            settings["computer-name"] = p["computer_name"]
        keep_record(data, work, settings)
    except (SetupError, OSError) as e:
        log.write(f"failed at stage {stage}: {e}\n")
        log.flush()
        if isinstance(e, SetupError) and e.stage != "nothing":
            raise
        # a free-space install takes its partitions away again, so the disk
        # is exactly as it was (only free space was used)
        backup = os.path.join(work, "partition-table.gpt")
        # the table goes back as it was when nothing has been formatted yet
        # (free space: always, since only free space was used)
        if stage == "partial" and p["mode"] in ("free", "advanced") and os.path.exists(backup) and \
                (p["mode"] == "free" or not os.path.exists(os.path.join(work, "formatted"))):
            run(["sgdisk", f"--load-backup={backup}", dev], check=False)
            run(["partx", "-u", dev], check=False)
            if os.path.exists(os.path.join(work, "entries-before.json")):
                with open(os.path.join(work, "entries-before.json")) as f:
                    if entries(dev) == json.load(f):
                        raise SetupError(plain(e), "restored")
        raise SetupError(plain(e), stage)
    if os.path.exists(os.path.join(work, "no-boot-entry")):
        print("note\tThis computer did not accept EncoreOS as a startup choice. To start EncoreOS, "
              "choose \"EncoreOS\" in the computer's boot menu (often F12, F8 or Esc right after "
              "turning it on).", flush=True)
    say(100, "EncoreOS is installed")
    return data


def truly_empty(path: str) -> bool:
    """No signature at all, and no ext2/3/4 backup superblock (a damaged
    primary superblock would otherwise look empty)."""
    if run(["wipefs", "-n", path], check=False).strip():
        return False
    try:
        with open(path, "rb") as f:
            for block in (32768 * 4096, 8193 * 1024, 32768 * 1024, 16384 * 2048):
                f.seek(block + 56)
                if f.read(2) == b"\x53\xef":
                    return False
    except OSError:
        return False
    return True


def plain(e: Exception) -> str:
    """A failure in words for people; the tool's own output is in the log."""
    t = str(e)
    if t.startswith(("sgdisk failed", "partx failed", "wipefs failed")):
        return "The disk's partition table could not be changed."
    if t.startswith(("mkfs.vfat failed", "mkfs.ext4 failed")):
        return "EncoreOS's partitions could not be prepared. The disk may be failing."
    if t.startswith("mount failed"):
        return "A new partition could not be opened."
    if t.startswith("grub-install failed"):
        return "The startup files could not be installed."
    if isinstance(e, OSError):
        return "EncoreOS could not be copied (" + (e.strerror or "input/output error") + ")."
    return t[:1].upper() + t[1:]


def partition(p: dict, work: str, log) -> tuple[str, str]:
    dev = p["disk"]
    before = entries(dev)
    tbl = table(dev)
    ss = int(tbl.get("sectorsize", 512)) if tbl else 512
    backup = os.path.join(work, "partition-table.gpt")
    with open(os.path.join(work, "entries-before.json"), "w") as f:
        json.dump(before, f)
    if p["mode"] in ("free", "advanced"):
        run(["sgdisk", f"--backup={backup}", dev])
        raw = os.path.join(work, "partition-table.raw")
        with open(dev, "rb") as f, open(raw, "wb") as g:
            g.write(f.read(34 * 4096))
        deleted = {str(n) for n in p.get("delete", [])}
        used = {int(n) for n in before}          # deleted numbers are not reused
        nums = [n for n in range(1, 129) if n not in used][:len(p["new"])]
        args = ["sgdisk"]
        for n in sorted(deleted, key=int):
            args += [f"-d{n}"]
        for num, new in zip(nums, p["new"]):
            args += [f"-n{num}:{new['start'] // ss}:{new['end'] // ss - 1}",
                     f"-t{num}:{new['type'].upper()}", f"-c{num}:{new['name']}"]
        say(5, "Adding EncoreOS's partitions")
        try:
            run(args + [dev])
        except SetupError:
            run(["sgdisk", f"--load-backup={backup}", dev], check=False)
            if entries(dev) == before:
                raise SetupError("the partition table could not be changed; it was put back as it "
                                 "was.", "restored")
            raise SetupError("the partition table could not be changed or put back.", "partial")
        after = entries(dev)
        changed = [n for n in before if n not in deleted and before[n] != after.get(n)]
        if changed:
            log.write(f"changed entries {changed}: restoring\n")
            run(["sgdisk", f"--load-backup={backup}", dev], check=False)
            if entries(dev) != before:
                raise SetupError("the partition table did not come out as planned and could not "
                                 "be put back.", "partial")
            raise SetupError("the partition table did not come out as planned; it was put back "
                             "as it was. Nothing else was changed.", "restored")
        for n in sorted(deleted, key=int):
            run(["partx", "-d", "--nr", n, dev], check=False)
            if os.path.exists(os.path.join("/sys/class/block", os.path.basename(part_node(dev, int(n))))):
                raise SetupError("a deleted partition is still in use by the system; nothing was "
                                 "formatted", "partial")
        run(["partx", "-a", dev], check=False)
        roles = [x["role"] for x in p["new"]]
        boot_num, data_num = nums[roles.index("boot")], nums[roles.index("data")]
    else:
        say(5, "Erasing the disk")
        nums = [1, 2, 3]
        run(["wipefs", "-a", dev])
        run(["sgdisk", "-Z", dev], check=False)
        args = ["sgdisk", "-o"]
        for num, new in zip(nums, p["new"]):
            args += [f"-n{num}:{new['start'] // ss}:{new['end'] // ss - 1}",
                     f"-t{num}:{new['type'].upper()}", f"-c{num}:{new['name']}"]
        run(args + [dev])
        run(["partx", "-u", dev], check=False)
        run(["partx", "-a", dev], check=False)
        boot_num, data_num = 2, 3
    boot, data = part_node(dev, boot_num), part_node(dev, data_num)
    wait_node(boot)
    wait_node(data)
    # the kernel's idea of the new partitions must be the planned areas
    # before anything is formatted (never a stale partition of that number)
    for node, role in ((boot, "boot"), (data, "data")):
        want = next(x for x in p["new"] if x["role"] == role)
        check_node(node, want["start"], want["end"])
    say(12, "Preparing the EncoreOS partitions")
    open(os.path.join(work, "formatted"), "w").close()
    run(["wipefs", "-a", boot])
    run(["wipefs", "-a", data])
    run(["mkfs.vfat", "-F", "32", "-n", "ENCOREOS", boot])
    run(["mkfs.ext4", "-q", "-F", "-L", "ENCOREOS-DATA", data])
    return boot, data


GRUB_TARGETS = {"efi": "x86_64-efi", "bios": "i386-pc"}


def install_boot(boot: str, dev: str, p: dict, source: str, work: str, data: str = "") -> None:
    mnt = tempfile.mkdtemp(prefix="encoreos-boot-")
    run(["mount", boot, mnt])
    try:
        enc = os.path.join(mnt, "encoreos")
        os.makedirs(enc, exist_ok=True)
        new = os.path.join(enc, "rootfs.squashfs.new")
        copy_file(os.path.join(source, "encoreos", "rootfs.squashfs"), new, 30, 80)
        os.replace(new, os.path.join(enc, "rootfs.squashfs"))
        say(82, "Installing the startup files")
        os.makedirs(os.path.join(mnt, "boot", "grub"), exist_ok=True)
        for f in ("vmlinuz", "initrd.gz"):
            shutil.copyfile(os.path.join(source, "boot", f), os.path.join(mnt, "boot", f + ".new"))
            os.replace(os.path.join(mnt, "boot", f + ".new"), os.path.join(mnt, "boot", f))
        theme = os.path.join(mnt, "boot", "grub", "theme")
        if os.path.isdir(theme):
            shutil.rmtree(theme)
        shutil.copytree(os.path.join(source, "boot", "grub", "theme"), theme)
        shutil.copyfile(os.path.join(source, "boot", "grub", "grub.cfg"),
                        os.path.join(mnt, "boot", "grub", "grub.cfg"))
        # GRUB's environment block, for updates tried once (update.py)
        env = os.path.join(mnt, "boot", "grub", "grubenv")
        if not os.path.exists(env):
            head = "# GRUB Environment Block\n"
            with open(env, "w") as f:
                f.write(head + "#" * (1024 - len(head)))
        with open(os.path.join(enc, "installed"), "w") as f:
            f.write("EncoreOS installed by EncoreOS Setup\n")
        # which partition holds this installation's data: mounted by
        # PARTUUID, never by label (two installs, or the stick)
        partuuid = ""
        for line in run(["blkid", "-p", "-o", "export", data], check=False).splitlines():
            if line.startswith("PART_ENTRY_UUID="):
                partuuid = line.split("=", 1)[1].strip()
        if partuuid:
            with open(os.path.join(enc, "data-partuuid"), "w") as f:
                f.write(partuuid + "\n")
        say(86, "Making the PC start EncoreOS")
        if p["uefi"]:
            # our own EFI partition: GRUB under EFI/EncoreOS with a firmware
            # boot entry (first in the boot order), and the removable path
            # on our partition only, for firmware that forgets entries
            efivars = os.environ.get("ENCOREOS_SETUP_EFIVARS", "/sys/firmware/efi/efivars")
            try:
                if not os.access(efivars, os.W_OK):
                    raise SetupError("no writable EFI variables")
                run(["grub-install", "--target=x86_64-efi", f"--efi-directory={mnt}",
                     f"--boot-directory={mnt}/boot", "--bootloader-id=EncoreOS"])
            except SetupError as e:
                # some firmware refuses new boot entries: EncoreOS is then
                # still in the firmware's boot menu (its removable path)
                say(87, "The computer's firmware did not take a new startup entry")
                with open(os.path.join(work, "setup.log"), "a") as log:
                    log.write(f"boot entry: {e}\n")
                with open(os.path.join(work, "no-boot-entry"), "w") as f:
                    f.write(str(e) + "\n")
            run(["grub-install", "--target=x86_64-efi", f"--efi-directory={mnt}",
                 f"--boot-directory={mnt}/boot", "--removable", "--no-nvram"])
        if p["mode"] == "erase" or (p["mode"] in ("replace", "advanced") and not p["uefi"]
                                    and p.get("bios_own")):
            # BIOS boot code only on a disk that is EncoreOS's alone
            run(["grub-install", "--target=i386-pc", f"--boot-directory={mnt}/boot", dev])
            if p["mode"] == "erase" and not p["uefi"]:
                # and the UEFI way in, for a PC switched from BIOS (CSM) to
                # UEFI later; not worth failing an installation for
                run(["grub-install", "--target=x86_64-efi", f"--efi-directory={mnt}",
                     f"--boot-directory={mnt}/boot", "--removable", "--no-nvram"], check=False)
    finally:
        run(["umount", mnt], check=False)
        os.rmdir(mnt)


def copy_file(src: str, dst: str, pct0: int, pct1: int) -> None:
    total = os.path.getsize(src) or 1
    done = 0
    last = -1
    with open(src, "rb") as f, open(dst, "wb") as g:
        while True:
            chunk = f.read(4 * MIB)
            if not chunk:
                break
            g.write(chunk)
            done += len(chunk)
            pct = pct0 + (pct1 - pct0) * done // total
            if pct != last:
                say(pct, "Copying EncoreOS")
                last = pct
        g.flush()
        os.fsync(g.fileno())
    if os.path.getsize(dst) != os.path.getsize(src):
        raise SetupError("copying the EncoreOS system failed")


def keep_record(data: str, work: str, settings: dict | None = None) -> None:
    """The log and the saved partition table on the new EncoreOS
    partition, and Setup's choices in settings.conf (kept on replace)."""
    mnt = tempfile.mkdtemp(prefix="encoreos-data-")
    run(["mount", data, mnt])
    try:
        if settings:
            conf = os.path.join(mnt, "settings.conf")
            lines = []
            if os.path.exists(conf):
                with open(conf) as f:
                    lines = [ln for ln in f.read().splitlines()
                             if ln.split("=", 1)[0] not in settings]
            lines += [f"{k}={v}" for k, v in settings.items()]
            with open(conf, "w") as f:
                f.write("\n".join(lines) + "\n")
        dst = os.path.join(mnt, "setup")
        os.makedirs(dst, exist_ok=True)
        for f in os.listdir(work):
            src = os.path.join(work, f)
            if os.path.isfile(src):
                shutil.copyfile(src, os.path.join(dst, f))
    finally:
        run(["umount", mnt], check=False)
        os.rmdir(mnt)


# --- carrying the live system onto the PC ------------------------------------------
#
# A live EncoreOS (memory, or kept on the stick) already has Mac OS installed
# from the person's disc. Installing copies that Mac OS disk onto the PC's
# new EncoreOS partition, so Apple's installer does not run a second time
# and the PC starts the Mac OS that was tried. Mac OS must not be running.

CARRY_CHUNK = 4 * MIB
MAC_DISK_MAX_MB = 131072      # as the session's mac_disk_mb


def read_settings(path: str) -> list[str]:
    try:
        with open(path) as f:
            return [ln for ln in f.read().splitlines() if ln.strip()]
    except OSError:
        return []


def merge_settings(live: str, pc: str) -> None:
    """The live system's settings come along; what Setup chose (the Mac
    OS disk size, the computer's name, already in the PC's file) wins."""
    mine = read_settings(pc)
    chosen = {ln.split("=", 1)[0].strip() for ln in mine if "=" in ln and not ln.startswith("#")}
    keep = [ln for ln in read_settings(live)
            if not ln.startswith("#") and "=" in ln and ln.split("=", 1)[0].strip() not in chosen]
    if keep or mine:
        with open(pc, "w") as f:
            f.write("\n".join(keep + [ln for ln in mine if not ln.startswith("#")]) + "\n")


def mac_installed(img: str) -> bool:
    try:
        return subprocess.run(["macdisc", "--installed", img], capture_output=True).returncode == 0
    except OSError:
        return False


def grow_mac_disk(img: str, mb: int) -> bool:
    """mkhfs -g: refuses (and changes nothing) for a disk made without room."""
    try:
        return subprocess.run(["mkhfs", "-g", "-r", img, str(mb)], capture_output=True).returncode == 0
    except OSError:
        return False


def mac_disk_target_mb(dst: str, now_mb: int) -> int:
    """The size the copied Mac OS disk grows to: Setup's mac-disk-size, or
    the partition's free space less 4 GB, at most 128 GB; never smaller."""
    want = 0
    for ln in read_settings(os.path.join(dst, "settings.conf")):
        k, _, v = ln.partition("=")
        if k.strip() == "mac-disk-size" and v.strip().isdigit():
            want = int(v.strip())
    st = os.statvfs(dst)
    free_mb = st.f_bavail * st.f_frsize // MIB
    if not want:
        want = min(free_mb + now_mb - 4096, MAC_DISK_MAX_MB)
    want = min(want, now_mb + free_mb - 1024)          # 1 GB stays free
    return max(want, now_mb)


def sparse_copy(src: str, dst: str, pct0: int, pct1: int, text: str) -> None:
    """Copies a disk image, leaving zero-filled chunks as holes (the Mac OS
    disk is mostly empty), with progress between pct0 and pct1."""
    size = os.path.getsize(src)
    done = 0
    last = -1
    zero = bytes(CARRY_CHUNK)
    with open(src, "rb") as fi, open(dst, "wb") as fo:
        while True:
            b = fi.read(CARRY_CHUNK)
            if not b:
                break
            if b == zero[:len(b)]:
                fo.seek(len(b), os.SEEK_CUR)
            else:
                fo.write(b)
            done += len(b)
            pct = pct0 + (pct1 - pct0) * done // max(size, 1)
            if pct != last:
                say(pct, text)
                last = pct
        fo.truncate(size)
        fo.flush()
        os.fsync(fo.fileno())


def carry_tree(src: str, dst: str, pct0: int, pct1: int, text: str) -> bool:
    """A directory of the live system with everything in it as it is: owners,
    permissions, hard links (Flatpak's store is made of them) and extended
    attributes, which is what tar keeps and shutil.copytree does not. All or
    nothing: what does not fit or fails is taken away again and the install
    goes on, because Linux applications can be fetched again."""
    if not os.path.isdir(src) or os.path.exists(dst):
        return False
    used = int(subprocess.run(["du", "-skx", src], capture_output=True, text=True).stdout.split()[0]) * 1024
    st = os.statvfs(os.path.dirname(dst))
    if used + 2 * GIB > st.f_bavail * st.f_frsize:
        say(pct1, "Your Linux applications do not fit on this computer and were left out")
        return False
    part = dst + ".part"
    os.mkdir(part)
    # the wrapper's own mounts are never entered; ids as numbers, because the
    # Linux system has its own list of users; -P: links as they are
    keep = ["-P", "--numeric-owner", "--xattrs", "--xattrs-include=*"]
    out = subprocess.Popen(["tar", "-C", src, "--one-file-system", "--sparse", *keep, "-cf", "-", "."],
                           stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    into = subprocess.Popen(["tar", "-C", part, "-p", *keep, "-xf", "-"],
                            stdin=subprocess.PIPE, stderr=subprocess.DEVNULL)
    done, last = 0, -1
    try:
        while True:
            b = out.stdout.read(MIB)
            if not b:
                break
            into.stdin.write(b)
            done += len(b)
            pct = min(pct1, pct0 + (pct1 - pct0) * done // max(used, 1))
            if pct != last:
                say(pct, text)
                last = pct
        into.stdin.close()
    except BrokenPipeError:
        pass
    out.stdout.close()
    # tar answers 1 when a file changed while it was read: the copy is good
    if into.wait() == 0 and out.wait() in (0, 1):
        os.rename(part, dst)
        return True
    out.wait()
    shutil.rmtree(part, ignore_errors=True)
    say(pct1, "Your Linux applications could not be copied and were left out")
    return False


def carry_into(src: str, dst: str, installed=mac_installed, grow=grow_mac_disk) -> bool:
    """The live system's files (src) onto the PC's new EncoreOS partition
    (dst, mounted). Returns whether an installed Mac OS was carried."""
    say(1, "Bringing your settings along")
    merge_settings(os.path.join(src, "settings.conf"), os.path.join(dst, "settings.conf"))
    for f in ("gamepads.conf", "gamepad-mappings", "maclocale"):
        if os.path.isfile(os.path.join(src, f)) and not os.path.exists(os.path.join(dst, f)):
            shutil.copy2(os.path.join(src, f), os.path.join(dst, f))
    # joined Wi-Fi networks and paired Bluetooth devices (keep-state)
    if os.path.isdir(os.path.join(src, "system")):
        shutil.copytree(os.path.join(src, "system"), os.path.join(dst, "system"), dirs_exist_ok=True)
        os.chmod(os.path.join(dst, "system"), 0o700)
    img, rom = os.path.join(src, "macos.img"), os.path.join(src, "macos-rom.bin")
    if os.path.exists(os.path.join(dst, "macos.img")) or not (os.path.isfile(img) and os.path.isfile(rom)) \
            or not installed(img):
        return False
    now_mb = os.path.getsize(img) // MIB
    part = os.path.join(dst, "macos.img.part")
    try:
        sparse_copy(img, part, 2, 80, "Copying the Mac OS you tried")
        shutil.copy2(rom, os.path.join(dst, "macos-rom.bin"))
        os.rename(part, os.path.join(dst, "macos.img"))
    except OSError as e:
        for f in (part, os.path.join(dst, "macos-rom.bin")):
            if os.path.exists(f):
                os.remove(f)
        raise SetupError(f"the Mac OS disk could not be copied ({e.strerror or e}). EncoreOS is installed; "
                         "Mac OS will be installed from your disc at its first start instead.", "carry")
    # before the Mac OS disk grows, so it takes only what is left
    for name, text in (("linux-home", "Copying your Linux applications' files"),
                       ("linux-system", "Copying your Linux applications")):
        carry_tree(os.path.join(src, name), os.path.join(dst, name), 80, 95, text)
    say(96, "Making the Mac OS disk the size you chose")
    target = mac_disk_target_mb(dst, now_mb)
    if target > now_mb:
        grow(os.path.join(dst, "macos.img"), target)
    say(100, "The Mac OS you tried is on this computer")
    return True


def carry(src: str, data: str) -> bool:
    mnt = tempfile.mkdtemp(prefix="encoreos-data-")
    run(["mount", data, mnt])
    try:
        return carry_into(src, mnt)
    finally:
        run(["umount", mnt], check=False)
        os.rmdir(mnt)


# --- command line -----------------------------------------------------------------

def clean(t) -> str:
    return str(t).replace("\t", " ").replace("\n", " ")


def lines_probe(disks: list) -> str:
    """probe as tab-separated lines for EncoreOS Setup's C front end:
    disk PATH NAME SIZE_TEXT SIZE_BYTES REMOVABLE SYSTEMS FREE_START FREE_END
    part START SIZE KIND WHAT       (in disk order)
    option MODE TEXT
    note TEXT"""
    out = []
    for d in disks:
        out.append("\t".join(["disk", d["path"], clean(d["name"]), d["size_text"], str(d["size"]),
                              "1" if d["removable"] else "0", clean(", ".join(d["systems"])),
                              str(d["free_region"][0]), str(d["free_region"][1]),
                              clean(d.get("contents", "")), clean(d.get("serial", "")),
                              clean(d.get("transport", "")), "1" if d.get("is_boot_media") else "0"]))
        for q in sorted(d["partitions"], key=lambda q: q.get("start", -1)):
            out.append("\t".join(["part", str(q.get("start", -1)), str(q["size"]), q["kind"],
                                  clean(q["what"] or q["label"] or q["fstype"]), str(q.get("number", 0)),
                                  clean(q["fstype"]), "1" if q["mounted"] else "0"]))
        for a, b in d.get("regions", []):
            out.append("\t".join(["free", str(a), str(b)]))
        adv = d.get("advanced", {})
        out.append("\t".join(["advanced", "1" if adv.get("allowed") else "0", clean(adv.get("text", ""))]))
        for mode in ("free", "replace", "erase"):
            if mode in d["options"]:
                out.append("\t".join(["option", mode, clean(d["options"][mode]["text"])]))
                for lost in d["options"][mode].get("losing", []):
                    out.append("\t".join(["losing", mode, clean(lost)]))
        for n in d["notes"]:
            out.append("\t".join(["note", clean(n)]))
    return "\n".join(out) + "\n"


def main(argv=None) -> int:
    argv = sys.argv[1:] if argv is None else argv
    if not argv:
        print(__doc__)
        return 2
    try:
        if argv[0] == "probe":
            disks = probe()
            if "--lines" in argv:
                if uefi() and secure_boot():
                    print("secureboot\t1")
                if hidden_disks():
                    print("global\tSome disks may be hidden: this computer's storage is set to "
                          "Intel RST/RAID mode in its firmware settings.")
                print(lines_probe(disks), end="")
            else:
                print(json.dumps(disks, indent=1))
        elif argv[0] == "plan" and len(argv) >= 3:
            mac = None
            if "--mac-gb" in argv:
                mac = int(argv[argv.index("--mac-gb") + 1])
            disk = next((d for d in probe() if d["path"] == argv[1]), None)
            if not disk:
                raise SetupError(f"{argv[1]} is not a disk Setup can use")
            # the disk the person saw: same serial and size, or nothing
            if "--serial" in argv and argv[argv.index("--serial") + 1] != disk.get("serial", ""):
                raise SetupError("the disks changed since they were listed. Go back and choose again.")
            if "--size" in argv and int(argv[argv.index("--size") + 1]) != disk["size"]:
                raise SetupError("the disks changed since they were listed. Go back and choose again.")
            if argv[2] == "advanced":
                dele = []
                if "--delete" in argv:
                    dele = [int(x) for x in argv[argv.index("--delete") + 1].split(",") if x]
                tgt = argv[argv.index("--target") + 1] if "--target" in argv else ""
                size = int(argv[argv.index("--size-gb") + 1]) if "--size-gb" in argv else None
                out = plan_advanced(disk, dele, tgt, size or None, mac)
            else:
                out = plan(disk, argv[2], mac)
            if "--name" in argv:
                out["computer_name"] = argv[argv.index("--name") + 1][:63]
            if "--out" in argv:
                # the plan for apply, and its summary for the front end
                with open(argv[argv.index("--out") + 1], "w") as f:
                    json.dump(out, f, indent=1)
                print("summary\t" + clean(out["summary"]))
                print("\t".join(["identity", clean(disk["name"]), clean(disk.get("serial", "")),
                                 disk["size_text"], clean(disk.get("transport", ""))]))
                for gone in out.get("deleting", []) + out.get("losing", []):
                    print("deleting\t" + clean(gone))
                for sysname in out.get("deleting_systems", []):
                    print("deleting-system\t" + clean(sysname))
                for n in out["new"]:
                    print("\t".join(["new", str(n["start"]), str(n["end"] - n["start"]), n["role"]]))
            else:
                print(json.dumps(out, indent=1))
        elif argv[0] == "live-space":
            print(live_space())
        elif argv[0] == "live-data":
            print(f"done {live_data()}", flush=True)
        elif argv[0] == "live-format":
            print(f"done {live_format()}", flush=True)
        elif argv[0] == "carry" and len(argv) == 3:
            print(f"carried {1 if carry(argv[1], argv[2]) else 0}", flush=True)
        elif argv[0] == "apply" and len(argv) == 2:
            with open(argv[1]) as f:
                p = json.load(f)
            data = apply(p, disks=probe())
            print(f"done {data}", flush=True)
        else:
            print(__doc__)
            return 2
    except SetupError as e:
        print(f"stage {e.stage}", flush=True)
        print(f"failed {e}", flush=True)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
