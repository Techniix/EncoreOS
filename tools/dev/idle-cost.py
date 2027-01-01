#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""What EncoreOS costs while nobody does anything.

Processor time and wake-ups of every thread of macrt, encored and encore-ws
over some seconds, on a PC (as root) or in a test set-up:

    idle-cost.py [SECONDS] [--trace ENCORED.LOG]

With encored's output under ENCORED_TRACE=1, also how often the Mac called it,
by method: each Bridge call stops all of Mac OS for a moment. Leave the Mac
alone for two minutes after its start first. On the two-core workspace
(2027-01-01): 13 to 15 % of a core for the desktop, 20 % with Geany open.
"""
import argparse
import collections
import glob
import os
import re
import time

NAMES = ("macrt", "qemu-system-ppc", "encored", "encore-ws")


def threads():
    found = {}
    for p in glob.glob("/proc/[0-9]*"):
        try:
            words = open(p + "/cmdline").read().split("\0")
        except OSError:
            continue
        # also when started through the dynamic loader
        name = next((os.path.basename(w) for w in words[:5] if os.path.basename(w) in NAMES), None)
        for t in glob.glob(p + "/task/*") if name else ():
            try:
                stat = open(t + "/stat").read()
                wakes = sum(int(n) for n in re.findall(r"ctxt_switches:\s+(\d+)", open(t + "/status").read()))
            except OSError:
                continue
            f = stat.rsplit(")", 1)[1].split()
            found[t] = (name, stat.split("(", 1)[1].rsplit(")", 1)[0], int(f[11]) + int(f[12]), wakes)
    return found


def main():
    a = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    a.add_argument("seconds", nargs="?", type=float, default=30)
    a.add_argument("--trace")
    o = a.parse_args()
    log = open(o.trace, errors="replace") if o.trace else None
    if log:
        log.seek(0, os.SEEK_END)
    before, t = threads(), time.monotonic()
    time.sleep(o.seconds)
    after, t = threads(), time.monotonic() - t
    tick, total = os.sysconf("SC_CLK_TCK") / 100, 0.0
    for k, (name, thread, cpu, wakes) in sorted(after.items(), key=lambda x: -x[1][2] + before.get(x[0], x[1])[2]):
        if k in before:
            c, w = (cpu - before[k][2]) / tick / t, (wakes - before[k][3]) / t
            total += c
            if c >= 0.1 or w >= 20:
                print(f"{name:16} {thread:16} {c:6.2f} % {w:6.0f} wake-ups/s")
    print(f"{total:.1f} % of a core in all")
    if log:
        calls = collections.Counter(re.findall(r"encored: ([a-z_]+\.[a-z_]+) took", log.read()))
        for m, n in calls.most_common(10):
            print(f"{n / t:7.1f} /s  {m}")


if __name__ == "__main__":
    main()
