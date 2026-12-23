# SPDX-License-Identifier: GPL-2.0-or-later
"""Restore points: Macintosh HD as it was at an earlier start.

Macintosh HD is one file on EncoreOS's data partition. Between two starts of
Mac OS nobody writes to it, so the session (usr/libexec/encoreos/session)
copies it then: when the person asked for it in Restore Points, and by
itself before a new version of EncoreOS starts Mac OS for the first time.
Only what was ever written is copied (the rest of the file is holes), a few
seconds on an SSD. Where the file system can share blocks (XFS, btrfs) the
kernel does that by itself in copy_file_range.

    DATA/restore/ID.img    the disk, ID is the time it was made
                 ID.rom    the Mac OS ROM file that goes with it
                 ID.json   its name; written last, so a copy that was cut off
                           has none and is thrown away
                 request   what to do at the next start of Mac OS
                 system    the version of EncoreOS that ran last

Going back makes a point of the disk as it is now, without copying: the
file only gets a second name. The earlier disk is copied beside it and takes
its place in one step, so there is a whole Macintosh HD at every moment.

Backups on other disks (backup.py) are listed with the points, as UUID/ID,
and go back in the same way.

    python3 -m encoreos.restore list|ask-make|ask-back ID|cancel|remove ID
    python3 -m encoreos.restore ask-backup /dev/sdb1
    python3 -m encoreos.restore at-start [VERSION]      (the session)
"""

from __future__ import annotations

import ctypes
import json
import os
import re
import sys
import time

from . import backup

DATA = os.environ.get("ENCOREOS_DATA", "/var/lib/encoreos")
KEEP_FREE = 1 << 30             # stays free for EncoreOS itself (updates, logs)
KEEP_AUTO = 2                   # automatic points kept
ID = re.compile(r"\d{8}-\d{6}$")
CHUNK = 8 << 20


class RestoreError(Exception):
    pass


def _p(*parts: str) -> str:
    return os.path.join(DATA, *parts)


def _folder() -> str:
    return _p("restore")


def points() -> list[dict]:
    """The whole points, newest first."""
    out = []
    try:
        names = os.listdir(_folder())
    except OSError:
        return []
    for n in names:
        i, ext = os.path.splitext(n)
        if ext != ".json" or not ID.match(i):
            continue
        try:
            with open(_p("restore", n), encoding="utf-8") as f:
                d = json.load(f)
            d["id"], d["bytes"] = i, os.stat(_p("restore", i + ".img")).st_blocks * 512
        except (OSError, ValueError):
            continue
        out.append(d)
    return sorted(out, key=lambda d: d["id"], reverse=True)


def pieces(fd: int):
    """(start, end) of what was written in a file."""
    # Space that is reserved but was never written counts as data as long as
    # it is in memory from being read (Disk First Aid, a search): forget it
    try:
        os.fsync(fd)
        os.posix_fadvise(fd, 0, 0, os.POSIX_FADV_DONTNEED)
    except OSError:
        pass                                # then the copy is only larger
    size, at = os.fstat(fd).st_size, 0
    while at < size:
        try:
            start = os.lseek(fd, at, os.SEEK_DATA)
        except OSError:                     # nothing more
            return
        at = os.lseek(fd, start, os.SEEK_HOLE)
        yield start, at


def written(path: str) -> int:
    fd = os.open(path, os.O_RDONLY)
    try:
        return sum(b - a for a, b in pieces(fd))
    finally:
        os.close(fd)


def free() -> int:
    s = os.statvfs(DATA)
    return s.f_bavail * s.f_frsize


def copy(src: str, dst: str, progress=lambda pct: None) -> None:
    """A copy with the same holes, on the disk when this returns."""
    total, done = max(1, written(src)), 0
    a = os.open(src, os.O_RDONLY)
    try:
        b = os.open(dst, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
        try:
            os.ftruncate(b, os.fstat(a).st_size)
            for start, end in pieces(a):
                at = start
                while at < end:
                    n = min(CHUNK, end - at)
                    try:
                        n = os.copy_file_range(a, b, n, at, at)
                    except OSError:
                        n = os.pwrite(b, os.pread(a, n, at), at)
                    if not n:
                        raise RestoreError("The disk could not be read")
                    at += n
                    done += n
                    progress(min(99, done * 100 // total))
            os.fsync(b)
        finally:
            os.close(b)
    finally:
        os.close(a)


def _sync_folder(path: str) -> None:
    fd = os.open(path, os.O_RDONLY | os.O_DIRECTORY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)


def _write(path: str, text: str) -> None:
    with open(path + ".new", "w", encoding="utf-8") as f:
        f.write(text)
        f.flush()
        os.fsync(f.fileno())
    os.replace(path + ".new", path)


def _drop(i: str) -> None:
    for ext in (".json", ".img", ".rom"):   # the name first: then it is no point any more
        try:
            os.unlink(_p("restore", i + ext))
        except FileNotFoundError:
            pass


def tidy() -> None:
    """What a cut-off copy left behind goes."""
    whole = {p["id"] for p in points()}
    try:
        names = os.listdir(_folder())
    except OSError:
        return
    for n in names:
        i, ext = os.path.splitext(n)
        if ext in (".img", ".rom", ".json", ".new", ".part") and i.split(".")[0] not in whole:
            os.unlink(_p("restore", n))
    for n in ("macos.img.part", "macos-rom.bin.new"):
        try:
            os.unlink(_p(n))
        except FileNotFoundError:
            pass


def backups() -> list[dict]:
    """On the disks encored names in ENCOREOS_PC_DISKS (device TAB name)."""
    lines = os.environ.get("ENCOREOS_PC_DISKS", "").splitlines()
    return backup.found(dict(line.split("\t", 1) for line in lines if "\t" in line))


def remove(i: str) -> None:
    if backup.WHOLE_ID.match(i):
        return backup.remove(i)
    if i not in {p["id"] for p in points()}:
        raise RestoreError("There is no such restore point")
    _drop(i)


def _new_id() -> str:
    """The time, but always after the newest point, also when the clock was
    set back (summer time)."""
    newest = max((p["id"] for p in points()), default="")
    i = time.strftime("%Y%m%d-%H%M%S")
    if i > newest and not os.path.exists(_p("restore", i + ".img")):
        return i
    t = time.mktime(time.strptime(newest or i, "%Y%m%d-%H%M%S"))
    while i <= newest or os.path.exists(_p("restore", i + ".img")):
        t += 1
        i = time.strftime("%Y%m%d-%H%M%S", time.localtime(t))
    return i


def _name(i: str, name: str, kind: str) -> None:
    _write(_p("restore", i + ".json"), json.dumps({"name": name, "kind": kind, "made": int(time.time())}))
    _sync_folder(_folder())


def _make_room(need: int, keep: str = "") -> bool:
    """Room for need more bytes, giving up the oldest automatic points."""
    for p in reversed([p for p in points() if p["kind"] == "auto" and p["id"] != keep]):
        if free() - need >= KEEP_FREE:
            break
        _drop(p["id"])
    return free() - need >= KEEP_FREE


def make(name: str, kind: str = "asked", progress=lambda pct: None) -> str:
    disk = _p("macos.img")
    os.makedirs(_folder(), mode=0o700, exist_ok=True)
    tidy()
    need = written(disk)
    if not _make_room(need):
        raise RestoreError(f"There is not enough room: Macintosh HD needs {_size(need)}, "
                           f"and {_size(max(0, free() - KEEP_FREE))} are free")
    i = _new_id()
    try:
        copy(disk, _p("restore", i + ".img"), progress)
        if os.path.exists(_p("macos-rom.bin")):
            copy(_p("macos-rom.bin"), _p("restore", i + ".rom"))
        _name(i, name, kind)
    except (OSError, RestoreError) as e:
        _drop(i)
        raise RestoreError(str(e)) from e
    autos = [p for p in points() if p["kind"] == "auto"]
    for p in autos[KEEP_AUTO:]:
        _drop(p["id"])
    return i


def _release_unwritten(path: str) -> None:
    """Space that was reserved for the disk but never written goes back: the
    disk in use now has its own."""
    libc = ctypes.CDLL(None, use_errno=True)
    fd = os.open(path, os.O_RDWR)
    try:
        size, at = os.fstat(fd).st_size, 0
        for start, end in [*pieces(fd), (size, size)]:
            if start > at:                  # FALLOC_FL_KEEP_SIZE | FALLOC_FL_PUNCH_HOLE
                libc.fallocate(fd, 3, ctypes.c_long(at), ctypes.c_long(start - at))
            at = end
    finally:
        os.close(fd)


def back(i: str, progress=lambda pct: None) -> None:
    outside = bool(backup.WHOLE_ID.match(i))
    if not outside and i not in {p["id"] for p in points()}:
        raise RestoreError("There is no such restore point")
    disk, part = _p("macos.img"), _p("macos.img.part")
    os.makedirs(_folder(), mode=0o700, exist_ok=True)
    tidy()
    need = backup.used(i) if outside else written(_p("restore", i + ".img"))
    if not _make_room(need, keep=i):
        raise RestoreError(f"There is not enough room: {_size(need)} are needed")
    new_rom = _p("macos-rom.bin.new")
    if outside:
        backup.back(i, part, new_rom, progress)
    else:
        copy(_p("restore", i + ".img"), part, progress)
        if os.path.exists(_p("restore", i + ".rom")):
            copy(_p("restore", i + ".rom"), new_rom)
    now = _new_id()
    os.link(disk, _p("restore", now + ".img"))
    if os.path.exists(_p("macos-rom.bin")):
        copy(_p("macos-rom.bin"), _p("restore", now + ".rom"))
    _name(now, "Before going back", "asked")
    os.replace(part, disk)
    if os.path.exists(new_rom):
        os.replace(new_rom, _p("macos-rom.bin"))
    _sync_folder(DATA)
    _release_unwritten(_p("restore", now + ".img"))
    # and the disk in use is reserved in full again, as the session made it
    fd = os.open(disk, os.O_RDWR)
    try:
        os.posix_fallocate(fd, 0, os.fstat(fd).st_size)
    except OSError:
        pass                                # it grows as it is written
    finally:
        os.close(fd)


def ask(what: str, i: str = "") -> None:
    if what == "back" and backup.WHOLE_ID.match(i):
        need = backup.used(i)
        auto = sum(p["bytes"] for p in points() if p["kind"] == "auto")
        if free() + auto - need < KEEP_FREE:
            raise RestoreError(f"There is not enough room on EncoreOS's part of the disk: this backup needs {_size(need)}.")
    elif what == "back" and i not in {p["id"] for p in points()}:
        raise RestoreError("There is no such restore point")
    if what == "backup":
        i = backup.ready(i, written(_p("macos.img")))
    if what == "make":
        need = written(_p("macos.img"))
        auto = sum(p["bytes"] for p in points() if p["kind"] == "auto")
        if free() + auto - need < KEEP_FREE:
            raise RestoreError(f"There is not enough room on EncoreOS's part of the disk: Macintosh HD needs {_size(need)}, "
                               f"and {_size(max(0, free() - KEEP_FREE))} are free.")
    os.makedirs(_folder(), mode=0o700, exist_ok=True)
    _write(_p("restore/request"), f"{what} {i}".strip() + "\n")


def cancel() -> None:
    try:
        os.unlink(_p("restore/request"))
    except FileNotFoundError:
        pass


def asked() -> list[str]:
    try:
        with open(_p("restore/request"), encoding="utf-8") as f:
            return f.read().split()
    except OSError:
        return []


def at_start(version: str = "", auto: bool = True, progress=lambda pct: None, say=lambda text: None) -> None:
    """What the session does just before it starts Mac OS."""
    req = asked()
    cancel()                                # once, whatever comes of it
    if not os.path.exists(_p("macos.img")):
        return
    seen = _p("restore/system")
    try:
        with open(seen, encoding="utf-8") as f:
            last = f.read().strip()
    except OSError:
        last = ""
    if req[:1] == ["back"] and len(req) == 2:
        say("Putting Macintosh HD back as it was...")
        back(req[1], progress)
    elif req[:1] == ["backup"] and len(req) == 2:
        say("Backing up Macintosh HD...")
        backup.make(req[1], _p("macos.img"), _p("macos-rom.bin"), pieces, progress)
    elif req == ["make"]:
        say("Saving a restore point of Macintosh HD...")
        make("Saved by you", "asked", progress)
    elif auto and version and version != last:
        said: list[bool] = []

        def begun(pct: int) -> None:        # no box for one that has no room
            if not said:
                said.append(True)
                say("Saving a restore point of Macintosh HD...")
            progress(pct)
        try:
            make(f"Before EncoreOS {version}" if last else "First restore point", "auto", begun)
        except RestoreError as e:           # nobody asked: go on without
            print(f"restore: {e}", file=sys.stderr)
    if version and version != last:
        os.makedirs(_folder(), mode=0o700, exist_ok=True)
        _write(seen, version + "\n")


def _size(n: int) -> str:
    return f"{n / (1 << 30):.1f} GB" if n >= 1 << 30 else f"{max(1, n >> 20)} MB"


def main(argv: list[str]) -> int:
    try:
        if argv[:1] == ["list"]:
            req = asked()
            print("\t".join(["request", *req]))
            for p in sorted(points() + backups(), key=lambda p: p["made"], reverse=True):
                when = time.strftime("%Y-%m-%d %H:%M", time.localtime(p["made"]))
                print("\t".join(["point", p["id"], when, _size(p["bytes"]), p["name"]]))
        elif argv == ["ask-make"]:
            ask("make")
        elif argv[:1] == ["ask-back"] and len(argv) == 2:
            ask("back", argv[1])
        elif argv[:1] == ["ask-backup"] and len(argv) == 2:
            ask("backup", argv[1])
        elif argv == ["cancel"]:
            cancel()
        elif argv[:1] == ["remove"] and len(argv) == 2:
            remove(argv[1])
        elif argv[:1] == ["at-start"]:
            last = -1

            def show(pct: int) -> None:
                nonlocal last
                if pct != last:
                    last = pct
                    print(pct, flush=True)

            at_start(argv[1] if len(argv) > 1 else "", os.environ.get("ENCOREOS_RESTORE_AUTO", "1") != "0",
                     show, lambda text: print(text, flush=True))
        else:
            print(__doc__, file=sys.stderr)
            return 2
    except (RestoreError, backup.BackupError, OSError) as e:
        print(f"{e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
