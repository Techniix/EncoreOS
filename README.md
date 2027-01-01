# EncoreOS

EncoreOS turns a Mac OS 9 install disc you own into a system that starts an
ordinary x86-64 PC. The PC boots straight to the Platinum desktop and runs
Apple's real Finder, System and applications, with Linux underneath
looking after the hardware.

It does this without re-implementing Mac OS. Apple's own PowerPC code from
your disc is translated to x86-64 by `macrt`, a runtime built on QEMU's
TCG, inside a *paravirtual Mac*: one Linux process whose disk, network,
sound, keyboard and mouse are virtio devices with native Mac OS drivers.
A daemon on the Linux side, `encored`, lets programs in Mac OS reach the
PC's Wi-Fi, disks, printers, controllers and Linux applications.

> **Status (December 2026): preview.** EncoreOS installs Mac OS 9.2.2 from
> your disc, starts from a USB stick or the PC's disk, and can be used.
> Previews are on the [Releases](https://github.com/Techniix/EncoreOS/releases)
> page. It has run on very few real PCs so far (mainly one Acer Nitro 5
> laptop); most features have been checked only in virtual machines.
> Expect rough edges, and back up a PC before installing on its disk.

## Try it

You need a PC (x86-64, BIOS or UEFI), a USB stick of 4 GB or more, which
will be erased, and a disc image of your own Mac OS 9 install CD. Versions
9.0.4 to 9.2.2 are meant to work; only an eMac 9.2.2 CD has been tested.

1. Download the EncoreOS Media Creator for Windows, macOS or Linux from
   the newest [preview](https://github.com/Techniix/EncoreOS/releases).
2. Choose your disc image and the stick, and let it write and verify.
3. Start the PC from the stick. EncoreOS runs Apple's installer from your
   disc; click **Agree** on Apple's licence, and Mac OS starts when it is
   done.

A stick of 8 GB or more keeps Mac OS, your files and settings. *Install
EncoreOS* puts the system on the PC's own disk. Each preview's notes list
what is new and what is known not to work.

## What works today

- **Starting up:** BIOS and UEFI, a startup chime and Happy Mac, the
  Mac's startup keys, a chooser that also lists the PC's other systems
  (hold Option), installation to a disk, updates, and *Restore Points*
  that take Macintosh HD back to how it was, also from a USB backup.
- **Mac OS on the PC:** display at the monitor's own size, sound, wired
  network, printing, clock, shut down and restart.
- **Networks and disks:** a Wi-Fi control panel and Control Strip module,
  the PC's own disks and USB sticks on the desktop, and SMB shares.
- **The web:** a gateway that lets old browsers open HTTPS sites, and an
  optional mode in which Chromium draws modern pages for them.
- **Linux applications** in Platinum windows, installed from Flathub or
  Debian inside Mac OS, with their own Finder icons, copy and paste, and
  documents opened from the Finder.
- **Programs and control panels of its own:** EncoreOS, Wi-Fi, Bluetooth,
  Game Controllers, Real Hardware, PC Monitor, Backstage (the real PC, part by part), Prompter (a terminal), Network Shares, Software Library, EncoreOS
  Update and more.
- **Games:** modern controllers through InputSprocket or as keyboard keys,
  and optional 3D through an emulated ATI Radeon (the Quake III Arena demo
  runs).
- **Native x86-64 applications** that open real Mac OS windows, with an
  [SDK](docs/native-sdk.md) for C and C++.

**Not there yet:** sleep, Bluetooth, touchpads and most graphics and Wi-Fi
cards still need testing on real PCs; the touchpad of the test laptop did
not work with the last image tried on it. HDR, a hardware
inspector made for Mac OS, native replacements for slow Toolbox calls, and
SDL are planned, not built. The [project tracker](docs/PROJECT.md) has the
full list, item by item, with how each one was checked.

## Repository layout

| Path | What lives there |
| --- | --- |
| `macrt/` | The runtime: patches to QEMU and the paravirtual machine |
| `guest/` | Mac OS side: drivers, firmware, Bridge library, web programs |
| `host/` | Linux side: `encored`, the window server for Linux applications, the web gateway, native programs |
| `bridge/` | Description of the calls between Mac OS and Linux; stubs are generated from it |
| `os/` | The system image (Buildroot), EncoreOS's Mac programs and control panels, Setup, the Media Creator |
| `iso/` | Boot loader, startup screens and the bootable image |
| `sdk/` | SDK for native x86-64 applications. Grace & Dread, the bundled game made with it, has a repository of its own (`os/grace-dread.pin` names the version) |
| `tools/` | Python package `encoreos`: disc readers, installer and updater logic, audit, test machines |
| `probe/` | Programs that record how real Mac OS behaves, and their results |
| `docs/`, `research/` | Design notes, clean-room rules, tracker, experiments |

CI builds the system image, the Mac programs, the runtime and the Media
Creator; see [docs/ci.md](docs/ci.md). One part of the build, the display
extension and guest drivers, needs Apple's Universal Interfaces, which you
supply yourself.

## The `encoreos` tool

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

A milestone is reached when its gate has been checked, not when its parts
exist. Work on several runs side by side.

| Milestone | Gate | State |
| --- | --- | --- |
| M0 Scaffolding | CI builds a Retro68 PEF app and it runs under QEMU `mac99` | Reached |
| M1 Disc pipeline and static audit | Manifest of the System Folder and a ranked Finder import list from a real disc | Reached |
| M2 Oracle VM and probe framework | 200+ probe cases run deterministically on Mac OS 9.2.2 under QEMU | Reached |
| M3 Finder boot in `macrt` | 9.0.4 and 9.2.2 reach the Finder with no Apple chip models in the machine | 9.2.2 runs; 9.0.4 not tried yet |
| M4 Differential parity | No probe mismatches in the top 500 Finder imports | 655 probe cases match; Finder sessions to do |
| M5 Linux front end | Finder on a real monitor with sound | Reached |
| M6 Bootable system | A PC starts to the desktop in under 30 s | Works from stick and disk; speed gate open |
| M7 Networking and 3D | Classilla browses; an OpenGL game runs accelerated | Mostly built; to check on real graphics cards |
| M8 Native Toolbox overlay | Overlays pass their probes and speed up benchmark apps | Call mechanism only |
| M9 Linux app integration | Firefox from Flathub runs in a Platinum window, with copy and paste to SimpleText | Mostly built; gate open |
| M10 System apps and control panels | Join Wi-Fi, pair a Bluetooth controller and turn on HDR without leaving Mac OS | Wi-Fi and Bluetooth panels built; no HDR |
| M11 Native x86-64 apps | An x86-64 program opens a Toolbox window | Reached |
| M12 Games, controllers, SDL, media | An InputSprocket game played with a DualSense at native resolution | Controllers built; SDL and media to do |

A performance track runs alongside. Faster floating point, AltiVec,
branches and code-page handling are in; more than one processor is not.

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
