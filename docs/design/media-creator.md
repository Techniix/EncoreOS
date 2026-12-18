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

### What goes on the media

Two outputs, chosen on the destination pane (owner request,
2026-12-18):

- **Bootable USB stick:** the image below written to the stick, then
  **verified** by reading the whole stick back and comparing its SHA-256
  with the hash computed while writing (as Raspberry Pi Imager and
  balenaEtcher do). A mismatch says which part failed and offers to try
  again.
- **ISO image file:** the same bytes saved to a file, for burning to a
  DVD, for a virtual machine, or for writing with another tool.

The image is one hybrid file that boots from CD/DVD and from USB, on
BIOS and UEFI PCs (`iso/README.md`): the **EncoreOS base**, built by CI,
identical for every user and with no Apple data, whose last partition
(MBR entry 4 and a GPT entry, 1 GiB of zeros) receives **the user's disc
image, unchanged**. Nothing has to be rebuilt or patched on the user's
computer, so the creator only copies bytes — easy to do the same way on
all four systems and easy to verify. On the first start the PC finds the
disc there (`iso/macdisc`), installs Mac OS 9 from it with the scripted
installs EncoreOS already uses, and takes the Happy Mac from its ROM.

## How it is built

One **shared core** in portable C (C99, no allocation-heavy or
platform-specific code), compiled unchanged for all four systems:

- the pane sequence and every text the user sees (`panes.c`), so the
  four versions say exactly the same thing;
- the disc check: Apple partition map, HFS and HFS+ catalog lookup for
  the System Folder and "Mac OS ROM", the System file's 'vers'
  resource (small purpose-written reader; the existing Python reader in
  `tools/encoreos/mac` is the reference and test oracle);
- the image assembly (base + disc at the partition's offset, read from
  MBR entry 4) and SHA-256;
- the copy loop with progress and verification (read-back checksum).

A **platform layer** per system for what cannot be portable:

| | Windows | Mac OS X | Linux | Mac OS 9 |
|---|---|---|---|---|
| Interface | SDL2 + Platinum renderer | SDL2 + Platinum renderer | SDL2 + Platinum renderer | Toolbox + Appearance Manager (the real Platinum), like the installer |
| USB sticks | SetupAPI/IOCTL_STORAGE, removable only; `\\.\PhysicalDriveN` | DiskArbitration (external, removable); `/dev/rdiskN` through `authopen` | udisks2 over D-Bus (removable, not system); `OpenDevice` gives the fd after polkit | Device Manager, removable drives only (later; image file first) |
| Privileges | `requireAdministrator` manifest | `authopen` asks for the admin password | polkit through udisks2, never the whole app as root | none needed |
| Package | single .exe | .app bundle (universal) | AppImage | Retro68 PEF application |

### The Platinum renderer (Windows, Mac OS X, Linux)

**The window keeps its Mac OS 9 title bar and frame on every system**
(owner requirement, 2026-12-18): the host's title bar, borders and
window buttons are always turned off (a borderless SDL window) and the
Platinum frame, pinstriped title bar and close box are drawn by us. The
host only moves the window when our title bar is dragged. No Windows,
GNOME/KDE or Aqua decoration may ever appear around it; dialogs (Choose
a File, alerts) are drawn inside the same way, never as host dialogs.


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
- **building or patching an ISO on the user's computer:** needs
  mkisofs-class code (or ISO 9660, Joliet, HFS+, APM and GPT patching) on
  every platform; the appended partition makes it a plain copy.
- **balenaEtcher's or Raspberry Pi Imager's whole program:** Electron
  and Qt/QML; their widgets would have to be hidden anyway. Reused
  instead: Raspberry Pi Imager's drive enumeration
  (`src/drivelist/`, Apache-2.0, maintained in 2026: Windows SetupAPI,
  macOS DiskArbitration, no Qt in those two files) behind a C wrapper,
  and its write-then-read-back-hash verification approach. Apache-2.0
  code makes the Media Creator binary GPL-3.0-or-later as a whole, which
  EncoreOS's GPL-2.0-or-later code allows.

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
