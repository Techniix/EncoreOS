# EncoreOS Media Creator

*Owner request, 2026-12-18: the media creator is themed for Mac OS 9 — a
Mac OS 9 window like the installer — and runs on Windows, Mac OS X,
Mac OS 9 and Linux.*

The Media Creator is the program a user runs on the computer they have
today to make EncoreOS install media from their own Mac OS 9 disc. It is
the first thing of EncoreOS anyone sees, so it follows rule 8: it looks
and behaves like a Mac OS 9 application on every system, not like a
Windows wizard or a GTK dialog.

## What it does

1. **Choose your Mac OS disc.** A disc image file (.iso, .toast, .dmg,
   .img, .cdr) or, where the system can read it, the CD in a drive. The
   creator opens it and checks it: an HFS or HFS+ volume (bare or inside
   an Apple partition map) with a System Folder, a "Mac OS ROM" file, and
   a Mac OS version EncoreOS supports (9.0.4–9.2.2 at first). The pane
   shows the disc's name and version, or says plainly what is wrong.
2. **Choose where to put EncoreOS.** A USB stick (listed by name and
   size; internal disks are never listed) or a disk image file (for a
   virtual machine or for writing later with another tool).
3. **Create.** Erase-warning alert in Mac OS 9 style ("All information
   on the disk 'SanDisk Ultra' will be lost"), then a progress bar.
4. **Done.** Instructions for starting a PC from the stick (hold the
   boot-menu key; on EncoreOS media hold Option for the Startup Disk
   chooser).

### What goes on the stick

The stick is laid out like `iso/install-disk-proto.sh` does for an
internal disk: GPT with a protective MBR, a BIOS boot partition, a FAT32
EFI system partition with GRUB for BIOS and UEFI, the kernel and
initramfs, and a data partition holding:

- the **EncoreOS base**: everything of ours (macrt, firmware, drivers,
  apps), identical for every user, built by CI and downloaded by the
  creator or shipped next to it, with its checksum checked;
- the **user's disc image, copied unchanged**, and a small manifest
  (disc name, version, checksum).

Nothing of Apple's is in what we publish; the user's disc only ever
moves from their computer to their own stick. On the first start the PC
installs Mac OS 9 from that image with the scripted installs EncoreOS
already uses, and takes the Happy Mac from its ROM (`encoreos
splash-art`). So the creator does no Mac-specific processing beyond
checking the disc, which keeps it small enough to run on Mac OS 9.

## How it is built

One **shared core** in portable C (C99, no allocation-heavy or
platform-specific code), compiled unchanged for all four systems:

- the pane sequence and every text the user sees (`panes.c`), so the
  four versions say exactly the same thing;
- the disc check: Apple partition map, HFS and HFS+ catalog lookup for
  the System Folder and "Mac OS ROM", the System file's 'vers'
  resource (small purpose-written reader; the existing Python reader in
  `tools/encoreos/mac` is the reference and test oracle);
- the stick layout: GPT/MBR writer and FAT32 formatter. Reuse: **FatFs**
  (ChaN, 1-clause BSD-style licence; portable C used in countless
  embedded and desktop tools) for formatting and writing the FAT32
  partitions through a block-device callback;
- the copy loop with progress and verification (read-back checksum).

A **platform layer** per system for what cannot be portable:

| | Windows | Mac OS X | Linux | Mac OS 9 |
|---|---|---|---|---|
| Interface | SDL2 + Platinum renderer | SDL2 + Platinum renderer | SDL2 + Platinum renderer | Toolbox + Appearance Manager (the real Platinum), like the installer |
| USB sticks | SetupAPI/IOCTL_STORAGE, removable only; `\\.\PhysicalDriveN` | DiskArbitration (external, removable); `/dev/rdiskN` through `authopen` | udisks2 over D-Bus (removable, not system); `OpenDevice` gives the fd after polkit | Device Manager, removable drives only (later; image file first) |
| Privileges | `requireAdministrator` manifest | `authopen` asks for the admin password | polkit through udisks2, never the whole app as root | none needed |
| Package | single .exe | .app bundle (universal) | AppImage | Retro68 PEF application |

### The Platinum renderer (Windows, Mac OS X, Linux)

Native widgets would make the creator look like each host system, so on
modern systems it draws its own Mac OS 9 window into a borderless SDL2
window and presents it as a texture:

- the window frame with the pinstriped title bar and close box, dragged
  by its title bar (SDL hit-testing, so the host moves the window);
- push buttons with the default-button ring, checkboxes, a list with
  icons and the lavender selection, the striped progress bar, the
  caution alert — the same drawing the GRUB theme
  (`iso/theme/make-theme.py`), the firmware alert and the initramfs
  chooser already use, now shared as C;
- the system font: the EncoreOS UI font (`guest/firmware/font_sys.c`,
  Fira Sans rasterised to 2-bit coverage, SIL OFL) until the EncoreOS
  bitmap system font exists;
- keyboard like Mac OS 9: Return/Enter = default button, Esc and
  Command-period (Ctrl-period on PCs) = Cancel, arrows in lists;
- 2x drawing on high-DPI displays (integer scaling, crisp).

Mac OS 9 itself gets the real thing: the same panes drawn by the
Appearance Manager, sharing `panes.c` and the core.

## Why not …

- **one SDL2 build everywhere:** SDL2's Mac OS 9 port is a CodeWarrior
  "rough draft" with no events beyond Command-Q; and on Mac OS 9 the real
  Toolbox is both lighter and more authentic.
- **Carbon for Mac OS 9 and X:** Carbon draws Aqua on Mac OS X.
- **Electron/Qt (Etcher, Raspberry Pi Imager):** large, and their
  widgets would have to be restyled anyway. Their device-writing code
  (Apache-2.0) is the reference for the platform layer.
- **writing the user's disc into a hybrid ISO:** needs mkisofs-class code
  on every platform; a copied image file on a FAT32/exFAT partition does
  the same job with far less code.

## Supported systems

- Windows 7 and later (x86-64; 32-bit later), Mac OS X 10.11 and later
  with current SDL2 (older Mac OS X through SDL 2.0.x later), any
  current Linux desktop, Mac OS 9.0.4–9.2.2 (Mac OS 8.6 if CarbonLib is
  not needed — the Toolbox build doesn't use Carbon).

## Order of work

1. Shared core: panes and texts, disc check (tested against the Python
   reader on the dev media), image-file output.
2. Platinum renderer + SDL2 front end, built for Linux and Windows
   (mingw) in CI; screenshots compared by eye with the Mac OS 9 build.
3. Mac OS 9 front end (Retro68), image-file output.
4. USB writing per platform; Mac OS X build in CI (macOS runner).
5. Download and checksum of the EncoreOS base; release packaging.
