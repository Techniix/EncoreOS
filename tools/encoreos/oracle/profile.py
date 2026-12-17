"""Profiling reports for oracle and macrt sessions (``encoreos profile``).

One command gives the numbers every optimisation round needs (rule 7:
measured gains, host CPU time included), in a form that can be diffed
between commits:

* host CPU time and wake-ups (context switches) per QEMU thread, from
  ``/proc``, over a measured window;
* optionally the top host symbols from ``perf record`` for that window;
* benchmark results that guest apps write to the Results volume
  (lines of the form ``name  value unit ...``, as ``cpubench`` and
  ``fpbench`` print).

Output: ``profile.json`` (machine-readable) and ``profile.md``.
"""

from __future__ import annotations

import json
import os
import re
import shutil
import signal
import subprocess
import threading
import time
from dataclasses import asdict, dataclass, field
from pathlib import Path


@dataclass
class ThreadStat:
    tid: int
    name: str
    cpu_s: float          # user + system time
    switches: int         # voluntary + involuntary context switches


@dataclass
class Window:
    seconds: float = 0.0
    threads: list[dict] = field(default_factory=list)   # per-thread deltas
    cpu_percent: float = 0.0                              # of one core, whole process


@dataclass
class Profile:
    label: str
    qemu: str
    machine: str
    window: Window
    perf_top: list[dict] = field(default_factory=list)   # {"percent", "symbol"}
    benchmarks: dict[str, dict] = field(default_factory=dict)  # file -> {name: value}
    notes: list[str] = field(default_factory=list)


# --------------------------------------------------------------- /proc

def parse_stat(text: str, clk_tck: int) -> tuple[str, float]:
    """(comm, cpu seconds) from a /proc/<pid>/task/<tid>/stat line. The comm
    field may contain spaces and parentheses, so split at the last ')'."""
    head, _, rest = text.rpartition(")")
    comm = head.split("(", 1)[1]
    fields = rest.split()
    utime, stime = int(fields[11]), int(fields[12])
    return comm, (utime + stime) / clk_tck


def parse_switches(status: str) -> int:
    total = 0
    for key in ("voluntary_ctxt_switches:", "nonvoluntary_ctxt_switches:"):
        m = re.search(r"^" + key + r"\s+(\d+)", status, re.M)
        if m:
            total += int(m.group(1))
    return total


def sample_threads(pid: int, proc: Path = Path("/proc")) -> dict[int, ThreadStat]:
    clk = os.sysconf("SC_CLK_TCK")
    out: dict[int, ThreadStat] = {}
    for task in (proc / str(pid) / "task").iterdir():
        try:
            name, cpu = parse_stat((task / "stat").read_text(), clk)
            sw = parse_switches((task / "status").read_text())
        except (OSError, IndexError, ValueError):
            continue                      # thread exited while reading
        out[int(task.name)] = ThreadStat(int(task.name), name, cpu, sw)
    return out


def window_delta(a: dict[int, ThreadStat], b: dict[int, ThreadStat],
                 seconds: float) -> Window:
    threads = []
    total = 0.0
    for tid, end in b.items():
        start = a.get(tid)
        cpu = end.cpu_s - (start.cpu_s if start else 0.0)
        sw = end.switches - (start.switches if start else 0)
        total += cpu
        threads.append({"tid": tid, "name": end.name,
                        "cpu_percent": round(100 * cpu / seconds, 1) if seconds else 0.0,
                        "wakeups_per_s": round(sw / seconds, 1) if seconds else 0.0})
    threads.sort(key=lambda t: -t["cpu_percent"])
    return Window(seconds=round(seconds, 2), threads=threads,
                  cpu_percent=round(100 * total / seconds, 1) if seconds else 0.0)


# --------------------------------------------------------------- perf

def _works(perf: str) -> bool:
    try:
        return subprocess.run([perf, "--version"], capture_output=True,
                              timeout=10).returncode == 0
    except OSError:
        return False


def find_perf() -> str | None:
    """ENCOREOS_PERF, else a working ``perf`` on PATH, else the newest
    versioned binary Ubuntu installs (its ``perf`` wrapper refuses to run
    when the kernel doesn't match the installed tools, as in containers)."""
    env = os.environ.get("ENCOREOS_PERF")
    if env:
        return env
    cands = [shutil.which("perf")] + \
        [str(p) for p in sorted(Path("/usr/lib").glob("linux-tools*/perf"), reverse=True)] + \
        [str(p) for p in sorted(Path("/usr/lib/linux-tools").glob("*/perf"), reverse=True)]
    for c in cands:
        if c and _works(c):
            return c
    return None


def parse_perf_report(text: str, top: int = 25) -> list[dict]:
    """Top entries of ``perf report --stdio --no-children --sort sym``."""
    rows = []
    for line in text.splitlines():
        m = re.match(r"\s+([\d.]+)%\s+\[([.k])\]\s+(.+?)\s*$", line)
        if m:
            rows.append({"percent": float(m.group(1)),
                         "kernel": m.group(2) == "k",
                         "symbol": m.group(3)})
            if len(rows) >= top:
                break
    return rows


class PerfRecorder:
    def __init__(self, perf: str, pid: int, out: Path, freq: int = 499):
        self.out = out
        self.perf = perf
        self.proc = subprocess.Popen(
            [perf, "record", "-q", "-F", str(freq), "-p", str(pid), "-o", str(out)],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def stop(self, top: int = 25) -> list[dict]:
        self.proc.send_signal(signal.SIGINT)
        try:
            self.proc.wait(timeout=60)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            return []
        rep = subprocess.run(
            [self.perf, "report", "-i", str(self.out), "--no-children",
             "--stdio", "--sort", "sym"],
            capture_output=True, text=True)
        return parse_perf_report(rep.stdout, top)


# --------------------------------------------------------------- benchmarks

_BENCH = re.compile(r"^(\w[\w.-]*)\s+(-?[\d.]+)\s+(\S+)")


def parse_benchmarks(text: str) -> dict[str, dict]:
    """``name value unit ...`` lines, e.g. ``xfrag  59.17 Mops/s (0.169 s)``."""
    out = {}
    for line in text.splitlines():
        m = _BENCH.match(line.strip())
        if m:
            out[m.group(1)] = {"value": float(m.group(2)), "unit": m.group(3)}
    return out


# --------------------------------------------------------------- sessions

class Monitor:
    """Samples a running QEMU process: call ``begin(pid)`` when the measured
    window starts and ``end()`` when it ends."""

    def __init__(self, perf: str | None, perf_data: Path | None):
        self.perf = perf
        self.perf_data = perf_data
        self.perf_top: list[dict] = []
        self.window = Window()
        self._rec: PerfRecorder | None = None
        self._a: dict[int, ThreadStat] = {}
        self._t0 = 0.0
        self._pid = 0
        self._lock = threading.Lock()

    def begin(self, pid: int) -> None:
        with self._lock:
            self._pid = pid
            self._a = sample_threads(pid)
            self._t0 = time.monotonic()
            if self.perf and self.perf_data:
                self._rec = PerfRecorder(self.perf, pid, self.perf_data)

    def end(self) -> None:
        with self._lock:
            if not self._pid:
                return
            b = sample_threads(self._pid)
            self.window = window_delta(self._a, b, time.monotonic() - self._t0)
            if self._rec:
                self.perf_top = self._rec.stop()
            self._pid = 0


def to_markdown(p: Profile) -> str:
    lines = [f"# Profile: {p.label}", "",
             f"- QEMU: `{p.qemu}`", f"- Machine: `{p.machine}`",
             f"- Window: {p.window.seconds} s, host CPU {p.window.cpu_percent}% of one core",
             ""]
    lines += ["## Threads", "", "| Thread | TID | CPU % | Wake-ups/s |", "|---|---|---|---|"]
    for t in p.window.threads:
        if t["cpu_percent"] or t["wakeups_per_s"]:
            lines.append(f"| {t['name']} | {t['tid']} | {t['cpu_percent']} | {t['wakeups_per_s']} |")
    if p.perf_top:
        lines += ["", "## Top host symbols (perf)", "", "| % | Symbol |", "|---|---|"]
        for r in p.perf_top:
            lines.append(f"| {r['percent']:.2f} | `{r['symbol']}`{' (kernel)' if r['kernel'] else ''} |")
    for name, rows in p.benchmarks.items():
        lines += ["", f"## {name}", "", "| Benchmark | Value | Unit |", "|---|---|---|"]
        for k, v in rows.items():
            lines.append(f"| {k} | {v['value']} | {v['unit']} |")
    if p.notes:
        lines += ["", "## Notes", ""] + [f"- {n}" for n in p.notes]
    return "\n".join(lines) + "\n"


def write(p: Profile, out: Path) -> None:
    out.mkdir(parents=True, exist_ok=True)
    (out / "profile.json").write_text(json.dumps(asdict(p), indent=2) + "\n")
    (out / "profile.md").write_text(to_markdown(p))
