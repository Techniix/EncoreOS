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
ESP_SIZE = 1 * GIB           # kernel, initramfs, two system images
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
                "windows-reserved", "esp"}


class SetupError(Exception):
    pass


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
    opts = "ro,noload" if fstype.startswith("ext") else "ro"
    kind = "ntfs3" if fstype == "ntfs" else fstype
    try:
        if subprocess.run(["mount", "-t", kind, "-o", opts, path, mnt],
                          capture_output=True).returncode != 0:
            return ""
        try:
            return classify_tree(mnt, fstype)
        finally:
            subprocess.run(["umount", mnt], capture_output=True)
    finally:
        try:
            os.rmdir(mnt)
        except OSError:
            pass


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
    if _exists_ci(mnt, "encoreos", "rootfs.squashfs"):
        return "encoreos-boot"
    if fstype == "vfat":
        if _exists_ci(mnt, "EFI", "Microsoft", "Boot", "bootmgfw.efi"):
            return "windows-boot"
        return "esp" if _exists_ci(mnt, "EFI") else ""
    if fstype == "ntfs":
        return "windows" if _exists_ci(mnt, "Windows", "System32") else ""
    if fstype == "hfsplus":
        return "macos" if _exists_ci(mnt, "System", "Library", "CoreServices") else ""
    for sub in ("", "@", "root", "@rootfs"):
        base = os.path.join(mnt, sub) if sub else mnt
        if os.path.exists(os.path.join(base, "etc", "os-release")):
            return "linux"
    return ""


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
    if ptype == T_WINRE:
        return "windows-recovery", "Windows recovery"
    if ptype == T_BIOS:
        return "bios-boot", "BIOS boot"
    if label == "ENCOREOS-DATA" and fstype == "ext4":
        return "encoreos-data", "EncoreOS"
    found = inside(part.get("path", ""), fstype) if fstype else ""
    # Setup's own boot partition, also when an earlier run stopped before
    # its files were copied (then "replace" finishes the job)
    if found == "" and fstype == "vfat" and ptype == T_ESP and \
            (part.get("partlabel") or "") == "EncoreOS boot":
        found = "encoreos-boot"
    if found == "encoreos-boot":
        return "encoreos-boot", "EncoreOS boot"
    if found == "windows-boot":
        return "windows-boot", "EFI system (Windows boot)"
    if found in ("windows", "linux", "macos"):
        return found, {"windows": "Windows", "linux": "Linux", "macos": "macOS"}[found]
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
        if (d.get("type") != "disk" and not test_loop) or d.get("ro") or int(d.get("size") or 0) < 4 * GIB:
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
        if mps:
            mounted.append(p["path"])
        parts.append({"path": p["path"], "size": p["size"], "kind": kind, "what": what,
                      "start": starts.get(p["path"], -1),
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
    has_encoreos = any(p["kind"] == "encoreos-boot" for p in parts) and \
        any(p["kind"] == "encoreos-data" for p in parts)
    model = (d.get("model") or "").strip() or ("USB disk" if d.get("tran") == "usb" else "Disk")
    info = {
        "path": path, "name": model, "size": size, "size_text": human(size),
        "serial": (d.get("serial") or "").strip(), "removable": bool(d.get("rm")) or d.get("tran") == "usb",
        "transport": d.get("tran") or "", "table": tbl.get("label", ""), "partitions": parts,
        "systems": systems, "free": largest_size, "free_text": human(largest_size) if largest_size else "",
        "free_region": list(largest), "options": {}, "notes": [],
    }
    opts = info["options"]
    notes = info["notes"]
    if path == media:
        notes.append("EncoreOS is running from this disk.")
        info["is_boot_media"] = True
        return info
    # free space: GPT on UEFI, enough room, nothing mounted that we would
    # have to touch (we touch nothing existing, so mounts are fine)
    if not is_uefi:
        why = "This computer starts without UEFI, so EncoreOS needs a disk of its own."
    elif tbl.get("label") != "gpt":
        why = ("This disk uses the older MBR partition scheme, which EncoreOS does not add to; "
               "it can only be installed on it by erasing it.") if parts else ""
    elif largest_size < MIN_FREE:
        why = (f"There is not enough free space (EncoreOS needs at least {human(MIN_FREE)}). "
               "To make room, shrink a partition with the other system's own tools "
               "(in Windows: Disk Management, Shrink Volume), then start Setup again.")
    elif len(tbl.get("partitions", [])) > 125:
        why = "This disk's partition table is full."
    else:
        why = ""
    if parts and not why:
        opts["free"] = {"text": f"Install in the free space ({human(largest_size)}); " +
                        (f"{' and '.join(systems)} {'is' if len(systems) == 1 else 'are'} kept"
                         if systems else "the partitions on it are kept")}
    elif why and parts and not has_encoreos:
        notes.append(why)
    # erase: only disks without anything that may hold a system
    if blockers:
        has = ", ".join(systems) if systems else "partitions EncoreOS Setup cannot identify"
        notes.append(f"This disk has {has} on it, so EncoreOS Setup will not erase it.")
    elif mounted:
        notes.append("This disk is in use.")
    else:
        opts["erase"] = {"text": "Erase this disk and install" if parts else "Install on this disk",
                         "losing": [f"{p['what']} ({p['fstype'] or 'unformatted'}, {human(p['size'])})"
                                    for p in parts if p["kind"] != "empty"]}
    if has_encoreos:
        opts["replace"] = {"text": "Replace the EncoreOS on this disk (your Mac OS disk is kept)"}
    return info


# --- planning -----------------------------------------------------------------

def plan(disk: dict, mode: str, mac_gb: int | None = None) -> dict:
    """What `apply` will do on a disk from probe(), for the person to
    confirm. Raises SetupError if the mode is not offered for the disk."""
    if mode not in disk.get("options", {}):
        raise SetupError(f"'{mode}' is not possible on {disk.get('name')}")
    p = {"version": 1, "disk": disk["path"], "name": disk["name"], "mode": mode,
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
        boot = next(q for q in disk["partitions"] if q["kind"] == "encoreos-boot")
        data = next(q for q in disk["partitions"] if q["kind"] == "encoreos-data")
        p["replace"] = {"boot": boot["path"], "data": data["path"]}
        p["summary"] = (f"The EncoreOS system on {disk['name']} will be replaced. "
                        "Your Mac OS disk, settings and Linux applications are kept.")
    if mode in ("free", "erase"):
        data = p["new"][-1]
        if data["end"] - data["start"] < MIN_FREE - ESP_SIZE - BIOS_BOOT:
            raise SetupError("not enough space")
    p["fingerprint"] = fingerprint(disk["path"], disk["size"], disk.get("serial", ""))
    return p


# --- applying -------------------------------------------------------------------

def say(pct: int, text: str) -> None:
    print(f"progress {pct} {text}", flush=True)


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


def part_node(dev: str, num: int) -> str:
    return f"{dev}p{num}" if dev[-1].isdigit() else f"{dev}{num}"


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
        if not now or p["mode"] not in now.get("options", {}):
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
    work = state_dir or tempfile.mkdtemp(prefix="encoreos-setup-")
    os.makedirs(work, exist_ok=True)
    log = open(os.path.join(work, "setup.log"), "a")
    log.write(json.dumps(p) + "\n")
    if p["mode"] == "replace":
        boot, data = p["replace"]["boot"], p["replace"]["data"]
    else:
        boot, data = partition(p, work, log)
    say(30, "Copying EncoreOS")
    install_boot(boot, dev, p, source, work)
    say(90, "Saving a record of the installation")
    settings = {}
    if p.get("mac_gb"):
        settings["mac-disk-size"] = str(int(p["mac_gb"]) * 1024)
    if p.get("computer_name"):
        settings["computer-name"] = p["computer_name"]
    keep_record(data, work, settings)
    say(100, "EncoreOS is installed")
    return data


def partition(p: dict, work: str, log) -> tuple[str, str]:
    dev = p["disk"]
    before = entries(dev)
    tbl = table(dev)
    ss = int(tbl.get("sectorsize", 512)) if tbl else 512
    backup = os.path.join(work, "partition-table.gpt")
    if p["mode"] == "free":
        run(["sgdisk", f"--backup={backup}", dev])
        raw = os.path.join(work, "partition-table.raw")
        with open(dev, "rb") as f, open(raw, "wb") as g:
            g.write(f.read(34 * 4096))
        used = {int(n) for n in before}
        nums = [n for n in range(1, 129) if n not in used][:2]
        args = ["sgdisk"]
        for num, new in zip(nums, p["new"]):
            args += [f"-n{num}:{new['start'] // ss}:{new['end'] // ss - 1}",
                     f"-t{num}:{new['type'].upper()}", f"-c{num}:{new['name']}"]
        say(5, "Adding EncoreOS's partitions")
        run(args + [dev])
        after = entries(dev)
        changed = [n for n in before if before[n] != after.get(n)]
        if changed:
            log.write(f"changed entries {changed}: restoring\n")
            run(["sgdisk", f"--load-backup={backup}", dev], check=False)
            raise SetupError("the partition table did not come out as planned; it was put back "
                             "as it was. Nothing else was changed.")
        run(["partx", "-a", dev], check=False)
        boot_num, data_num = nums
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
    say(12, "Preparing the EncoreOS partitions")
    run(["wipefs", "-a", boot])
    run(["wipefs", "-a", data])
    run(["mkfs.vfat", "-F", "32", "-n", "ENCOREOS", boot])
    run(["mkfs.ext4", "-q", "-F", "-L", "ENCOREOS-DATA", data])
    return boot, data


GRUB_TARGETS = {"efi": "x86_64-efi", "bios": "i386-pc"}


def install_boot(boot: str, dev: str, p: dict, source: str, work: str) -> None:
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
        with open(os.path.join(enc, "installed"), "w") as f:
            f.write("EncoreOS installed by EncoreOS Setup\n")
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
        if p["mode"] == "erase" or (p["mode"] == "replace" and not p["uefi"]):
            # BIOS boot code only on a disk that is EncoreOS's alone
            run(["grub-install", "--target=i386-pc", f"--boot-directory={mnt}/boot", dev])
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
                              str(d["free_region"][0]), str(d["free_region"][1])]))
        for q in sorted(d["partitions"], key=lambda q: q.get("start", -1)):
            out.append("\t".join(["part", str(q.get("start", -1)), str(q["size"]), q["kind"],
                                  clean(q["what"] or q["label"] or q["fstype"])]))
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
            print(lines_probe(disks) if "--lines" in argv else json.dumps(disks, indent=1), end="")
        elif argv[0] == "plan" and len(argv) >= 3:
            mac = None
            if "--mac-gb" in argv:
                mac = int(argv[argv.index("--mac-gb") + 1])
            disk = next((d for d in probe() if d["path"] == argv[1]), None)
            if not disk:
                raise SetupError(f"{argv[1]} is not a disk Setup can use")
            out = plan(disk, argv[2], mac)
            if "--name" in argv:
                out["computer_name"] = argv[argv.index("--name") + 1][:63]
            if "--out" in argv:
                # the plan for apply, and its summary for the front end
                with open(argv[argv.index("--out") + 1], "w") as f:
                    json.dump(out, f, indent=1)
                print("summary\t" + clean(out["summary"]))
                for n in out["new"]:
                    print("\t".join(["new", str(n["start"]), str(n["end"] - n["start"]), n["role"]]))
            else:
                print(json.dumps(out, indent=1))
        elif argv[0] == "apply" and len(argv) == 2:
            with open(argv[1]) as f:
                p = json.load(f)
            data = apply(p, disks=probe())
            print(f"done {data}", flush=True)
        else:
            print(__doc__)
            return 2
    except SetupError as e:
        print(f"failed {e}", flush=True)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
