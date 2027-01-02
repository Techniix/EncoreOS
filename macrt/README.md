# macrt/

The EncoreOS runtime: upstream QEMU's PowerPC TCG at a pinned release
plus a patch series, built by `build.sh`. QEMU is GPL-2.0-only, so no
GPL-3 code may be linked into macrt.

| File | What it is |
|---|---|
| `qemu.pin` | Upstream version, tag and commit (QEMU 10.2.4) |
| `patches/series` | Patches in the order `build.sh` applies them |
| `patches/0001-…` | TCG: host FP opcodes (fadd/fsub/fmul/fdiv/fma_f64, fround32_f64), x86-64 backend |
| `patches/0002-…` | accel/tcg: inline jump-cache probe for indirect branches; used by target/ppc |
| `patches/0003-…` | target/ppc: host-FPU fast path for scalar FP, lazy FPSCR, known-single FPRs, inline lfs/stfs |
| `patches/0004-…` | target/ppc: AltiVec float ops on SSE/FMA, vperm on SSSE3 |
| `patches/0005-…` | target/ppc: full TLB flush for BAT changes above 16 pages |
| `patches/0006-…` | accel/tcg: skip the SMC slow path for writes outside a page's code range |
| `patches/0007-…` | accel/tcg + target/ppc: per-page icbi mode for pages shared by code and data (`ENCOREOS_ICBI_MODE=0` disables) |
| `patches/0008-…` | hw/usb/hcd-ohci: 16-frame batches while nothing is attached (`ENCOREOS_OHCI_IDLE=0` disables) |
| `patches/0009-…` | hw/ppc: the `paravirt` machine (`hw/ppc/encore_paravirt.c`); `usb-input=off` drops the USB keyboard/mouse for virtio input |
| `patches/0010-…` to `0036-…` | Idle detection, the Radeon and its fixes, display scaling, hypercall, game pads, Linux windows, PRAM, more FP and AltiVec: see each patch's message |
| `patches/0037-…` | accel/tcg: a cheaper store into pages that hold translated code (from RetroBoot) |
| `patches/0038-…` | target/ppc: translations of the last five address spaces kept (from RetroBoot; `-cpu g4,mmu-contexts=off` disables) |
| `patches/0039-…` | hw/display/ati: textures sampled from what the card has just drawn (from RetroBoot) |
| `patches/0040-…` | target/ppc: cached destinations for cross-page branches, blr and bctr (after RetroBoot; `fast-branch=off` disables) |
| `patches/0041-…` | target/ppc: AltiVec's multiply-sums and sums across on SSE2 |
| `patches/0042-…` | accel/tcg: an invalidated translation gives up its own branch slots only (0040) |
| `patches/0043-…` | mac_dbdma: a stopped channel that is woken fetches its command again |
| `patches/0044-…` | escc, macio: DMA, line speed and clear-to-send for the two serial ports of New World Macs |
| `patches/0045-…` | escc: a serial port changes its device while running; DTR and break |
| `patches/0046-…` | target/ppc: fres and frsqrte on the host, fsel and lfs inline, better |
| `patches/0047-…` | target/ppc: vlogefp on the host, shorter vrefp, vrsqrtefp and stfs |
| `patches/0048-…` | chardev/serial: `O_NOCTTY` (a port taken away ended macrt), and DTR of a pseudo-terminal as HUPCL |
| `patches/0049-…` | virtio-blk, file-posix: small reads completed at once, without another thread (Mac OS starts in 7.9 s, was 9.4) |
| `patches/0050-…` | hw/display/ati: depth interpolated in window coordinates (surfaces drawn in several passes were hatched) |
| `patches/0051-…` | ui/sdl2: Linux windows also with the standard display, whose screen is in the other byte order (they stayed green) |
| `patches/0052-…` | hw/usb/hcd-ohci: EncoreOS's game pad slots without a controller no longer keep the USB frame timer at 1,000 a second |
| `patches/0053-…` | hw/display/ati: QuickDraw's copies from memory 2.5 to 24 times faster (store-multiples into the card in one piece, pictures between depths converted in VRAM; `research/quickdraw`) |
| `patches/0054-…` | target/ppc: exceptions and rfi without QEMU's big lock when nothing is pending (EventAvail 5.8 to 3.9 us) |
| `patches/0055-…` | target/ppc: one address look-up for a store-multiple into the card (small QuickDraw copies 12 % faster) |
| `patches/0056-…` | ui/sdl2: Linux windows and native surfaces also on Mac screens of thousands and 256 colours |

Each patch builds on its own in series order (checked when the series
was split) and carries a full commit message with the reasoning and
measurements. Background: `docs/design/ppc-fpu.md`,
`docs/design/translation-roadmap.md`.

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
   9.2.2; all probe cases match the baselines.
   **Step 1 (done):** input through virtio (`usb-input=off`, EncoreOS's
   virtio-input driver for pointer and keyboard). The OHCI controller
   stays because Mac OS 9 doesn't boot without one; it idles in 16-frame
   batches while nothing is attached.
2. Replace Apple chip models one at a time (Uni-N/KeyLargo, MacIO, PMU,
   sungem, the VGA NDRV) with virtio devices and EncoreOS guest drivers.
3. Replace OpenBIOS with an EncoreOS loader for the user's ROM (tbxi
   patches).

## Working on the patches

Keep a QEMU clone with a branch at the pinned tag and one commit per
patch (`git am macrt/patches/0*.patch`). Change it with ordinary commits,
`git commit --fixup` plus `git rebase --autosquash` for fixes to an
existing patch, then regenerate the series:

```sh
git format-patch --no-signature --zero-commit -o macrt/patches v10.2.4..HEAD
ls macrt/patches/0*.patch | xargs -n1 basename > macrt/patches/series
```

Every patch must apply to the pinned commit in series order; CI checks
that by building.
