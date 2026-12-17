# SPDX-License-Identifier: GPL-2.0-or-later
"""Heuristic census of A-line traps in 68k code resources.

The Finder and System on Mac OS 9 still carry 68k code: definition procs
(WDEF/MDEF/CDEF/LDEF), packages, patches and INITs. A full 68k
disassembler is milestone work; for now we count 16-bit words of the form
0xAxxx at even offsets. That over-counts (immediate data that happens to
look like a trap) and under-counts nothing, so the census is reported as
an upper bound and only used to rank which traps the dynamic trace (M4)
should confirm.
"""

from __future__ import annotations

from collections import Counter

CODE_RESOURCE_TYPES = {
    "CODE", "INIT", "WDEF", "MDEF", "CDEF", "LDEF", "PACK", "ptch", "DRVR",
    "cdev", "MBDF", "FKEY", "ADBS", "proc", "fccc", "lmgr", "scod",
}


def trap_words(code: bytes) -> Counter:
    counts: Counter = Counter()
    for i in range(0, len(code) - 1, 2):
        if code[i] & 0xF0 == 0xA0:
            counts[(code[i] << 8) | code[i + 1]] += 1
    return counts
