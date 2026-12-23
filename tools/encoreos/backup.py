# SPDX-License-Identifier: GPL-2.0-or-later
"""Backups of Macintosh HD on another disk (a USB disk or stick).

Restore points (restore.py) are on the same disk as Macintosh HD, so they
do not help when that disk breaks or the PC is another one. A backup is
the same thing in a form every PC file system can hold: FAT has no files
over 4 GB, and FAT and exFAT have no holes. So the written parts of the
disk are kept in pieces of 4 MB, compressed one by one, in files of at
most 1 GB, with a list of where each piece goes:

    DISK/EncoreOS Backups/20261223-140501/disk.000, disk.001, ...
                                          rom.bin       the Mac OS ROM file
                                          index.json    written last

A folder without its index is a backup that was cut off. Every piece has a
checksum: the backup is read again from the disk when it is written, and
checked once more before it replaces Macintosh HD.

The disk is known by its file system's UUID, so that it is found again
after a restart, whatever the kernel calls it then.
"""

from __future__ import annotations

import contextlib
import json
import os
import re
import shutil
import subprocess
import time
import zlib

FOLDER = "EncoreOS Backups"
PIECE = 4 << 20
FILE = 1 << 30
SPARE = 32 << 20                # stays free on the disk (its own tables, the index)
MOUNTS = os.environ.get("ENCOREOS_MOUNTS", "/proc/mounts")
BY_UUID = os.environ.get("ENCOREOS_BY_UUID", "/dev/disk/by-uuid")
ID = re.compile(r"\d{8}-\d{6}$")
WHOLE_ID = re.compile(r"([0-9A-Za-z-]{4,40})/(\d{8}-\d{6})$")


class BackupError(Exception):
    pass


def _mounted() -> list[tuple[str, str, bool]]:
    """(device, where, writable) of the PC's disks encored has mounted."""
    out = []
    try:
        with open(MOUNTS, encoding="utf-8", errors="replace") as f:
            for line in f:
                p = line.split()
                if len(p) > 3 and p[0].startswith("/dev/"):
                    where = re.sub(r"\\([0-7]{3})", lambda m: chr(int(m.group(1), 8)), p[1])
                    out.append((p[0], where, "rw" in p[3].split(",")))
    except OSError:
        pass
    return out


def uuid_of(dev: str) -> str:
    """The UUID of the file system on a device ("" if it has none)."""
    try:
        for u in os.listdir(BY_UUID):
            if os.path.realpath(os.path.join(BY_UUID, u)) == os.path.realpath(dev):
                return u
    except OSError:
        pass
    return ""


@contextlib.contextmanager
def disk(uuid: str, write: bool = False):
    """Where the disk with this UUID is mounted; mounted for the moment when
    nobody has done it."""
    dev = os.path.realpath(os.path.join(BY_UUID, uuid))
    if not uuid or not os.path.exists(dev):
        raise BackupError("The disk with the backup is not connected" if not write else
                          "The disk for the backup is not connected")
    for d, where, rw in _mounted():
        if os.path.realpath(d) == dev and (rw or not write):
            yield where
            return
    where = "/run/encoreos-backup"
    os.makedirs(where, exist_ok=True)
    r = subprocess.run(["mount", "-o", "rw" if write else "ro", dev, where], capture_output=True, text=True)
    if r.returncode:
        raise BackupError("The disk could not be opened")
    try:
        yield where
    finally:
        subprocess.run(["umount", where], capture_output=True)


def _index(folder: str) -> dict:
    with open(os.path.join(folder, "index.json"), encoding="utf-8") as f:
        d = json.load(f)
    if d.get("format") != 1:
        raise BackupError("This backup was made by a newer version of EncoreOS")
    return d


def found(names: dict[str, str]) -> list[dict]:
    """The backups on the PC's disks that are mounted; names: device to the
    name Mac OS shows it under."""
    out = []
    for dev, where, rw in _mounted():
        name = names.get(dev)
        root = os.path.join(where, FOLDER)
        if not name or not os.path.isdir(root):
            continue
        uuid = uuid_of(dev)
        for i in os.listdir(root):
            if not uuid or not ID.match(i):
                continue
            try:
                d = _index(os.path.join(root, i))
                out.append({"id": f"{uuid}/{i}", "made": int(d["made"]), "bytes": int(d["stored"]),
                            "name": f"Backup on {name}", "kind": "backup"})
            except (OSError, ValueError, KeyError, TypeError, BackupError):
                continue
    return out


def ready(dev: str, need: int) -> str:
    """The UUID of a disk that can take a backup of this many bytes."""
    where = next((w for d, w, rw in _mounted() if os.path.realpath(d) == os.path.realpath(dev) and rw), "")
    uuid = uuid_of(dev)
    if not where or not uuid:
        raise BackupError("EncoreOS cannot write to this disk")
    s = os.statvfs(where)
    if s.f_bavail * s.f_frsize < need + SPARE:
        raise BackupError(f"There is not enough room on this disk: Macintosh HD needs up to {_size(need + SPARE)}, "
                          f"and {_size(s.f_bavail * s.f_frsize)} are free.")
    return uuid


def _forget(f) -> None:
    f.flush()
    os.fsync(f.fileno())
    os.posix_fadvise(f.fileno(), 0, 0, os.POSIX_FADV_DONTNEED)


def _tidy(root: str) -> None:
    """Backups that were cut off go."""
    for i in os.listdir(root):
        p = os.path.join(root, i)
        if ID.match(i) and os.path.isdir(p) and not os.path.exists(os.path.join(p, "index.json")):
            shutil.rmtree(p, ignore_errors=True)


def make(uuid: str, image: str, rom: str, pieces, progress=lambda pct: None) -> str:
    """Backs up the image; pieces(fd) gives the written parts of it."""
    with disk(uuid, write=True) as where:
        root = os.path.join(where, FOLDER)
        os.makedirs(root, exist_ok=True)
        _tidy(root)
        made = int(time.time())
        i = time.strftime("%Y%m%d-%H%M%S", time.localtime(made))
        folder = os.path.join(root, i)
        os.mkdir(folder)
        out = None
        try:
            fd = os.open(image, os.O_RDONLY)
            index: list[list[int]] = []
            n = at = stored = done = 0
            try:
                parts = list(pieces(fd))
                total = 2 * max(1, sum(b - a for a, b in parts))
                out = open(os.path.join(folder, "disk.000"), "wb")
                for start, end in parts:
                    while start < end:
                        raw = os.pread(fd, min(PIECE, end - start), start)
                        if not raw:
                            raise BackupError("Macintosh HD could not be read")
                        data = zlib.compress(raw, 1)
                        if len(data) >= len(raw):
                            data = raw                      # as long as the piece: not compressed
                        if at + len(data) > FILE:
                            _forget(out)
                            out.close()
                            n, at = n + 1, 0
                            out = open(os.path.join(folder, f"disk.{n:03d}"), "wb")
                        out.write(data)
                        index.append([start, len(raw), n, at, len(data), zlib.crc32(data)])
                        start, at, stored, done = start + len(raw), at + len(data), stored + len(data), done + len(raw)
                        progress(min(99, done * 100 // total))
                _forget(out)
                out.close()
                size = os.fstat(fd).st_size
            finally:
                os.close(fd)
            for off, raw, data in _read(folder, index):     # what the disk really has
                done += raw
                progress(min(99, done * 100 // total))
            if os.path.exists(rom):
                shutil.copyfile(rom, os.path.join(folder, "rom.bin"))
                with open(os.path.join(folder, "rom.bin"), "rb") as f:
                    os.fsync(f.fileno())
            path = os.path.join(folder, "index.json")
            with open(path + ".new", "w", encoding="utf-8") as f:
                json.dump({"format": 1, "made": made, "size": size, "used": sum(p[1] for p in index),
                           "stored": stored, "rom": os.path.exists(rom), "pieces": index}, f, separators=(",", ":"))
                f.flush()
                os.fsync(f.fileno())
            os.replace(path + ".new", path)
            os.sync()
        except BaseException as e:
            if out:
                with contextlib.suppress(OSError):
                    out.close()
            shutil.rmtree(folder, ignore_errors=True)
            if isinstance(e, OSError):
                raise BackupError("The disk is full" if e.errno == 28 else "The disk could not be written") from e
            raise
        return i


def _read(folder: str, index: list[list[int]]):
    """(place, length, data) of every piece, checked; data as it is stored."""
    n, f = -1, None
    try:
        for off, raw, file, at, length, crc in index:
            if file != n:
                if f:
                    f.close()
                f, n = open(os.path.join(folder, f"disk.{file:03d}"), "rb"), file
            f.seek(at)
            data = f.read(length)
            if len(data) != length or zlib.crc32(data) != crc:
                raise BackupError("The backup is damaged")
            yield off, raw, data
    finally:
        if f:
            f.close()


def used(i: str) -> int:
    m = WHOLE_ID.match(i)
    if not m:
        raise BackupError("There is no such backup")
    with disk(m.group(1)) as where:
        try:
            return int(_index(os.path.join(where, FOLDER, m.group(2)))["used"])
        except (OSError, ValueError, KeyError) as e:
            raise BackupError("There is no such backup") from e


def back(i: str, image: str, rom: str, progress=lambda pct: None) -> None:
    """Writes the backup's disk to image (a new file) and its ROM to rom."""
    m = WHOLE_ID.match(i)
    if not m:
        raise BackupError("There is no such backup")
    with disk(m.group(1)) as where:
        folder = os.path.join(where, FOLDER, m.group(2))
        try:
            d = _index(folder)
            total, done = max(1, d["used"]), 0
            fd = os.open(image, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
            try:
                os.ftruncate(fd, d["size"])
                for off, raw, data in _read(folder, d["pieces"]):
                    if len(data) != raw:
                        data = zlib.decompress(data)
                    if len(data) != raw or off + raw > d["size"]:
                        raise BackupError("The backup is damaged")
                    while data:
                        n = os.pwrite(fd, data, off)
                        off, data = off + n, data[n:]
                    done += raw
                    progress(min(99, done * 100 // total))
                os.fsync(fd)
            finally:
                os.close(fd)
            if d.get("rom"):
                shutil.copyfile(os.path.join(folder, "rom.bin"), rom)
        except (OSError, ValueError, KeyError, zlib.error, BackupError) as e:
            for p in (image, rom):
                with contextlib.suppress(OSError):
                    os.unlink(p)
            if isinstance(e, BackupError):
                raise
            raise BackupError("There is not enough room" if getattr(e, "errno", 0) == 28 else
                              "The backup could not be read") from e


def remove(i: str) -> None:
    m = WHOLE_ID.match(i)
    if not m:
        raise BackupError("There is no such backup")
    with disk(m.group(1), write=True) as where:
        folder = os.path.join(where, FOLDER, m.group(2))
        if not os.path.isdir(folder):
            raise BackupError("There is no such backup")
        with contextlib.suppress(FileNotFoundError):
            os.unlink(os.path.join(folder, "index.json"))   # first: then it is no backup any more
        shutil.rmtree(folder)


def _size(n: int) -> str:
    return f"{n / (1 << 30):.1f} GB" if n >= 1 << 30 else f"{max(1, n >> 20)} MB"
