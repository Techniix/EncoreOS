# macrt/

The EncoreOS runtime: upstream QEMU's PowerPC TCG at a pinned release
plus a patch series, built by `build.sh`. QEMU is GPL-2.0-only, so no
GPL-3 code may be linked into macrt.

| File | What it is |
|---|---|
| `qemu.pin` | Upstream version, tag and commit (QEMU 10.2.4) |
| `patches/series` | Patches in the order `build.sh` applies them |
| `patches/0001-tcg-ppc-encoreos-fast-paths.patch` | Host-FP TCG opcodes and guarded FP fast paths, lazy FPSCR, AltiVec float/vperm on SSE/FMA/SSSE3, inline jump-cache probe for indirect branches, BAT flush threshold, SMC code-range fast path. Background and measurements: `docs/design/ppc-fpu.md`, `docs/design/translation-roadmap.md` |
| `patches/0002-hw-ppc-add-encoreos-paravirt-machine.patch` | The `paravirt` machine (`hw/ppc/encore_paravirt.c`) |
| `build.sh` | Clone or reuse a clean checkout at the pinned commit, apply the series, configure, build |

```sh
macrt/build.sh                      # clones into build/macrt/qemu
macrt/build.sh ~/src/qemu /tmp/out  # existing clean checkout at v10.2.4
```

The result runs the oracle on the new machine:

```sh
ENCOREOS_QEMU=build/macrt/out/qemu-system-ppc ENCOREOS_MACHINE=paravirt \
    encoreos oracle run oracle.img build/probe/probe_*.bin ...
```

## The `paravirt` machine

Goal for M3: RAM, interrupt controller, time base and virtio devices
only, booting the user's own `Mac OS ROM` file. It starts as a trimmed
`mac99` so Mac OS 9 boots on it from the first commit, and each later
step is checked with the probe suites:

1. **Step 0 (done):** 32-bit G3/G4 only, PMU with USB input, no direct
   kernel loading, no KVM paths; OpenBIOS still sees a Mac99. Boots
   9.2.2; all 467 probe cases match the baselines.
2. Replace Apple chip models one at a time (Uni-N/KeyLargo, MacIO, PMU,
   sungem, the VGA NDRV) with virtio devices and EncoreOS guest drivers.
3. Replace OpenBIOS with an EncoreOS loader for the user's ROM (tbxi
   patches).

## Working on the patches

Keep a checkout with the series applied (`git apply` each patch), work
there, then regenerate the patch you changed with `git diff` restricted to
its files, as the commit history of this directory shows. Every patch must
apply to the pinned commit in series order; CI checks that by building.
