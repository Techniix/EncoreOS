# SPDX-License-Identifier: GPL-2.0-or-later
"""Static census of floating-point and AltiVec instruction use in PowerPC
code (PEF code sections), to guide the runtime's FPU design.

Opcode fields are from the PowerPC Microprocessor Family: The Programming
Environments manual (32-bit), chapter 8 and appendix A. Only instruction
*counts* are reported, never code, so the output is clean-room safe
(docs/clean-room.md).

What it measures:

* how many FP instructions of each kind appear (arithmetic, single vs
  double, fused multiply-add, conversions, estimates, loads/stores);
* how often code *reads* FPSCR state: mffs, mcrfs, and record-form FP
  arithmetic (Rc=1, which copies FPSCR summary bits into CR1);
* how often it *writes* FPSCR controls (mtfsf/mtfsfi/mtfsb0/mtfsb1),
  e.g. changing the rounding mode or clearing sticky exception bits;
* AltiVec (primary opcode 4) use.

A low ratio of FPSCR reads to FP arithmetic is what makes lazy FPSCR
evaluation pay off.
"""

from __future__ import annotations

import struct
from collections import Counter
from dataclasses import dataclass, field

# A-form (primary 59 = single, 63 = double): extended opcode in bits 26-30.
A_FORM = {
    18: "fdiv", 20: "fsub", 21: "fadd", 22: "fsqrt", 23: "fsel", 24: "fres",
    25: "fmul", 26: "frsqrte", 28: "fmsub", 29: "fmadd", 30: "fnmsub", 31: "fnmadd",
}
# X-form (primary 63): extended opcode in bits 21-30.
X_FORM_63 = {
    0: "fcmpu", 12: "frsp", 14: "fctiw", 15: "fctiwz", 32: "fcmpo", 38: "mtfsb1",
    40: "fneg", 64: "mcrfs", 70: "mtfsb0", 72: "fmr", 134: "mtfsfi", 136: "fnabs",
    264: "fabs", 583: "mffs", 711: "mtfsf",
}
FP_LOADSTORE_D = {48: "lfs", 49: "lfsu", 50: "lfd", 51: "lfdu",
                  52: "stfs", 53: "stfsu", 54: "stfd", 55: "stfdu"}
FP_LOADSTORE_X = {535: "lfsx", 567: "lfsux", 599: "lfdx", 631: "lfdux",
                  663: "stfsx", 695: "stfsux", 727: "stfdx", 759: "stfdux", 983: "stfiwx"}

ARITH = {"fdiv", "fsub", "fadd", "fsqrt", "fres", "fmul", "frsqrte", "fmsub", "fmadd",
         "fnmsub", "fnmadd", "frsp", "fctiw", "fctiwz"}
FPSCR_READS = {"mffs", "mcrfs"}
FPSCR_WRITES = {"mtfsf", "mtfsfi", "mtfsb0", "mtfsb1"}


def decode(word: int) -> tuple[str | None, bool]:
    """Return (mnemonic, record_bit) for FP/AltiVec words, else (None, False)."""
    primary = word >> 26
    rc = bool(word & 1)
    if primary in (59, 63):
        a = (word >> 1) & 0x1F
        if a in A_FORM:
            name = A_FORM[a]
            if primary == 59:
                name += "s"
            return name, rc
        if primary == 63:
            x = (word >> 1) & 0x3FF
            if x in X_FORM_63:
                return X_FORM_63[x], rc
        return None, False
    if primary in FP_LOADSTORE_D:
        return FP_LOADSTORE_D[primary], False
    if primary == 31:
        x = (word >> 1) & 0x3FF
        if x in FP_LOADSTORE_X:
            return FP_LOADSTORE_X[x], False
    if primary == 4:
        return "altivec", False
    return None, False


@dataclass
class Census:
    words: int = 0
    ops: Counter = field(default_factory=Counter)
    record_forms: Counter = field(default_factory=Counter)
    # Gap (in instructions) from each FPSCR read back to the closest
    # earlier FP arithmetic instruction in the same code section.
    read_gaps: list[int] = field(default_factory=list)

    def add_code(self, code: bytes) -> None:
        last_arith = None
        for i in range(0, len(code) - 3, 4):
            word = struct.unpack_from(">I", code, i)[0]
            self.words += 1
            name, rc = decode(word)
            if name is None:
                continue
            base = name[:-1] if name.endswith("s") and name[:-1] in ARITH else name
            self.ops[name] += 1
            if rc:
                self.record_forms[name] += 1
            if base in ARITH:
                last_arith = i
            if name in FPSCR_READS and last_arith is not None:
                self.read_gaps.append((i - last_arith) // 4)

    def merge(self, other: "Census") -> None:
        self.words += other.words
        self.ops.update(other.ops)
        self.record_forms.update(other.record_forms)
        self.read_gaps.extend(other.read_gaps)

    def summary(self) -> dict:
        arith = sum(n for k, n in self.ops.items()
                    if (k[:-1] if k.endswith("s") and k[:-1] in ARITH else k) in ARITH)
        single = sum(n for k, n in self.ops.items() if k.endswith("s") and k[:-1] in ARITH)
        reads = sum(self.ops[k] for k in FPSCR_READS)
        record = sum(self.record_forms.values())
        writes = sum(self.ops[k] for k in FPSCR_WRITES)
        fused = sum(self.ops[k] for k in self.ops if "madd" in k or "msub" in k)
        gaps = sorted(self.read_gaps)
        return {
            "instructions": self.words,
            "fp_arith": arith,
            "fp_arith_single": single,
            "fused_multiply_add": fused,
            "fpscr_reads": reads,
            "fp_record_forms": record,
            "fpscr_writes": writes,
            "fpscr_reads_per_1000_arith": round(1000 * (reads + record) / arith, 2) if arith else None,
            "read_gap_median": gaps[len(gaps) // 2] if gaps else None,
            "read_gap_min": gaps[0] if gaps else None,
            "altivec": self.ops["altivec"],
            "ops": dict(self.ops.most_common()),
            "record_forms": dict(self.record_forms),
        }


def census_fragments(fragments, top: int = 15) -> dict:
    """Census every distinct PowerPC fragment; return totals and the
    fragments with the most FP arithmetic."""
    total = Census()
    per: list[tuple[str, Census]] = []
    seen = set()
    for frag in fragments:
        cont = frag.container
        if cont.architecture != "pwpc":
            continue
        key = (frag.name, len(cont.raw), cont.raw[:64])
        if key in seen:
            continue
        seen.add(key)
        c = Census()
        for sec in cont.sections:
            if sec.kind == "code":
                c.add_code(cont.section_data(sec))
        per.append((f"{frag.name} ({frag.source})", c))
        total.merge(c)
    per.sort(key=lambda nc: -nc[1].summary()["fp_arith"])
    return {
        "fragments": len(per),
        "total": total.summary(),
        "top": [{"fragment": n, **{k: v for k, v in c.summary().items()
                                   if k not in ("ops", "record_forms")}}
                for n, c in per[:top]],
    }
