"""Software Library: classic Mac software from the Macintosh Garden, found
and downloaded from inside Mac OS (owner request, 2026-12-19).

The catalogue is Infinite Mac's (infinitemac.org, by Mihai Parparita): the
Macintosh Garden's maintainer gave it a dump of the Garden's catalogue,
which Infinite Mac publishes as a compact index (inside its library
script) and a details file, and it fetches the Garden's files through its
own caching proxy (the Garden blocks direct automated downloads). EncoreOS
reads the same public data, says where it comes from, and downloads one
file at a time, only when the person asks for it. EncoreOS bundles none of
the software.

    python3 -m encoreos.library update            fetch the catalogue (weekly)
    python3 -m encoreos.library search WORDS      "type/id TAB title TAB year TAB systems TAB category"
    python3 -m encoreos.library details type/id   description, systems, files
    python3 -m encoreos.library download type/id FILE   into the Downloads folder

ENCOREOS_LIBRARY (catalogue directory), ENCOREOS_DOWNLOADS (where files
go) and ENCOREOS_LIBRARY_SITE (default https://infinitemac.org) change the
places, for tests.
"""
from __future__ import annotations

import html
import json
import os
import re
import sys
import time
import urllib.parse
import urllib.request

SITE = os.environ.get("ENCOREOS_LIBRARY_SITE", "https://infinitemac.org")
DIR = os.environ.get("ENCOREOS_LIBRARY", "/var/lib/encoreos/library")
DOWNLOADS = os.environ.get("ENCOREOS_DOWNLOADS", "/var/lib/encoreos/Downloads")
AGENT = "EncoreOS (+https://github.com/Techniix/EncoreOS)"
STATUS = os.path.join(DIR, "download.json")

SYSTEMS = {1: "System 1", 6: "System 6", 7: "System 7", 8: "Mac OS 8", 8.5: "Mac OS 8.5",
           9: "Mac OS 9", 10: "Mac OS X"}
ARCH = {0: "68K", 1: "PowerPC", 2: "PowerPC (Carbon)", 3: "x86", 4: "x86", 5: "Windows",
        6: "Windows", 7: "Apple Silicon"}


class LibraryError(Exception):
    pass


def fetch(url: str, timeout: int = 60) -> bytes:
    req = urllib.request.Request(url, headers={"User-Agent": AGENT})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read()


# --- the JavaScript literal holding the index ----------------------------------

def parse_js_literal(s: str, i: int):
    """Parse the JS value at s[i] (objects with bare keys, arrays, numbers
    like 2e3, template/single/double-quoted strings without interpolation,
    true/false/null/void 0). Returns (value, next index)."""
    def ws(i):
        while i < len(s) and s[i] in " \n\r\t":
            i += 1
        return i

    i = ws(i)
    c = s[i]
    if c == "[":
        out = []
        i = ws(i + 1)
        while s[i] != "]":
            if s[i] == ",":            # a hole: [a,,b]
                out.append(None)
                i = ws(i + 1)
                continue
            v, i = parse_js_literal(s, i)
            out.append(v)
            i = ws(i)
            if s[i] == ",":
                i = ws(i + 1)
        return out, i + 1
    if c == "{":
        out = {}
        i = ws(i + 1)
        while s[i] != "}":
            m = re.compile(r'[A-Za-z_$][\w$]*|"(?:[^"\\]|\\.)*"').match(s, i)
            if not m:
                raise LibraryError(f"unexpected key at {i}")
            key = m.group(0).strip('"')
            i = ws(m.end())
            if s[i] != ":":
                raise LibraryError(f"expected ':' at {i}")
            v, i = parse_js_literal(s, i + 1)
            out[key] = v
            i = ws(i)
            if s[i] == ",":
                i = ws(i + 1)
        return out, i + 1
    if c in "`'\"":
        j = i + 1
        buf = []
        while s[j] != c:
            if s[j] == "\\":
                nxt = s[j + 1]
                if nxt == "u":
                    buf.append(chr(int(s[j + 2:j + 6], 16)))
                    j += 6
                    continue
                if nxt == "x":
                    buf.append(chr(int(s[j + 2:j + 4], 16)))
                    j += 4
                    continue
                buf.append({"n": "\n", "t": "\t", "r": "\r", "0": "\0"}.get(nxt, nxt))
                j += 2
                continue
            if c == "`" and s.startswith("${", j):
                raise LibraryError("template interpolation in data")
            buf.append(s[j])
            j += 1
        return "".join(buf), j + 1
    m = re.compile(r"-?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?", re.I).match(s, i)
    if m:
        t = m.group(0)
        v = float(t)
        return (int(v) if v.is_integer() and "." not in t else v), m.end()
    for word, val in (("!0", True), ("!1", False), ("true", True), ("false", False), ("null", None),
                      ("void 0", None)):
        if s.startswith(word, i):
            return val, i + len(word)
    raise LibraryError(f"unexpected {s[i:i + 20]!r} at {i}")


def find_index(script: str) -> tuple[dict, str]:
    """The {apps: [...], games: [...]} index and the details file's path
    in Infinite Mac's library script."""
    m = re.search(r"/assets/[^\"`'\s]*Library-details-[\w-]+\.json", script)
    if not m:
        raise LibraryError("the details file is not named in the library script")
    details = m.group(0)
    i = script.find("{apps:[")
    if i < 0:
        raise LibraryError("the index is not in the library script")
    index, _ = parse_js_literal(script, i)
    if not isinstance(index, dict) or "apps" not in index or "games" not in index:
        raise LibraryError("the index has an unexpected shape")
    return index, details


def find_library_script() -> str:
    """Infinite Mac's page -> main script -> MacLoader -> MacLibraryContents."""
    page = fetch(SITE + "/").decode("utf-8", "replace")
    main = re.search(r'src="(/assets/[^"]*main-[\w-]+\.js)"', page)
    if not main:
        raise LibraryError("Infinite Mac's main script was not found")
    base = main.group(1).rsplit("/", 1)[0]
    s = fetch(SITE + main.group(1)).decode("utf-8", "replace")
    loader = re.search(r"MacLoader-[\w-]+\.js", s)
    if not loader:
        raise LibraryError("Infinite Mac's loader was not found")
    s = fetch(f"{SITE}{base}/{loader.group(0)}").decode("utf-8", "replace")
    lib = re.search(r"MacLibraryContents-[\w-]+\.js", s)
    if not lib:
        raise LibraryError("Infinite Mac's library script was not found")
    return fetch(f"{SITE}{base}/{lib.group(0)}").decode("utf-8", "replace")


def update(force: bool = False) -> None:
    os.makedirs(DIR, exist_ok=True)
    stamp = os.path.join(DIR, "updated")
    if not force and os.path.exists(stamp) and time.time() - os.path.getmtime(stamp) < 7 * 86400:
        return
    index, details = find_index(find_library_script())
    data = fetch(SITE + details, timeout=300)
    json.loads(data)                                        # must be whole
    with open(os.path.join(DIR, "details.json.part"), "wb") as f:
        f.write(data)
    os.replace(os.path.join(DIR, "details.json.part"), os.path.join(DIR, "details.json"))
    with open(os.path.join(DIR, "index.json.part"), "w") as f:
        json.dump(index, f)
    os.replace(os.path.join(DIR, "index.json.part"), os.path.join(DIR, "index.json"))
    with open(stamp, "w") as f:
        f.write(details + "\n")


def load_index() -> dict:
    p = os.path.join(DIR, "index.json")
    if not os.path.exists(p):
        update()
    with open(p) as f:
        return json.load(f)


def f(item: list, k: int):
    """A field of a packed index item (trailing empty fields are left out)."""
    return item[k] if k < len(item) else None


def runs_on_mac_os_9(item: list) -> bool:
    """68K or PowerPC software for System 7 to Mac OS 9 (or unknown)."""
    systems = f(item, 3) or []
    arch = f(item, 4) or []
    if systems and not any(s in (6, 7, 8, 8.5, 9) for s in systems):
        return False
    if arch and not any(a in (0, 1, 2) for a in arch):
        return False
    return True


CATEGORIES = ("3D Rendering & CAD.Action.Adventure.Antivirus.Arcade.Board Game.Books & Multimedia."
              "Business & Productivity.Card & Casino.Clip Art.Compression & Archiving.Contextual Menu "
              "Modules.Control Panels & Extensions.Creative.Database.Development Tools.Drivers & Hardware "
              "Support.Early Childhood.Educational.Emulators.Encryption & Security.FPS.Flight Simulation."
              "Fonts.Game Compilations.Game Editors & Tools.HyperCard.Icons.Imaging & Burning.Interactive "
              "Fiction.Internet & Communications.Lisa.Mac Info & Literature.Music & Sound.Novelties & Fun."
              "Operating Systems.Pinball.Plug-ins.Puzzle.RPG.Racing.Reference.Science & Math.Screen Savers."
              "Simulation.Software Compilations.Sports.Spreadsheet.Strategy.Trivia.Utilities.Video.Visual "
              "Arts & Graphics.Widgets.Word Processing & Publishing.World Builder").split(".")


def search(words: str, limit: int = 80) -> list[str]:
    idx = load_index()
    terms = [w.lower() for w in words.split() if w]
    if not terms:
        return []
    hits = []
    for kind in ("apps", "games"):
        for i, item in enumerate(idx[kind]):
            if not runs_on_mac_os_9(item):
                continue
            title = f(item, 0) or ""
            cats = [CATEGORIES[c] for c in (f(item, 5) or []) if isinstance(c, int) and c < len(CATEGORIES)]
            text = " ".join([title] + (f(item, 1) or []) + (f(item, 6) or [])
                            + cats + [str(f(item, 2) or "")]).lower()
            if all(t in text for t in terms):
                # titles that start with the words first
                rank = 0 if title.lower().startswith(terms[0]) else 1 if terms[0] in title.lower() else 2
                hits.append((rank, title.lower(), kind, i, item, cats))
    hits.sort(key=lambda h: (h[0], h[1]))
    out = []
    for _, _, kind, i, item, cats in hits[:limit]:
        systems = ", ".join(SYSTEMS.get(s, str(s)) for s in (f(item, 3) or []) if s != 10)
        out.append("\t".join([f"{kind}/{i}", clean(f(item, 0) or ""), str(f(item, 2) or ""), systems,
                              cats[0] if cats else ("Game" if kind == "games" else "Application")]))
    return out


def clean(t: str) -> str:
    return t.replace("\t", " ").replace("\n", " ").strip()


def html_to_text(s: str) -> str:
    s = re.sub(r"(?i)<br\s*/?>|</p>|</li>", "\n", s or "")
    s = re.sub(r"<[^>]+>", "", s)
    s = html.unescape(s)
    return re.sub(r"\n{3,}", "\n\n", s).strip()


def item(ref: str) -> tuple[str, int, list, list]:
    kind, _, num = ref.partition("/")
    if kind not in ("apps", "games") or not num.isdigit():
        raise LibraryError("not a library item")
    idx = load_index()
    with open(os.path.join(DIR, "details.json")) as f:
        det = json.load(f)
    i = int(num)
    if i >= len(idx[kind]) or i >= len(det[kind]):
        raise LibraryError("not a library item")
    return kind, i, idx[kind][i], det[kind][i]


def details(ref: str) -> list[str]:
    """title, by, year, systems, architectures, description lines, then
    "file TAB name TAB size" lines."""
    kind, i, ix, d = item(ref)
    out = ["title\t" + clean(f(ix, 0) or ""),
           "by\t" + clean(", ".join((f(ix, 1) or []) + (f(ix, 6) or []))),
           "year\t" + str(f(ix, 2) or ""),
           "systems\t" + ", ".join(SYSTEMS.get(s, str(s)) for s in (f(ix, 3) or [])),
           "architectures\t" + ", ".join(sorted({ARCH.get(a, str(a)) for a in (f(ix, 4) or [])})),
           "page\thttps://macintoshgarden.org/" + (f(d, 0) or "")]
    text = html_to_text(f(d, 2) or "")
    room = 1500                       # the Bridge's replies stay small
    for para in text.split("\n"):
        if para.strip() and room > 0:
            para = clean(para)[:min(room, 900)]   # one Bridge item stays under 1 KB
            room -= len(para)
            out.append("text\t" + para)
    for name, size in (f(d, 1) or {}).items():
        out.append(f"file\t{clean(name)}\t{size}")
    return out


def status(state: str, pct: int = 0, message: str = "", name: str = "") -> None:
    os.makedirs(DIR, exist_ok=True)
    with open(STATUS + ".part", "w") as f:
        json.dump({"state": state, "percent": pct, "message": message, "file": name}, f)
    os.replace(STATUS + ".part", STATUS)


def safe_name(name: str) -> str:
    """A file name for the Downloads folder: no paths, at most 31
    characters as Mac OS 9's HFS allows, the extension kept."""
    name = os.path.basename(name.replace("\\", "/")).strip() or "download"
    name = re.sub(r"[:/\x00-\x1f]", "-", name)
    if len(name) > 31:
        stem, dot, ext = name.rpartition(".")
        ext = ext if dot and len(ext) <= 6 else ""
        name = (stem if dot else name)[:31 - len(ext) - (1 if ext else 0)] + ("." + ext if ext else "")
    return name


def download(ref: str, filename: str) -> str:
    kind, i, ix, d = item(ref)
    files = f(d, 1) or {}
    if filename not in files:
        raise LibraryError("that file is not part of this item")
    url = f"https://old.mac.gdn/{kind}/{urllib.parse.quote(filename)}"
    proxied = f"{SITE}/Library/proxy?url={urllib.parse.quote(url, safe='')}"
    os.makedirs(DOWNLOADS, exist_ok=True)
    dest = os.path.join(DOWNLOADS, safe_name(filename))
    base, n = dest, 2
    while os.path.exists(dest):
        stem, dot, ext = os.path.basename(base).rpartition(".")
        dest = os.path.join(DOWNLOADS, safe_name(f"{stem or ext} {n}{dot}{ext if stem else ''}"))
        n += 1
    status("downloading", 0, f"Downloading {filename}", os.path.basename(dest))
    req = urllib.request.Request(proxied, headers={"User-Agent": AGENT})
    total = int(files[filename] or 0)
    got = 0
    part = dest + ".part"
    try:
        with urllib.request.urlopen(req, timeout=120) as r, open(part, "wb") as out:
            total = int(r.headers.get("Content-Length") or total or 0)
            last = 0.0
            while True:
                chunk = r.read(256 * 1024)
                if not chunk:
                    break
                out.write(chunk)
                got += len(chunk)
                if time.time() - last > 0.5:
                    status("downloading", int(100 * got / total) if total else 0,
                           f"Downloading {filename}", os.path.basename(dest))
                    last = time.time()
        if total and got != total:
            raise LibraryError("the download was cut short")
        os.replace(part, dest)
    except Exception as e:
        try:
            os.unlink(part)
        except OSError:
            pass
        status("failed", 0, f"{filename} could not be downloaded ({e}).", os.path.basename(dest))
        raise
    status("done", 100, f"{os.path.basename(dest)} is in the Downloads disk.", os.path.basename(dest))
    return dest


def main(argv=None) -> int:
    argv = sys.argv[1:] if argv is None else argv
    try:
        if argv[:1] == ["update"]:
            update(force="--force" in argv)
        elif argv[:1] == ["search"] and len(argv) >= 2:
            print("\n".join(search(" ".join(argv[1:]))))
        elif argv[:1] == ["details"] and len(argv) == 2:
            print("\n".join(details(argv[1])))
        elif argv[:1] == ["download"] and len(argv) == 3:
            print(download(argv[1], argv[2]))
        else:
            print(__doc__)
            return 2
    except LibraryError as e:
        print(f"library: {e}", file=sys.stderr)
        return 1
    except OSError as e:
        print(f"library: {e}", file=sys.stderr)
        return 3
    return 0


if __name__ == "__main__":
    sys.exit(main())
