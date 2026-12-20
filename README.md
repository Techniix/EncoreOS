# EncoreOS

EncoreOS turns a Mac OS 9 install disc you own into a bootable ISO for
ordinary x86-64 PCs. The PC boots straight to the Platinum desktop and
runs Apple's real Finder, System and applications.

It does this without re-implementing Mac OS. Apple's own PowerPC code from
your disc is translated to x86-64 by a binary translator built on QEMU's
TCG, inside a *paravirtual Mac*: one Linux process with no emulated Apple
chips. Every device OS 9 sees is a small virtio device with a native
Mac OS driver, backed by Linux (DRM/KMS with Mesa, libinput, PipeWire,
files and networking). Native fast paths for hot Toolbox calls and
GPU forwarding for OpenGL, RAVE, Glide and DrawSprocket come later, each
checked against a real Mac OS 9 by a differential test suite.

> Status: early. The disc pipeline and Finder dependency audit (M1) are
> verified on a real Mac OS 9.2.2 disc, and the oracle VM (M2) boots that
> disc under QEMU and runs EncoreOS's own Mac apps. The EncoreOS runtime
> itself (M3) is not started. See [Roadmap](#roadmap) and the
> [project tracker](docs/PROJECT.md).

Beyond Mac software, EncoreOS runs modern Linux programs from Flathub in
real Platinum windows. It also ships its own Mac apps: Backstage, a
hardware inspector; Repertoire, an app manager; and control panels for
things Mac OS 9 never had, such as Wi-Fi, Bluetooth and HDR. See
[docs/design/system-apps.md](docs/design/system-apps.md). Games get modern
controllers through InputSprocket, flicker-free scaled display modes, and
an SDL port for native apps: see
[docs/design/games-and-input.md](docs/design/games-and-input.md).
From power-on the PC behaves like a Mac: a startup chime, the Happy Mac,
and the familiar startup key combinations for advanced options
([docs/design/boot-experience.md](docs/design/boot-experience.md)).

## Repository layout

| Path | What lives there | Milestone |
| --- | --- | --- |
| `tools/` | Python package `encoreos`: disc readers, Mac file-format parsers, ISO pipeline, audit | M1 |
| `probe/` | Retro68-built API probe app and the oracle-VM harness | M2 |
| `macrt/` | The runtime: QEMU PowerPC TCG fork with a paravirtual machine | M3+ |
| `guest/` | Native Mac OS drivers and shim libraries (virtio, sound, network, 3D) | M5+ |
| `os/` | Buildroot configuration and the bootable ISO generator | M6 |
| `docs/` | Design notes, clean-room rules | |

## What works today

The `encoreos` tool reads Apple disc images directly. It needs no root,
loop mounts or kernel HFS drivers:

- Apple Partition Map images, including CD masters whose block sizes
  disagree with their partition map;
- HFS volumes, HFS+ / HFSX volumes, and HFS wrappers around HFS+;
- data and resource forks, with extents-overflow files on both formats.

It understands resource forks, `vers`, `cfrg` and PEF containers
(imports, exports and pattern-initialized data), and it writes AppleDouble
sidecars so resource forks survive on Linux filesystems.

```sh
cd tools
pip install -e '.[audit,test]'

encoreos inspect "Mac OS 9.2.2.iso"          # volumes, System Folder, versions
encoreos verify "Mac OS 9.2.2.iso"           # find damaged files before anything else
encoreos ls "Mac OS 9.2.2.iso" "System Folder"
encoreos extract "Mac OS 9.2.2.iso" build/os9  # System Folder + manifest.json
encoreos audit build/os9 --interfaces multiversal/defs --rom
# optional: also index Apple's Universal Interfaces 3.4 from your own MPW
encoreos audit build/os9 --interfaces multiversal/defs \
    --headers "MPW/Interfaces&Libraries/Interfaces/CIncludes" --rom
encoreos fpcensus build/os9 --rom              # FP/AltiVec use, FPSCR reads
```

`audit` reports every library and symbol Apple's Finder imports, which
library on your disc provides it, which imports are missing from their
provider (private calls), which ones are documented in
[Multiversal](https://github.com/autc04/multiversal) or in C headers you
supply (Multiversal stops short of OS 8/9 APIs like the Appearance
Manager), and a heuristic count
of the 68k traps in its code resources. With `--rom`, the libraries inside
the `Mac OS ROM` file are unpacked with
[tbxi](https://github.com/elliotnunn/tbxi) and included.

### The oracle VM

The oracle is real Mac OS 9 running under QEMU, used as the reference
EncoreOS is tested against. It needs `qemu-system-ppc` and hfsutils.

```sh
# Make a bootable image from your disc. Discs without driver partitions
# (such as bare-HFS images) borrow them from a second disc you own.
encoreos oracle mkboot "Mac OS 9.2.2.iso" oracle.img --drivers-from "Other CD.iso"

# Boot it, run Mac apps from Startup Items, collect what they write to
# the "Results" volume (a virtual USB disk).
encoreos oracle run oracle.img EncoreOSHello.bin --expect "EncoreOS hello.out"
```

Guest apps are built with [Retro68](https://github.com/autc04/Retro68); the
`guest` CI workflow builds them with the official `ghcr.io/autc04/retro68`
container:

```sh
docker run --rm -v "$PWD:/src" ghcr.io/autc04/retro68 sh -c \
  'cmake -S /src/probe/hello -B /tmp/b -DCMAKE_TOOLCHAIN_FILE=/Retro68-build/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake && cmake --build /tmp/b'
```

### Probes

Probe suites (`probe/suites/*.yaml`) are small C snippets that call
Toolbox routines with fixed inputs and record the results. They run on
real Mac OS in the oracle and become the baselines EncoreOS must match:

```sh
encoreos probe gen probe/suites/*.yaml -o build/probe-src
# build with Retro68 (see .github/workflows/guest.yml), then:
encoreos oracle run oracle.img build/probe/probe_*.bin \
    --expect probe-regions.done --collect run/
encoreos probe diff probe/baselines/9.2.2-emac/probe-regions.jsonl run/probe-regions.jsonl
```

Booting takes 40 s or more. To skip it, save a booted VM once with the
EncoreOS Launcher (`probe/launcher`) in Startup Items, then run apps
against the snapshot. The Launcher waits for the Results volume and
runs every app in its `Run` folder:

```sh
encoreos oracle snapshot oracle.img EncoreOSLauncher.bin snap/
encoreos oracle run --snapshot snap/ build/probe/probe_*.bin \
    --expect probe-regions.done --collect run/
```

A snapshot only restores with the QEMU build that saved it.

`encoreos profile` measures a session for optimisation work: host CPU
time and wake-ups per QEMU thread, optionally the top host symbols from
`perf`, and the results of benchmark apps, as `profile.json` and
`profile.md`:

```sh
encoreos profile --snapshot snap/ --seconds 60 --perf --out prof-idle/
encoreos profile --snapshot snap/ EncoreOSCPUBench.bin --perf --out prof-cpu/
```

### Tests

```sh
cd tools && python -m pytest
```

The suite builds synthetic discs. HFS images come from hfsutils, an
independent implementation. HFS+ images come from a test-only writer and
are checked by `fsck.hfsplus` before the reader sees them. No Apple
software is used or needed. On Debian or Ubuntu:
`apt install hfsutils hfsprogs`.

## Your disc, your copy

EncoreOS ships no Apple code, ROMs or resources, and the repository and CI
never contain any. The build reads the disc image you point it at, on your
machine. The `Mac OS ROM` file the runtime needs is taken from the same
disc as the Finder and System. See [docs/clean-room.md](docs/clean-room.md)
for the rules that keep the project's own code independent.

## Roadmap

| Milestone | Gate |
| --- | --- |
| M0 Scaffolding | CI builds a Retro68 PEF app and runs it under QEMU `mac99` |
| M1 Disc pipeline and static audit | Manifest of the System Folder and a ranked Finder import list from a real disc |
| M2 Oracle VM and probe framework | 200+ probe cases run deterministically on Mac OS 9.2.2 under QEMU |
| M3 Headless Finder boot in `macrt` | Finder desktop with no Apple chip models in the machine |
| M4 Differential parity | No probe mismatches in the top 500 Finder imports |
| M5 Linux front end | Finder on a real monitor with sound |
| M6 Bare-metal ISO generator | `make iso ISO=<disc>` boots a PC to the desktop in under 30 s |
| M7 Networking and 3D | Classilla browses; an OpenGL game runs accelerated |
| M8 Native Toolbox overlay | Overlays pass their probes and speed up benchmark apps |
| M9 Linux app integration | Firefox from Flathub runs in a Platinum window, with copy and paste to SimpleText |
| M10 System apps and control panels | Join Wi-Fi, pair a Bluetooth controller and turn on HDR without leaving Mac OS |
| M11 Native x86-64 apps | An x86-64 code fragment opens a Toolbox window |
| M12 Games, controllers, SDL, media | An InputSprocket game played with a DualSense at native resolution |

A performance track (direct-mapped guest memory, an OS 9-tuned JIT,
AltiVec on SSE/AVX, API remoting) runs alongside, from M3 on.

## Thanks

- **Infinite Mac** by Mihai Parparita ([infinitemac.org](https://infinitemac.org),
  [source](https://github.com/mihaip/infinite-mac), Apache-2.0): EncoreOS can
  fetch its *Infinite HD* software collection from the site when you turn it on
  in the EncoreOS control panel. It is not part of EncoreOS's downloads.
- **netatalk**, **WRP** (Antoni Sawicki), **wlroots**, **classicvirtio**
  (Elliot Nunn), **Retro68** (Wolfgang Thaller), **QEMU** and the other projects
  listed in `docs/PROJECT.md` ("Reuse audit").

## Licence

GPL-2.0-or-later (see `COPYING`), which keeps the project compatible with
QEMU's GPL-2.0-only code in `macrt/`. Code that runs inside Mac OS
(`guest/`, `probe/`) is built with Retro68 and is a separate work.
