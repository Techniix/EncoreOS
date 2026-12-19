"""Read and drive a running Mac OS 9 VM's screen over QMP.

The guest's screen is captured with QMP ``screendump`` and read with
Tesseract OCR (upscaled three times: Mac OS 9's 9- and 12-point system
fonts are too small for OCR at their real size). Input goes through QMP
``input-send-event`` to the virtio tablet and keyboard.

Used to script Apple's installer (``install.py``). Nothing read from the
screen is stored: screenshots live in a temporary folder.
"""

from __future__ import annotations

import re
import shutil
import subprocess
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path

from .qemu import QMP

SCREEN_W, SCREEN_H = 1024, 768
OCR_SCALE = 3


@dataclass
class Word:
    text: str
    x0: float
    y0: float
    x1: float
    y1: float

    @property
    def cy(self) -> float:
        return (self.y0 + self.y1) / 2


def norm(text: str) -> str:
    """Compare words loosely: case, punctuation and the 0/O confusion
    Tesseract makes in Charcoal ("Mac 0S") are ignored."""
    return re.sub(r"[^a-z0-9]", "", text.lower().replace("0", "o"))


def find(phrase: str, words: list[Word], line_tolerance: float = 4) -> tuple[float, float] | None:
    """Left edge (x) and middle (y) of the first run of consecutive words
    matching ``phrase`` on one line, or None. The left edge is used because
    OCR sometimes splits or merges the last word of a phrase."""
    want = [norm(t) for t in phrase.split()]
    want = [t for t in want if t]
    if not want:
        return None
    for i in range(len(words) - len(want) + 1):
        run = words[i:i + len(want)]
        if all(norm(w.text) == t for w, t in zip(run, want)) and \
                all(abs(w.cy - run[0].cy) <= line_tolerance for w in run):
            return (run[0].x0, run[0].cy)
    return None


def parse_tsv(tsv: str, scale: float = OCR_SCALE, min_conf: float = 30) -> list[Word]:
    """Words from Tesseract's TSV output, in screen coordinates."""
    words = []
    for line in tsv.splitlines()[1:]:
        f = line.split("\t")
        if len(f) < 12 or not f[11].strip():
            continue
        try:
            conf = float(f[10])
            left, top, width, height = (int(v) for v in f[6:10])
        except ValueError:
            continue
        if conf < min_conf:
            continue
        words.append(Word(f[11].strip(), left / scale, top / scale,
                          (left + width) / scale, (top + height) / scale))
    return words


class Screen:
    """Screenshots, OCR and input for one VM."""

    def __init__(self, qmp: QMP):
        if shutil.which("tesseract") is None:
            raise RuntimeError("tesseract (OCR) is needed to drive the installer")
        self.qmp = qmp
        self.tmp = Path(tempfile.mkdtemp(prefix="encoreos-screen-"))
        # the guest's screen size, from the last screenshot (the EncoreOS
        # session runs Mac OS at the monitor's size, not only 1024x768)
        self.w, self.h = SCREEN_W, SCREEN_H

    def close(self) -> None:
        shutil.rmtree(self.tmp, ignore_errors=True)

    def words(self) -> list[Word]:
        from PIL import Image

        ppm = self.tmp / "screen.ppm"
        ppm.unlink(missing_ok=True)
        self.qmp.command("screendump", filename=str(ppm))
        for _ in range(50):
            if ppm.exists() and ppm.stat().st_size > 0:
                break
            time.sleep(0.1)
        time.sleep(0.3)
        im = Image.open(ppm).convert("L")
        self.w, self.h = im.width, im.height
        im = im.resize((im.width * OCR_SCALE, im.height * OCR_SCALE), Image.LANCZOS)
        big = self.tmp / "screen3.png"
        im.save(big)
        out = subprocess.run(["tesseract", str(big), "-", "--psm", "11", "tsv"],
                             capture_output=True, text=True, check=False).stdout
        return parse_tsv(out)

    def text(self) -> str:
        return " ".join(w.text for w in self.words())

    def wait_for(self, *phrases: str, timeout: float = 120, every: float = 3) -> tuple[str, tuple[float, float]]:
        """Wait until one of ``phrases`` is on screen; return it and where."""
        deadline = time.monotonic() + timeout
        while True:
            words = self.words()
            for phrase in phrases:
                pos = find(phrase, words)
                if pos is not None:
                    return phrase, pos
            if time.monotonic() > deadline:
                seen = " ".join(w.text for w in words)[-300:]
                raise TimeoutError(f"none of {phrases!r} appeared; screen shows: {seen}")
            time.sleep(every)

    # ---- input ----

    def _ev(self, events: list[dict]) -> None:
        r = self.qmp.command("input-send-event", events=events)
        if "error" in r:
            raise RuntimeError(f"input-send-event: {r['error']}")

    def move(self, x: float, y: float) -> None:
        self._ev([{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / self.w)}},
                  {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / self.h)}}])

    def click(self, x: float, y: float, count: int = 1) -> None:
        self.move(x, y)
        time.sleep(0.2)
        for _ in range(count):
            for down in (True, False):
                self._ev([{"type": "btn", "data": {"down": down, "button": "left"}}])
                time.sleep(0.08)

    def key(self, *keys: str) -> None:
        """Press keys together (QEMU qcodes, e.g. "ret", "meta_l", "q")."""
        for k in keys:
            self._ev([{"type": "key", "data": {"down": True, "key": {"type": "qcode", "data": k}}}])
            time.sleep(0.04)
        for k in reversed(keys):
            self._ev([{"type": "key", "data": {"down": False, "key": {"type": "qcode", "data": k}}}])
            time.sleep(0.04)
        time.sleep(0.3)
