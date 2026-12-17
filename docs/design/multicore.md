# Multicore hosts and Mac OS 9

Status: audit, plan and PPC32 MTTCG investigation (2026-12-17). Nothing here is scheduled ahead of the
milestones. Rule 7 applies: TCG stays the baseline, and any multicore mode
needs differential parity against the oracle and a measured gain.

## What Mac OS 9 actually does with more than one CPU

* **Multiprocessing Services (MPLibrary) is part of the nanokernel** from
  MP 2.0 (Mac OS 8.6); 9.x ships 2.1 in the System file and the ROM. MP
  tasks are preemptively scheduled by the nanokernel, on every PowerPC
  Mac, one CPU or several.
* **Everything else is one task.** The "blue task" holds the Process
  Manager, the Finder, every cooperative application, the Toolbox and all
  68k code. It runs on one CPU only. MP tasks cannot execute 68k code and
  may call only the documented MP-safe routines; anything else goes
  through `MPRemoteCall` back to the blue task.
* **Extra CPUs are brought up by a CPU plug-in.** On this disc that is
  the `Apple CPU Plugins` file (type `cpup`) in
  `System Folder:Extensions:Multiprocessing`. It contains per-model code
  for Apple's dual-G4 machines (CPU start, time-base synchronisation via
  GPIO). It reportedly gives up when it finds more than four CPUs.
* **Who uses MP on the reference disc** (`MPLibrary` imports, eMac 9.2.2,
  ROM included, 24 fragments). Most of these are kernel-level calls
  (`MPRemoteCall`, `MPCpuPlugin`, critical regions, memory areas), not
  the task API applications use.

  | Fragment | Imports |
  |---|---|
  | StdCLib | 12 |
  | Process Manager | 8–9 |
  | PC Card | 6 |
  | PMU drivers | 5 |
  | Apple Audio Extension (ASP scalar and AltiVec plug-ins, ASPLib) | 3–4 |
  | Memory Manager, ToolboxUtils, PCILib, DriverServicesLib, Open Transport, Finder, MixedMode | 1–3 |

  Applications that use MP tasks for real work are a minority: video and
  audio encoders, renderers, Photoshop-class filters, benchmarks.

So a second guest CPU speeds up only MP tasks. Games and most
applications live in the blue task and would see no difference.

## QEMU today

* `mac99` is limited to one CPU upstream (`max_cpus = 1`). Community
  patches in 2025 got two- and four-CPU `mac99` machines booting; Mac OS
  X uses them. Mac OS 9 runs SMP-aware applications but has been reported
  to freeze, with time-base synchronisation and OpenBIOS CPU nodes among
  the open problems.
* Multi-threaded TCG (one host thread per vCPU) is enabled for PowerPC
  only when `TARGET_LONG_BITS == 64`, i.e. `qemu-system-ppc64`.
  `qemu-system-ppc` defaults to one host thread. That flag is about the
  emulator binary, not the host and not the guest CPU, and running a G4
  under `qemu-system-ppc64` does **not** make its SMP safe: see the
  investigation below.
* x86-64's memory model is stronger than PowerPC's, and QEMU implements
  `lwarx`/`stwcx.` with host atomics, so guest synchronisation primitives
  keep working when vCPUs run in parallel.
* Device emulation and I/O already run outside the vCPU thread (QEMU main
  loop and I/O threads), and EncoreOS host services live in `encored`, a
  separate process.

## The five suggestions

### 1. Native Multiprocessing Services mapped to host threads

**Not as a replacement library.** MP tasks run PowerPC code (the
application's), share guest memory with everything else, and the system
itself relies on kernel-level MP calls. A host thread can only run guest
code if it is a guest CPU. Re-implementing MPLibrary in the host would
also replace Apple's nanokernel, against the "run Apple's real code"
decision. **The faithful mapping is guest CPUs on host threads**
(suggestion 3); MP tasks then reach host cores through Apple's own
scheduler. A probe suite for the MP API is still worth writing now
(task create/terminate, queues, semaphores, critical regions, event
groups, `MPProcessors`). It must give the same answers with one and with
several CPUs.

### 2. Parallel JIT compilation

**Yes, in the tier-1/AOT design.** TCG translates on the vCPU thread when
a block is first needed, and that stays (it is fast and is the
correctness baseline). The planned `encore-aot` compiler is a separate
program, so it can use every core to precompile PEF fragments (all 667
fragments on the reference disc are known statically) and hot regions in
the background. Translations are installed only when ready.

### 3. Multicore guest execution

**Yes, as an opt-in "dual/quad G4" mode, later.** Requirements:

* macrt built from the 64-bit target (or MTTCG validated and enabled for
  the 32-bit one), with one host thread per vCPU;
* the `paravirt` machine able to start secondary CPUs and keep their time
  bases in sync without Apple's GPIO dance. That needs either our own
  clean-room CPU plug-in for the `paravirt` machine (interface to be
  researched from published MP SDK material) or emulating what Apple's
  plug-in expects;
* at most four CPUs (the plug-in limit; Mac OS 9 never shipped on more);
* EncoreOS code that is already per-vCPU safe: lazy FPSCR state lives in
  each CPU's state; the known-single FPR mask is thread-local to the
  translating thread; the inline jump-cache probe uses each vCPU's own
  cache and the same validity checks as QEMU's helper.

Expected gain: real for MP-task software (encoders, renderers, the audio
DSP plug-ins), none for blue-task code.

### 4. Asynchronous system services

**Already the architecture.** virtio devices are serviced outside the vCPU
thread; graphics, audio, networking, Bluetooth, Wi-Fi, Flatpak and
controllers live in host processes behind `encored` and the compositor.
The rule to keep: never make the vCPU thread wait for a host service.
Requests are queued, completions come back as interrupts. Disc reads in
the boot path (resource loading) already go through virtio-blk with host
I/O threads.

### 5. Extended multiprocessing mode

**Running blue-task code in parallel is not safe.** The Toolbox is not
reentrant, cooperative applications assume they are not preempted, and
68k code cannot leave the blue task. An extended mode that changes
this would break software in ways that cannot be tested exhaustively.
Two safe variants worth keeping in mind:

* more guest CPUs than Apple shipped, capped by the CPU plug-in at four;
* separate Mac OS 9 instances for independent heavy applications, each
  in its own VM. That loses shared clipboard, Apple events and file
  locking unless `encored` bridges them; speculative.

## Architectural choices worth preparing now

| Item | Why | When |
|---|---|---|
| Keep all new emulator state per CPU (as done for lazy FPSCR, the FPR mask and the jump-cache probe) | MTTCG later without rework | ongoing |
| macrt stays `qemu-system-ppc` (32-bit target); PPC32 MTTCG is enabled there after the fixes below, not by switching binaries | The blocker is in the 32-bit MMU path, which both binaries share | decided 2026-12-17 |
| Probe suite for MP Services, run with 1 and N CPUs | Parity test for any multicore mode | with M4 parity work |
| `paravirt` machine: CPU start and time-base sync designed for N CPUs from the start | Avoids the `mac99` SMP problems | M3 design |
| Determinism: oracle and probe runs stay single-CPU by default | MTTCG is not deterministic; differential testing needs repeatable runs | always |

## PPC32 MTTCG investigation (2026-12-17)

Question from the project owner: what exactly stops upstream QEMU 10.2.4
from running our 32-bit PowerPC guest (G4, `mac99`, Mac OS 9) with one
host thread per vCPU, can it be made safe, and how does that compare with
other ways of running MP tasks concurrently? The 32-bit Mac OS 9
environment stays the primary target; a 64-bit guest is not an option
(Mac OS 9 does not run on the 970/G5 anyway).

### What actually gates it

1. **The flag.** `target/ppc/cpu_init.c` sets
   `.mttcg_supported = TARGET_LONG_BITS == 64`. `TARGET_LONG_BITS` is a
   property of the emulator binary: 64 in `qemu-system-ppc64`, 32 in
   `qemu-system-ppc`. It says nothing about the host (both binaries are
   64-bit x86-64 programs here) or the guest CPU (a G4 is a 32-bit CPU in
   either binary). History: MTTCG was enabled for ppc64 in 2017 after the
   atomics, barrier and `tlbie` work was done and tested for 64-bit server
   CPUs (POWER7–9, pseries); nobody did the equivalent validation for the
   32-bit side, and the 2019 Launchpad request for ppc32 MTTCG expired.
   The flag only sets the default: `-accel tcg,thread=multi` still runs
   with a "not yet converted" warning.
2. **The machine.** `mac99` sets `max_cpus = 1` ("SMP is not supported
   currently"). Behind that: OpenBIOS describes and starts one CPU, the
   KeyLargo GPIOs Apple's CPU plug-in uses to release and synchronise the
   second CPU are not modelled, and Mac OS 9 needs the plug-in to bring up
   any extra CPU. These block SMP in any form, threaded or not.
3. **The real correctness bug: `tlbie` is never broadcast on 32-bit hash
   MMUs.** In `mmu_helper.c`, `ppc_tlb_invalidate_one()` for
   `POWERPC_MMU_32B` (G3/G4) only sets `TLB_NEED_LOCAL_FLUSH`, and the
   following `sync`/`isync` flushes only the issuing CPU's soft TLB.
   `tlbsync` is a no-op outside BookE. On a real dual G4 the bus
   broadcasts `tlbie` to every CPU, and the kernel relies on that after
   changing a page-table entry. Under QEMU, CPU 1 would keep a stale
   translation after CPU 0 unmaps or remaps a page: silent memory
   corruption. The 64-bit path (`helper_tlbie_isa300`, `TLB_NEED_GLOBAL_FLUSH`,
   `tlb_flush_*_all_cpus_synced`) does broadcast. **This bug is in the
   32-bit MMU code that both binaries share**, so `qemu-system-ppc64
   -cpu G4 -smp 2` with MTTCG has it too. Switching binaries buys the flag,
   not the safety.

What is already fine for 32-bit: `lwarx`/`stwcx.` use host
compare-and-swap on the reserved value (same scheme as ppc64; the known
ABA relaxation is harmless for lock and counter code); `sync` and
`eieio` emit TCG barriers, and the guest declares a weak memory order so
TCG adds the store→load fence x86 needs; `isync` ends the block;
segment registers and BATs are per CPU and their flushes are rightly
local; the decrementer and time base are per CPU, derived from one host
clock.

### Making PPC32 MTTCG safe (macrt, M3+)

Ordered; each step is testable on its own.

1. **N CPUs in the `paravirt` machine, single-threaded first** (QEMU's
   round-robin TCG). Needs a CPU start path and our own CPU plug-in
   (below). Gives MP behaviour with no host concurrency, so MP probes can
   run with 1 and N CPUs and still compare against each other.
2. **Our own CPU plug-in (`cpup`)**, written clean-room. The interface is
   the SIGP selector set in Apple's own published xnu sources
   (`osfmk/ppc/POWERMAC/mp/MPPlugIn.h`, APSL: `kStartProcessor`,
   `kSynchClock`, `kProcessorState`, …), from when Mac OS X used the same
   plug-in model. `kStartProcessor` becomes a paravirt request to macrt
   ("start vCPU n at address a with r3 = p"); `kSynchClock` is trivial
   because all vCPU time bases come from one host clock. Elliot Nunn's
   NanoKernel reconstruction (powermac-rom) also describes the mechanism,
   but it is derived from disassembly: we may read it to understand
   behaviour, nothing from it enters the repository (clean-room.md).
   Cap at 4 CPUs to match what the NanoKernel and Apple's software expect.
3. **Broadcast `tlbie` for `POWERPC_MMU_32B` when there is more than one
   CPU**: set `TLB_NEED_GLOBAL_FLUSH` as well, and let `sync`/`isync`/
   `tlbsync` perform `tlb_flush_all_cpus_synced`. Whole-TLB, not per
   page, because 74xx `tlbie` invalidates a congruence class and the OS
   relies on that. `tlbia` likewise.
4. **Audit the rest of the 32-bit paths for cross-CPU state**: reservation
   loss on interrupts and on another CPU's store (QEMU only checks the
   value), `dcbz`/`dcba` atomicity per 32-byte line, `icbi` (TB
   invalidation is already global through page tracking), HID0/HID1
   address-broadcast bits, MSR[EE] and the OpenPIC per-CPU registers and
   IPIs (`hw/intc/openpic.c` already has per-CPU state and IPI vectors).
5. **EncoreOS's own changes**: the SMC fast path (code byte range) is
   already off under MTTCG; making it MTTCG-safe needs the page lock or
   atomics. The planned per-page `icbi` mode must broadcast invalidation.
   Lazy FPSCR, the known-single FPR mask and the inline jump-cache probe
   are per vCPU / per translating thread already.
6. **Flip `mttcg_supported` for the 32-bit target in macrt only** once
   1–5 pass the tests below. Default stays one vCPU.

Synchronisation requirements, summarised: cross-vCPU TLB shootdown
(stop-the-world `async_safe_run_on_cpu`) for `tlbie`/`tlbia`; atomic
reservation stores; host fences for `sync`; global TB invalidation under
QEMU's page locks; IPIs through OpenPIC; one time base.

### Testing

* MP Services probe suite run with 1, 2 and 4 CPUs (results must match).
* Litmus tests for the G4 barrier set (`sync`, `eieio`, `isync`, no
  `lwsync` on 74xx): message passing, store buffering, load buffering,
  with and without barriers. Forbidden outcomes must never appear;
  allowed ones may.
* A shootdown torture app: one MP task remaps pages (MPAllocate/
  MPFree, logical-memory calls) while others read them.
* Long soak runs of MP-aware software (encoders, renderers) compared
  byte-for-byte with 1-CPU output.
* Oracle and probe runs stay single-CPU and deterministic.

### Alternatives compared

| Approach | Guest compatibility | Speed-up for MP tasks | Cost / risk |
|---|---|---|---|
| **PPC32 MTTCG in macrt (`qemu-system-ppc`, steps above)** | Apple's NanoKernel schedules MP tasks exactly as on a dual G4 | Near-linear per vCPU for compute-bound MP tasks | Moderate: tlbie broadcast, CPU plug-in, audit; recommended |
| `qemu-system-ppc64` running a G4 | Same as above once fixed | Same | Same fixes needed, plus rebasing our patch onto a 64-bit `target_ulong` build (address narrowing on every access); no benefit |
| Round-robin SMP (one host thread) | Full | None | Small; the first step and a permanent compatibility mode |
| MPLibrary re-implemented on host threads | Breaks: MP tasks run guest code; the kernel itself uses MP calls | — | Rejected (see suggestion 1) |
| Separate Mac OS 9 instances per heavy app | Each instance is faithful; cross-app features need bridging | Whole-app parallelism | Memory and integration cost; speculative |
| 64-bit guest (970/G5) | Mac OS 9 does not run on it | — | Rejected |

### Expected performance

* Blue-task code (Finder, games, most apps): unchanged, or slightly slower
  with MTTCG enabled (fences on `sync`, locked TB invalidation, no SMC
  fast path). This is why one vCPU stays the default and N CPUs is an
  opt-in per app through the compatibility database.
* MP tasks: each vCPU runs at single-CPU speed, so two vCPUs approach 2×
  for compute-bound MP work (encoders, renderers, Apple's audio DSP
  plug-ins), minus TLB shootdowns. Mac OS 9 issues `tlbie` mainly when
  memory is mapped or unmapped (VM, MP stacks, logical-memory calls), so
  shootdowns should be rare outside allocation-heavy phases: to be
  measured with a counter before step 6.

### Independent of guest SMP

Host-side parallelism needs none of this and stays available with one
vCPU: `encore-aot` precompiles fragments on every core in a separate
process; virtio backends run in QEMU I/O threads; graphics, audio,
networking and other services run in `encored` and the compositor.

### Decision

Keep `macrt` on the 32-bit target. Do not switch to `qemu-system-ppc64`
or a 64-bit guest for multicore. Build N-CPU support in the order above,
starting with round-robin SMP and a clean-room CPU plug-in; enable
threads only after the `tlbie` broadcast fix and the tests pass. None of
this blocks M3: the first `paravirt` machine is single-CPU but keeps CPU
start and time base designed for N CPUs.
