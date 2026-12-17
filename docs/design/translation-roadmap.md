# PowerPC translation: beyond the TCG baseline

Status: planning notes (2026-12-17). Nothing here is scheduled ahead of
the milestones. It records which future optimizations the architecture
should leave room for, what the measurements say about each, and design
decisions that would make them hard later.

## Ground rules

1. **QEMU TCG stays the correctness baseline and the fallback.** Every
   faster path must be able to hand any instruction back to it.
2. **Differential testing first.** An optimization lands only with
   bit-exact parity against the reference: `fpdiff`/`vfpdiff` against
   upstream QEMU, the probe suites against the real Mac OS 9 oracle, and
   hardware golden data where the architecture leaves results undefined.
3. **Measured gain or it doesn't stay.** Each change needs a benchmark or
   timing that moves. (Example: lowering the BAT flush threshold removed
   19% of host CPU time from a profile but no measured workload got
   faster, so it was reverted and kept as a candidate.)

## Where time goes today

Profile of a full Mac OS 9.2.2 run (boot plus an FP benchmark) on the
patched runtime, after the FPU work:

| share | cause |
|---|---|
| 22–27% | indirect branch lookup (`blr`, `bctr`; CFM glue and returns) |
| ~19% | per-page TLB flushes when Mac OS 9 rewrites BATs (boot/idle) |
| 4–6% | host clock reads for the PowerPC time base |
| rest | generated code, translation, MMU |

FP arithmetic no longer shows up. That ordering drives the priorities
below.

## The six suggestions

### 1. Adaptive, profile-guided JIT (hot functions, loops, multi-block paths)

**Verdict: yes, as a second tier on top of TCG, built together with #3.**

* QEMU has one tier and no per-block execution counts. Counting every
  block costs time; sampling (perf-style, or a counter only on block
  entries reached through the indirect-branch lookup) is cheaper and
  finds the same hot code.
* A tier-1 compiler (LLVM, or a custom region compiler) works on
  functions or loops, not single blocks. That allows FPRs and GPRs in
  host registers across a loop, one FPSCR fast-state check per region,
  and dead lazy-record elimination.
* **Validation mode worth building first:** run tier-1 and TCG in lockstep
  on the oracle and compare the full CPU state at each region exit. That
  catches semantic drift between the two front ends immediately.

### 2. Native AltiVec on SSE/AVX

**Verdict: already under way; continue.**

* Done: `vaddfp vsubfp vmaddfp vnmsubfp vmaxfp vminfp` on SSE/FMA (3×),
  `vperm` on SSSE3 (2.9×), both bit-exact in Java and non-Java mode.
* QEMU already emits most AltiVec integer operations inline with host
  vector instructions ("gvec"). Remaining helpers worth moving:
  `vmsum*`, `vsum*`, saturating pack/arithmetic (VSCR[SAT]), `vrefp`,
  `vrsqrtefp`, `vctsxs`/`vctuxs`, `vlogefp`/`vexptefp`.

### 3. PEF-aware ahead-of-time compilation

**Verdict: the most promising large item; Mac OS 9 makes it unusually
tractable.**

* CFM code sections are position-independent: data goes through the TOC
  (r2), cross-fragment calls through transition vectors. So a fragment's
  translated code can be cached by a hash of its code section and reused
  at whatever address it loads. `encoreos fpcensus`/`audit` already walk
  every fragment, including the ROM's.
* Entry points are known: exports, the main symbol, init/term routines,
  and TVectors in the data section. Translate from those and follow
  control flow; never translate whole code sections blindly (the census
  shows data and jump tables inside them).
* The 68k emulator in the ROM is PowerPC code too, so AOT of it speeds up
  every 68k application.
* Code changed in memory (extensions patching code, self-modifying code)
  must invalidate cached translations exactly as TCG's page protection
  does today.

### 4. Guest-register residency (GPRs, FPRs, CR, FP state in host registers)

**Verdict: yes within regions (tier-1); limited value per block in TCG.**

* TCG already caches guest registers in host registers inside a block and
  writes them back at block exits and helper calls. Cross-block residency
  needs regions (#1/#3).
* Today every FP instruction loads its FPRs from `env` and stores the
  result back. Keeping FPRs in XMM registers across a region is the next
  multiplier for FP-heavy loops.
* **Flag F1 (fix before this work):** the FP slow-path helpers
  (`helper_ENC_*`) write FRT into `env` themselves, behind TCG's back.
  That is correct now, but it is incompatible with FPRs living in host
  registers. Change them to return the result (and let the translator
  store it) before attempting FPR residency.

### 5. Semantic instruction fusion

**Verdict: yes, targeted at measured hot sequences.**

* Highest value, matching the profile: the **CFM cross-fragment call
  glue** (`lwz r0,0(r12); stw r2,20(r1); mtctr r0; lwz r2,4(r12); bctr`)
  and **returns** (`blr`). Recognizing the glue, and predicting returns
  with a shadow return-address stack checked inline, attacks the 22–27%
  indirect-branch cost directly. This is the next general-CPU item.
* Already present in spirit: PowerPC's own fused multiply-add maps to
  host FMA; the FP fast path proves single operands per block; TCG's
  optimizer folds constant pairs (`lis`/`ori`) and bit-field extracts
  (`rlwinm`).
* Fusion must keep precise exceptions: a fault in the middle of a fused
  sequence must still report the right guest PC and state. TCG's
  per-instruction restore records make this possible; tier-1 regions need
  the same.

### 6. Predictive translation caching

**Verdict: falls out of #3; low priority on its own.**

* With an AOT cache keyed by fragment hash, "prediction" becomes
  warming: when CFM prepares a fragment, its cached translation is
  already on disk. Translating callees of a fragment's imports ahead of
  use adds little once the cache is warm.

## Design decisions that could get in the way

| # | Decision | Risk | Plan |
|---|---|---|---|
| F1 | FP slow-path helpers write FRT directly into `env` | Blocks FPRs in host registers | Return-value helpers before FPR residency work |
| F2 | Lazy FPSCR state lives in `CPUPPCState` (`fp_lazy_*` + overrides) | Every future tier must honour the same record and sync points | Document the invariants (below); share the sync code |
| F3 | Known-single FPR mask is per translation block, thread-local | Fine for TCG; regions need real dataflow | Tier-1 recomputes it from its own IR |
| F4 | New TCG opcodes in common code (`tcg/`), not only `target/ppc` | Rebase cost for macrt on new QEMU releases | Keep as one isolated patch series; offer upstream |
| F5 | LLVM licence vs QEMU's GPLv2 | Low: LLVM's Apache-2.0 licence carries the LLVM exception, written so it can be combined with GPLv2 software (QEMU was named in that discussion) | Still prefer the AOT/tier-1 compiler as a separate program (`encore-aot`) writing cache files, for crash isolation and so caches build ahead of time; record the licence check in the reuse audit |
| F6 | Clean-room rules | Translated Apple code is derived from the user's disc | AOT caches stay on the user's machine like the ROM; never in the repo, CI or releases; add to `docs/clean-room.md` |
| F7 | Hard dependency on host features (AVX/FMA3/SSSE3) | Older PCs | Every fast path checks at run time and falls back; keep that rule |

### Invariants of the lazy FPSCR (for any future tier)

* Fast state: no enabled exceptions, RN = 0, NI = 0, XX = FX = 1.
* Only FI, FR and FPRF (FPSCR fields 3–4) may be stale, and only when
  `fp_lazy_op` is non-zero; the record holds the last operation, operands
  and result, with compare/convert overrides on top.
* Anything that reads FPSCR (or writes part of fields 3–4) syncs first;
  a full overwrite of fields 3–4 may drop the record instead.
