# Multicore hosts and Mac OS 9

Status: audit and plan (2026-12-17). Nothing here is scheduled ahead of the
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
  only when `TARGET_LONG_BITS == 64`, i.e. `qemu-system-ppc64`, which can
  also run 32-bit G4 machines. `qemu-system-ppc` always runs on one host
  thread.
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
| Decide `qemu-system-ppc64` vs enabling MTTCG for 32-bit when forking macrt (M3) | Single-threaded TCG otherwise | M3 |
| Probe suite for MP Services, run with 1 and N CPUs | Parity test for any multicore mode | with M4 parity work |
| `paravirt` machine: CPU start and time-base sync designed for N CPUs from the start | Avoids the `mac99` SMP problems | M3 design |
| Determinism: oracle and probe runs stay single-CPU by default | MTTCG is not deterministic; differential testing needs repeatable runs | always |
