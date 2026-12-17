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

### Done since (2026-12-17)

* **Inline jump-cache probe for indirect branches.** `blr`, `bctr` and
  every other computed branch used to leave the generated code for
  `helper_lookup_tb_ptr`. That meant two out-of-line calls to rebuild the
  CPU state, a hash probe, and the jump back. The translator now emits the
  same probe inline: hash the PC, compare the cached entry's PC, flags,
  `cs_base` and `cflags`, check for single-step, then `goto_ptr` straight
  to the translation. It falls back to the helper on a miss or in icount
  mode. Generic code (`translator_lookup_inline_and_goto_ptr`), used by
  target/ppc. Measured with `research/ppc-cpu/cpubench.c`:

  | kernel | user mode, best of 7 | inside Mac OS 9.2.2 |
  |---|---|---|
  | direct call/return | 72 → 272 M/s (3.8×) | 40–71 → 254–299 |
  | function pointer (TVector) | 40 → 171 (4.3×) | 35 → 94–103 |
  | cross-fragment (MathLib) | 31 → 130 (4.2×) | 19–20 → 47–62 |
  | jump table (switch) | 36 → 140 (3.8×) | 25–36 → 108–113 |
  | recursion | 97 → 185 (1.9×) | 79–91 → 132–144 |

  `helper_lookup_tb_ptr` fell from 22–27% to under 3% of host time.
  Identical checksums; all 467 probe cases match. An earlier attempt
  (reading the lookup state as scalars to avoid a suspected
  store-forwarding stall) measured within noise and was reverted.
* **BAT invalidation threshold 1024 → 16 pages.** Wall-clock time didn't
  move because the cost is in boot and idle, but the same 40 s Mac OS 9
  session now uses about 20% less host CPU (31.1–31.3 s → 24.2–25.9 s):
  less heat and battery. Kept under rule 7 on that measurement.

### Idle and BAT toggling (measured, not yet changed)

An idle 9.2.2 desktop costs about 15% of a host core. Profile of the idle
phase: jump-cache misses (`qht` lookups 12%, `tb_lookup_cmp` 5%) and
whole jump-cache flushes (5%). The cause, from instrumenting the BAT
store helpers for 120 s of boot plus idle:

* Mac OS 9 rewrites **BAT0 and BAT1 (instruction and data)** about
  44,000 times per 120 s each. It toggles between "unmapped" and two
  fixed mappings: 4 MB at 0xFFC00000 (the ROM) and 1 MB at 0x68000000.
  Half of the writes store the value already there. Every real change
  flushes the whole TLB and jump cache (with our 16-page threshold), so
  code that runs next re-translates addresses and re-probes the TB hash
  table.
* A million `TickCount` calls add no BAT writes: the toggling is timer-
  or interrupt-driven, not per Toolbox call.
* Two upstream issues in the same code: the old BAT range is invalidated
  with the **new** value's size mask (a smaller new BAT leaves part of
  the old mapping cached; masked in our build because every BAT range is
  at least 128 KB, which exceeds the 16-page threshold); and a range
  flush clears the jump cache page by page even when that rewrites the
  whole 4096-entry cache many times over (break-even is 64 pages, not
  4096).

Tried and measured (`research/ppc-cpu/bat-address-spaces.patch`, not
applied): **BAT-configuration address spaces.** Keep a
few recently used BAT configurations, each with its own MMU index (its
own softmmu TLB) and a distinct TB flag value. Switching back to a known
configuration then costs nothing: no TLB or jump-cache flush, and TBs for
both configurations stay valid. A new configuration evicts the least
recently used slot and flushes only that slot's MMU index. Correctness
follows from QEMU's own keying (TB lookup includes the flags; TLBs are
per MMU index). Verify with the probe suites plus a BAT-toggling stress
probe, and measure idle host CPU.

Result: it worked as designed. In 120 s there were 52,829 slot switches,
one eviction and no other flushes; whole jump-cache flushes fell from
5.2% to 0.9% of idle host time, and all 467 probe cases matched. But idle
host CPU was unchanged (three A/B runs each with an
`ENCOREOS_BAT_SLOTS` switch: 34.9/33.7/33.8 s with, 35.0/33.4/34.5 s
without). The flushes were cheap; the remaining idle cost is jump-cache
misses and TB hash lookups (~17%) after the timer interrupts that wake
the idle loop. Reverted under rule 7. Kept as a patch because it may pay
off once those misses are fixed, or with several vCPUs.

Next general-CPU items: the remaining jump-cache misses (`qht` lookups,
~8%), cheaper time-base reads (~5%), return-address prediction (avoids
even the inline probe for `blr`), and Toolbox calls (`TickCount` gained
little; Mixed Mode switches into Apple's 68k emulator are the suspect).

### Code and data in one page (found by the snapshot Launcher, 2026-12-17)

`cpubench` launched by the EncoreOS Launcher from the Results volume ran
20–85× slower on calls than the same binary launched by the Finder at
boot (xfrag 0.66 vs 59 M/s, toolbox 0.27 vs 8.5, recurse 28 vs 132).
Probe results were unaffected; only speed.

Cause: the Code Fragment Manager placed the app's data section (stdio
state, strings, import names) at the start of the 4 KB page whose rest
held code. QEMU write-protects pages that hold translated code; every
global-variable store took `notdirty_write` →
`tb_invalidate_phys_range_fast` → `page_collection_lock` and a walk of
the page's TB list. One page (0x1ECBC000) went through that path
55,016,745 times in a single run. The layout depends on free memory when
the app loads, so ordinary Finder launches after boot can hit it too.
This is a real EncoreOS risk, not a harness artefact.

Fix 1 (kept): each `PageDesc` records the byte range its TBs cover
(`code_lo`..`code_hi`, widened as TBs are added, reset when the page
loses its last TB). A single-page write outside that range returns before
locking. Single-threaded TCG only: under MTTCG another vCPU may be adding
a TB to the page at the same moment. Results: xfrag 5.36, toolbox 2.17,
recurse 98.6 M/s (~8×); all 467 probe cases match through snapshot runs;
the boot-launched numbers are unchanged or slightly up (xfrag 60.4,
toolbox 9.1, recurse 137).

Tried on top (not kept): a per-byte code bitmap per page, so writes
inside the range but between TBs also return early. No gain (xfrag 4.78,
toolbox 2.02). The remaining cost is the trap itself: while the page
holds code its TLB entry stays `TLB_NOTDIRTY`, so every store leaves the
inline fast path for the I/O path (`physical_memory_get_dirty`,
`bitmap_set_atomic` in the profile), whatever happens after.

Fix 2 (done, macrt patch 0007): per-page "`icbi` mode". PowerPC
requires software that writes code to flush it with
`dcbst`/`sync`/`icbi`/`isync` before running it; Mac OS 9 does (CFM calls
`MakeDataExecutable`). Dolphin relies on this for all code. A page whose
trapped writes miss its code 256 times stops being write-protected
(`tlb_unprotect_code`), so its stores take the inline path again, and
`helper_icbi` invalidates the TBs of the line it names when the page is
in icbi mode. Pages that never cross the threshold keep QEMU's exact
behaviour. Single-threaded TCG only; `ENCOREOS_ICBI_MODE=0` turns it off.

Result, `cpubench` launched by the Launcher: xfrag 4.8 → 59 M/s, toolbox
2.0 → 25, recurse 86 → 140, i.e. equal to or better than the boot-launched
numbers. All 467 probe cases match (snapshot on mac99, normal boot on
`paravirt`); fpdiff/vfpdiff unchanged against upstream (user mode, FR
aside; frcheck 0 mismatches).

Checked with the `codemod` probe suite (code generated at run time in
the same page as heavily written data, made executable with
dcbst/sync/icbi/isync, rewritten up to 200 times): 12/12 cases match the
oracle with icbi mode on and off; instrumentation showed 10 pages entering
icbi mode during the run and icbi invalidating translations. Still to do:
a long session with the 68k emulator and CFM loading many fragments.
Code changed without `icbi` on an icbi-mode page stays stale, as it could
in a real instruction cache; apps that rely on luck there would show up
in that probe and in the compatibility database.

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

* Done first, in its general form: an inline jump-cache probe for every
  indirect branch (above). Next, matching the profile: the **CFM
  cross-fragment call glue** (`lwz r0,0(r12); stw r2,20(r1); mtctr r0; lwz r2,4(r12); bctr`)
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
