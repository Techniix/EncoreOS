# PowerPC floating point in macrt

Status: prototype working and verified (2026-12-17), in two rounds. It runs
as a patch on QEMU 10.2.4 and moves into the macrt fork in M3. Patch,
tests and tools are in `research/ppc-fpu/`.

Inside real Mac OS 9.2.2 (`qemu-system-ppc`, G3 code, Microseconds
timing, identical checksums), compared with upstream 10.2.4:

| kernel | upstream | EncoreOS | speed-up |
|---|---|---|---|
| xform (single-precision transform) | 53 | 405–437 Mops/s | 7.6–8.2× |
| matmul (double fmadd) | 87 | 455–499 | 5.2–5.7× |
| poly (MathLib FPSCR pattern) | 59 | 179–217 | 3.0–3.7× |
| mixed (adds, compares, fctiwz) | 64 | 398–413 | 6.2–6.5× |
| Apple MathLib sin + cos | 1.4 | 3.4–4.0 M calls/s | 2.4–2.9× |

All 292 M2 probe cases and the new 175-case MathLib suite give identical
results on upstream and on the patched runtime under real 9.2.2.

## Goal

Mac OS 9 code should run its floating point as if it had a real
G4: the same bits in every result and every FPSCR field, at a
speed that stops FP being the bottleneck. "Same bits" is the hard
constraint, because Apple's own code (MathLib, vecLib, QuickDraw 3D, the
Sound Manager) and old games run *unchanged* on top of this. Swapping in
"close enough" host maths would no longer be Apple's code running.

## Why QEMU's PowerPC FPU is slow

1. **Every FP instruction is softfloat.** QEMU's generic *hardfloat* path
   (host FPU for guest FP) only runs when the softfloat inexact flag is
   already set. PowerPC has a *non-sticky* inexact bit (FPSCR[FI]), so the
   target clears the flag before every operation. Hardfloat therefore never
   engages for PowerPC. That has been known since 2018; RFCs in 2020
   (keep inexact set, an opt-out) and 2022 (cache the last instruction and
   re-execute it when FPSCR is read) were never merged. A 2025 cleanup
   removed the PPC compile-time special case without changing behaviour.
2. **Four helper calls per instruction**: reset status, the operation,
   compute FPRF, check status.
3. FPSCR is a TCG global synced around each of those calls.

Measured on this host (`fpbench`, qemu-ppc user mode, same translator and
helpers as system mode), upstream 10.2.4 manages 57 Mops/s on a
single-precision vertex transform and 94 on a double matrix multiply. A
real 1 GHz G4 retires a fused multiply-add per cycle, so upstream is
roughly a tenth of real hardware. That matches published measurements of
QEMU's PPC FPU at about 9–11% of a 1 GHz G4.

## What Mac OS 9 actually does with FP

`encoreos fpcensus` (static, every PowerPC fragment on the 9.2.2 eMac
disc including the ROM):

| | count |
|---|---|
| words of PowerPC code | 18.7 M |
| FP arithmetic | 44,932 (single 17,560; fused 5,020) |
| FPSCR reads (mffs, mcrfs) + record forms | 235 + 80 = **7 per 1000 arithmetic** |
| FPSCR writes (mtfsf, mtfsfi, mtfsb) | 651 (427 in MathLib) |
| AltiVec | 38,646 (11,390 in vecLib) |

`fpcount` (TCG plugin; the instructions *executed* while 9.2.2 boots to the
Finder and runs the probe apps for 3 minutes, 9.0 G instructions):

| | executed |
|---|---|
| FP arithmetic | 489,481 |
| FP loads/stores | 6,956,122 (BlockMove-style copies) |
| fcmp / frsp+fcti / fmr-class | 97,806 / 42,417 / 150,818 |
| FPSCR reads / writes | 73,110 / 74,706 |
| AltiVec | 366,888 |

Two conclusions:

* Statically, almost no code looks at FPSCR, but at run time MathLib's
  "save FPSCR, set round-to-nearest, compute, restore FPSCR" brackets
  every call. So FPSCR reads come about every seven arithmetic ops while
  the system runs, and must be cheap.
* FP loads/stores outnumber FP arithmetic 14:1 at the desktop. `lfd`/`stfd`
  are already inline TCG, but `lfs` calls a helper for the single→double
  conversion (follow-up below).

## Design

### 1. Guarded host FPU + lazy FPSCR (done)

The fast path needs no new tracking of its own. In the normal state of a
running program, FPSCR has

* no exception enabled (VE OE UE ZE XE = 0, as Mac OS 9 runs),
* round-to-nearest, non-IEEE mode off,
* the sticky XX and FX bits already set (the first inexact result sets
  them and nothing but an explicit mtfs* clears them).

In that state, an operation whose result is a normal number changes **only
the non-sticky fields FI, FR and FPRF**. It cannot trap and cannot change a
sticky bit. So each arithmetic instruction:

1. computes on the host FPU: SSE2 for + − × ÷, FMA3 for the fused forms
   (one rounding, like the PowerPC; FMA3 is runtime-detected and missing
   only on pre-2013 x86 CPUs);
2. accepts the result only if it is normal and not in the bottom binade
   (PowerPC detects underflow *before* rounding) or an exact zero. That
   leaves NaN propagation, overflow, underflow and denormal output, where
   x86 and PowerPC differ, to softfloat;
3. for single-precision instructions, accepts only operands that are
   already single values. Then one double operation plus one rounding to
   single is exact (double rounding is innocuous since 53 ≥ 2·24+2). For
   `fmadds` it uses TwoSum and round-to-odd so the final rounding is still
   correct;
4. writes FRT and records `(op, operands, result)`, leaving FI/FR/FPRF stale.

Anything else runs the upstream softfloat sequence, in the same single
helper call.

The record is materialised (FI, FR, FPRF recomputed) before anything reads
FPSCR: `mffs`, `mcrfs` of fields 3–4, any slow-path FP instruction, gdb,
signal frames, migration. Compares and `fctiw`/`fctiwz` add *overrides*
on top of the pending record (FPCC; FI/FR), applied in order on sync.

### 2. Host-side sync with error-free transforms (done)

Materialising FI and FR does not need softfloat for the common operations:

* add/sub: TwoSum gives the exact rounding error `e = exact − r`;
* mul: `e = fma(a, b, −r)` is exact when the error cannot underflow;
* div: `rem = fma(−r, b, a)` is exact likewise; `exact − r` has the sign of
  `rem / b`.

FI = `e ≠ 0`; FR = rounding moved the result away from zero (e and r have
opposite signs). Guards fall back to softfloat near the overflow and
underflow edges. The test suite caught a TwoSum overflow within 2× of
DBL_MAX during development; it is now guarded.

### 3. Translate-time FPSCR mask analysis (done)

The lazy fields live in FPSCR fields 3 and 4. `mtfsf`, `mtfsfi`, `mtfsb`
and `mcrfs` carry their field masks as instruction constants, so the
translator decides per instruction:

* touches neither field → nothing (`mtfsfi 7,0`, MathLib's rounding-mode
  set);
* overwrites both whole → **drop** the pending record with one inline
  store (MathLib's `mtfsf 0xff` restore);
* partial → sync.

### Results

Mean of three runs, Mops/s, identical checksums:

| kernel | upstream 10.2.4 | EncoreOS | speed-up |
|---|---|---|---|
| xform (single-precision transform + divide) | 56.9 | 301.3 | 5.3× |
| matmul (double fmadd chains) | 94.4 | 409.5 | 4.3× |
| poly (MathLib FPSCR save/restore pattern) | 65.8 | 166.5 | 2.5× |
| mixed (adds, compares, fctiwz) | 85.3 | 341.6 | 4.0× |

### 4. Round two (done)

* **Host FP ops in TCG.** New TCG opcodes `fadd/fsub/fmul/fdiv/fma_f64`
  and `fround32_f64` with an x86-64 backend (VEX SSE2 forms; FMA3 for
  fma, runtime-detected; other hosts report them unsupported). The
  PowerPC translator now emits the common case inline: host operation,
  FPSCR fast-state check, result range check, lazy record stores. The
  helper is called only when a guard fails. This matches the approach of
  a 2021 QEMU work-in-progress (xemu, x87 on SSE2) that was never merged.
* **`fmadds` inline.** Rounding the exact value to double and then to
  single can only differ from one rounding when the double result sits
  exactly halfway between two singles (low 29 fraction bits =
  0x10000000). That is one AND and compare; the rare tie goes to the
  helper's TwoSum path.
* **Translate-time single-precision proof.** A per-block bit mask
  records FPRs known to hold single values (written by `lfs` or a
  single-precision instruction), so the run-time "operand is a single"
  checks (three conversions per `fmadds`) disappear. The mask is
  cleared by any other FPR write, including helpers that write FRT.
* **`lfs`/`stfs` conversions inline** for normal numbers and zeros (they
  were a helper call per single-precision load/store).
* **AltiVec floats on SSE/FMA.** AltiVec FP sets no status bits, so
  `vaddfp vsubfp vmaddfp vnmsubfp vmaxfp vminfp` run as one host vector
  instruction for all four lanes. Vectorized lane checks send NaN/Inf,
  non-Java-mode denormals, tiny/zero fused results and equal zeros in
  min/max back to softfloat. Measured 380 → 1,150 Mflops.
* **`vperm` with SSSE3** (two `pshufb` plus a blend; the index is the
  inverted low nibble because AVRs are stored reversed on little-endian
  hosts). Measured 55 → 161 M/s. The 2020 QEMU profile of a VMX MP3
  encoder had `helper_vperm` at 9.5%.

Verification added: `lfs`/`stfs` on every 32/64-bit class; `lfs` straight
into single-precision chains in one block (exercises the translate-time
proof); `vfpdiff` for the AltiVec ops in Java and non-Java mode; and
the MathLib probe suite on real Mac OS 9.

### What dominates now (system-mode profile under Mac OS 9)

With FP fast, the profile of a full Mac OS 9 run is no longer about FP:

| share | where | what it is |
|---|---|---|
| 22–27% | `helper_lookup_tb_ptr` | indirect branches (`blr`, `bctr`): CFM cross-fragment glue and every return |
| 18.7% | `tlb_flush_page_*` | Mac OS 9 rewriting BATs; QEMU flushes up to 1,024 pages one by one before switching to a full flush |
| 4.5–6% | `clock_gettime` | time-base reads (`mftb`, Microseconds) each asking the host clock |

The BAT flush was tried: a full flush above 16 pages removes it from the
profile, but no benchmark or boot timing showed a wall-clock gain (it
happens in boot and idle), so it was reverted and kept as a candidate
until a workload proves it. Return-address prediction for `blr`
(a shadow stack checked inline, falling back to the lookup) and a
cheaper time base are the next general-CPU items; see
`docs/design/translation-roadmap.md`.

## Triple review

### Pass 1: correctness against the reference implementation

The reference is upstream QEMU's softfloat implementation of the PowerPC
FPU, the best available model short of hardware.

* `fpdiff` runs 28 instructions over operands biased to the edge cases:
  ±0, denormals, values near the single/double overflow and underflow
  limits and the int32 limits, ties, infinities, qNaN/sNaN with payloads,
  and single vs non-single doubles. Each runs under 8 FPSCR states (clear;
  XX; FX+XX in all four rounding modes; NI). It also runs 2 M random chains
  of 1–8 instructions with FPSCR read only at the end (`mffs`, `mcrfs` of
  fields 3–4), which exercises lazy ordering and overrides.
* Built with FR emulation off, the patched emulator is **bit-identical to
  upstream** on 2 M operand triples × 28 instructions × 8 states (448 M
  results and FPSCR values) plus the 2 M chains.
* With FR on, results differ from upstream **only in the FR bit** (4.48 M
  results compared).
* Open for production (M3): run a patched `qemu-system-ppc` through the
  M2 probe suites and an OS 9 boot; audit every other reader of
  `env->fpscr` (VSX/DFP helpers do not apply to a G4 but must be safe);
  check the vCPU thread's MXCSR at start-up. A host library on the same
  thread that sets FTZ/DAZ would break the fast path, so the check
  falls back to softfloat if MXCSR is not the default.

### Pass 2: performance

* Round one removed softfloat and three of four helper calls; round two
  moved the common case inline (no call at all), proved single operands
  at translate time, inlined `lfs`/`stfs`, and moved AltiVec float and
  `vperm` to host SIMD. Done: items 1, 3 and 5 of the round-one list.
* Remaining FP-side ideas, in expected order of value:
  1. **Record elision**: only the last FP op before a possible FPSCR
     reader needs its lazy record; the translator knows which within a
     block (saves 4–5 stores per op).
  2. **One FPSCR fast-state check per block** instead of per instruction
     (valid until an `mtfs*`/`mcrfs` or a failed guard).
  3. **FPRs in host XMM registers** across a block (today every FP op
     loads and stores its FPRs in `env`); see the residency notes in
     `translation-roadmap.md` for what this requires of the helpers.
  4. **Remaining AltiVec helpers**: `vmsum*`, `vsum*`, saturating
     arithmetic, `vrefp`/`vrsqrtefp`, `vctsxs` (SAT).
  5. **Ahead-of-time translation of PEF fragments** (RPCS3-style).
* FP is no longer the system-level bottleneck (profile above).
* Rejected for the default build: replacing MathLib or vecLib with host
  maths. It is faster still, but results would stop being Apple's. MathLib
  now runs as Apple's code at host speed anyway. A "turbo" tier could
  offer it only where the probe suites prove bit-identity.

### Pass 3: fidelity to a real G3/G4 (beyond upstream)

Matching upstream is not the same as matching the hardware. Upstream
deviations found while doing this, with status:

| # | Upstream behaviour | Real PowerPC | Status |
|---|---|---|---|
| 1 | FPSCR[FR] never set | set when rounding increased the magnitude | **fixed** (both paths; verified against the definition on 5.28 M results, 0 mismatches; upstream disagrees on 34%) |
| 2 | FX set on every inexact result | set only when an exception bit goes 0→1 | **fixed** (2026-12-24, patch 0034; mtfsb1 of an exception bit as well): `fpdiff --fxcheck`, 5.5 M checks, 0 wrong; before, 335 thousand |
| 3 | fcmpu/fcmpo clear FI | FI not altered by compares | **fixed** (2026-12-24, patch 0034; same check) |
| 4 | fres/frsqrte return correctly rounded 1/x, 1/√x | hardware estimates (table-based) | needs reference data from real 750/7400/7450 |
| 5 | fctiw/fctiwz sign-extend into the high word | high word undefined; real parts have a fixed pattern | needs real-hardware data |
| 6 | fmuls/fmadds with a non-single frC rounded exactly | the 750 family uses a 24/25-bit frC (known from Gekko/Dolphin); G4 behaviour unknown | needs real-hardware data |
| 7 | tininess before rounding | same | ok |
| 8 | vexptefp by a power series, nonsense for \|x\| above 10 | within 1/16, exact for whole x | **fixed** (2026-12-24, patch 0036) |

Items 4–6 need ground truth from hardware. `fpdiff` is plain C plus PowerPC
inline assembly, so it can be built as a Retro68 probe app and run under
Mac OS 9 on a real G3/G4, producing a golden file for each CPU model.
That is the only way to get "as if it were the real CPU" for the
behaviours the architecture leaves undefined.

## Prior art used

* QEMU (GPL-2.0+): the base; softfloat stays the reference and the slow
  path. The design follows the 2022 RFC's idea of deferring FPSCR work to
  the reader, extended to records with overrides, host-side
  recomputation, and translate-time mask analysis.
* Dolphin (GPL-2.0+): its x86-64 JIT for the PowerPC 750 is the reference
  for later work (FPR allocation, single/double conversion pitfalls,
  bit-exact lfs/stfs).
* RPCS3 (GPL-2.0): AltiVec/VMX handling (accurate NaN option, non-Java
  mode as FTZ/DAZ) and PPU LLVM AOT with caching.
