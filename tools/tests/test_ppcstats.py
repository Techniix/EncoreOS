# SPDX-License-Identifier: GPL-2.0-or-later
"""FP/AltiVec census: decoding against hand-assembled instruction words."""

import struct

from encoreos.audit.ppcstats import Census, decode


def a_form(primary, frt, fra, frb, frc, xo, rc=0):
    return (primary << 26) | (frt << 21) | (fra << 16) | (frb << 11) | (frc << 6) | (xo << 1) | rc


def x_form(primary, rt, ra, rb, xo, rc=0):
    return (primary << 26) | (rt << 21) | (ra << 16) | (rb << 11) | (xo << 1) | rc


FADD = a_form(63, 1, 2, 3, 0, 21)
FADDS = a_form(59, 1, 2, 3, 0, 21)
FMADD_RC = a_form(63, 1, 2, 3, 4, 29, rc=1)
FNMSUBS = a_form(59, 1, 2, 3, 4, 30)
MFFS = x_form(63, 0, 0, 0, 583)
MTFSF = (63 << 26) | (0xFF << 17) | (5 << 11) | (711 << 1)
FCMPU = x_form(63, 6 << 2, 1, 2, 0)
LFD = (50 << 26) | (1 << 21) | (3 << 16) | 8
STFSX = x_form(31, 1, 3, 4, 663)
VADDFP = (4 << 26) | (1 << 21) | (2 << 16) | (3 << 11) | 10
ADDI = (14 << 26) | (3 << 21) | (3 << 16) | 1


def test_decode_known_words():
    assert decode(FADD) == ("fadd", False)
    assert decode(FADDS) == ("fadds", False)
    assert decode(FMADD_RC) == ("fmadd", True)
    assert decode(FNMSUBS) == ("fnmsubs", False)
    assert decode(MFFS)[0] == "mffs"
    assert decode(MTFSF)[0] == "mtfsf"
    assert decode(FCMPU)[0] == "fcmpu"
    assert decode(LFD)[0] == "lfd"
    assert decode(STFSX)[0] == "stfsx"
    assert decode(VADDFP)[0] == "altivec"
    assert decode(ADDI) == (None, False)


def test_census_counts_and_read_gap():
    words = [FADD, FADDS, ADDI, ADDI, MFFS, FMADD_RC, LFD, VADDFP, MTFSF]
    c = Census()
    c.add_code(b"".join(struct.pack(">I", w) for w in words))
    s = c.summary()
    assert s["instructions"] == 9
    assert s["fp_arith"] == 3
    assert s["fp_arith_single"] == 1
    assert s["fused_multiply_add"] == 1
    assert s["fpscr_reads"] == 1
    assert s["fp_record_forms"] == 1
    assert s["fpscr_writes"] == 1
    assert s["altivec"] == 1
    assert s["read_gap_min"] == 3          # mffs is 3 words after fadds
    assert s["fpscr_reads_per_1000_arith"] == round(1000 * 2 / 3, 2)


def test_census_merge():
    a, b = Census(), Census()
    a.add_code(struct.pack(">I", FADD))
    b.add_code(struct.pack(">II", MFFS, FADDS))
    a.merge(b)
    s = a.summary()
    assert s["instructions"] == 3 and s["fp_arith"] == 2 and s["fpscr_reads"] == 1
