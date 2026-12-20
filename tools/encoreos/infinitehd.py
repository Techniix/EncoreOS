# SPDX-License-Identifier: GPL-2.0-or-later
"""Fetch Infinite HD from Infinite Mac, on the person's request.

Infinite HD is the classic software collection of Infinite Mac
(https://infinitemac.org, Mihai Parparita; code Apache-2.0 at
https://github.com/mihaip/infinite-mac). EncoreOS does not ship it: when
the person turns it on in the EncoreOS control panel, this downloads the
same disk the site uses, from the site, and Mac OS mounts it at its next
start (owner's choice, 2026-12-19).

How Infinite Mac serves it (src/defs/disks.ts, scripts/import-disks.py,
worker/disk.ts in that repository): the disk is a raw HFS image cut into
256 KiB chunks; a manifest module in the site's assets lists each chunk's
name (BLAKE2b, 16 bytes, salt "raw", in hex; empty for an all-zero
chunk), and each chunk is at /Disk/<name>.chunk. The manifest's file
name carries a build hash, so it is found through the site's main script.

The download resumes: chunks already in place (checked against their
names) are not fetched again. Progress goes to status.json next to the
image for encored to report.

    python3 -m encoreos.infinitehd fetch DIR      # DIR/infinite-hd.dsk
    python3 -m encoreos.infinitehd status DIR
"""

from __future__ import annotations

import concurrent.futures
import hashlib
import json
import os
import re
import sys
import time
import urllib.request

SITE = "https://infinitemac.org"
IMAGE = "infinite-hd.dsk"   # no spaces: the session passes it to macrt unquoted
USER_AGENT = "EncoreOS (Infinite HD on request; https://github.com/Techniix/EncoreOS)"
CREDIT = ("Infinite HD is from Infinite Mac by Mihai Parparita (infinitemac.org), "
          "a collection of classic Mac software for Mac OS 7 to 9.")


def _get(url: str, timeout: float = 60) -> bytes:
    req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read()


def chunk_name(data: bytes) -> str:
    """The name Infinite Mac gives a chunk (scripts/import-disks.py)."""
    return hashlib.blake2b(data, digest_size=16, salt=b"raw").hexdigest()


def parse_manifest(js: str) -> dict:
    """The manifest module: name, totalSize, chunk names, chunkSize.

    The module is minified (`var e=`Infinite HD`,t=2097152e3,n=`...`.split(`.`),
    r=262144,i={name:e,totalSize:t,chunks:n,chunkSize:r}`); the values are
    read by what they look like, not by variable names, which change."""
    m = re.search(r"`([0-9a-f.]{1000,})`\.split\(`\.`\)", js)
    if not m:
        raise ValueError("no chunk list in the manifest")
    chunks = m.group(1).split(".")
    sizes = [float(x) for x in re.findall(r"=(\d+(?:\.\d+)?(?:e\d+)?),", js)]
    chunk_size = 262144 if "262144" in js else None
    total = next((int(s) for s in sizes if int(s) >= len(chunks) * 4096 and int(s) != chunk_size), None)
    if not chunk_size or not total:
        raise ValueError("no sizes in the manifest")
    if (total + chunk_size - 1) // chunk_size != len(chunks):
        raise ValueError("the manifest's sizes do not agree")
    return {"name": "Infinite HD", "totalSize": total, "chunkSize": chunk_size, "chunks": chunks}


def find_manifest(site: str = SITE) -> dict:
    """Finds the current manifest through the site's front page and main
    script (its file name carries a build hash)."""
    page = _get(site + "/").decode("utf-8", "replace")
    mains = re.findall(r'src="(/assets/[^"]*main-[^"]*\.js)"', page)
    if not mains:
        raise ValueError("no main script on the site")
    main = _get(site + mains[0]).decode("utf-8", "replace")
    m = re.search(r"import\(`\./(Infinite HD\.dsk-[A-Za-z0-9_-]+\.js)`\)", main)
    if not m:
        raise ValueError("Infinite HD is not listed on the site")
    base = mains[0].rsplit("/", 1)[0]
    js = _get(site + base + "/" + urllib.request.quote(m.group(1))).decode("utf-8", "replace")
    return parse_manifest(js)


def _status(dir_: str, **kw) -> None:
    kw["time"] = int(time.time())
    tmp = os.path.join(dir_, "status.json.tmp")
    with open(tmp, "w") as f:
        json.dump(kw, f)
    os.replace(tmp, os.path.join(dir_, "status.json"))


def read_status(dir_: str) -> dict:
    try:
        with open(os.path.join(dir_, "status.json")) as f:
            return json.load(f)
    except (OSError, ValueError):
        return {"state": "none"}


def fetch(dir_: str, site: str = SITE, workers: int = 4, get=_get, manifest: dict | None = None) -> None:
    os.makedirs(dir_, exist_ok=True)
    _status(dir_, state="starting", done=0, total=0, message="Finding Infinite HD on infinitemac.org")
    man = manifest or find_manifest(site)
    size, cs, chunks = man["totalSize"], man["chunkSize"], man["chunks"]
    path = os.path.join(dir_, IMAGE + ".part")
    final = os.path.join(dir_, IMAGE)
    if os.path.exists(final) and os.path.getsize(final) == size:
        os.replace(final, path)        # check it again against this manifest
    with open(path, "ab"):
        pass
    with open(path, "r+b") as f:
        f.truncate(size)               # sparse: all-zero chunks cost nothing
    want = [i for i, n in enumerate(chunks) if n]
    todo = []
    with open(path, "rb") as f:
        for i in want:
            f.seek(i * cs)
            data = f.read(cs)
            if chunk_name(data) != chunks[i]:
                todo.append(i)
    done = len(want) - len(todo)
    _status(dir_, state="downloading", done=done, total=len(want),
            message=f"Downloading Infinite HD ({len(want) * cs // (1024 * 1024)} MB)")

    def one(i: int) -> tuple[int, bytes]:
        for attempt in range(5):
            try:
                data = get(f"{site}/Disk/{chunks[i]}.chunk")
                if chunk_name(data) == chunks[i]:
                    return i, data
            except OSError:
                pass
            time.sleep(2 ** attempt)
        raise OSError(f"chunk {i} could not be downloaded")

    last = 0.0
    with open(path, "r+b") as f, concurrent.futures.ThreadPoolExecutor(workers) as pool:
        for i, data in pool.map(one, todo):
            f.seek(i * cs)
            f.write(data)
            done += 1
            if time.time() - last > 1:
                last = time.time()
                _status(dir_, state="downloading", done=done, total=len(want),
                        message=f"Downloading Infinite HD: {done * 100 // max(1, len(want))}%")
    os.replace(path, final)
    _status(dir_, state="ready", done=done, total=len(want), message=CREDIT)


def main(argv: list[str]) -> int:
    if len(argv) != 2 or argv[0] not in ("fetch", "status"):
        sys.stderr.write(__doc__)
        return 2
    if argv[0] == "status":
        print(json.dumps(read_status(argv[1])))
        return 0
    try:
        fetch(argv[1])
    except Exception as e:  # reported to the person through status.json
        _status(argv[1], state="failed", done=0, total=0,
                message=f"Infinite HD could not be downloaded: {e}")
        raise
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
