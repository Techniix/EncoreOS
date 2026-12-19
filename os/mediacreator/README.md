# EncoreOS Media Creator

Makes EncoreOS install media from the user's own Mac OS 9 disc. It looks
like a Mac OS 9 application on every system it runs on (rule 8), and
runs on Windows, Mac OS X, Linux and (next) Mac OS 9. Design:
`docs/design/media-creator.md`.

| Part | Files |
|---|---|
| Shared core, portable C99 | `core/panes.c` (pane sequence, every text), `core/disc.c` (disc check) |
| Platinum renderer | `platinum/platinum.c`: Mac OS 9 window frame with pinstriped title bar and close box, push buttons with the default ring, checkboxes, lists with the lavender selection, progress bar, caution alert, small icons; text in the EncoreOS UI font (`guest/firmware/font_sys.c`). Original drawing. |
| CD drives | `sdl/cdrom.h`: `cdrom_linux.c` (/sys/block/sr*, /dev/srN, udisks), `cdrom_win.c` (CD drive letters, \\.\D: in sectors), `cdrom_mac.cpp` (IOKit, authopen read-only); Mac OS 9: raw reads through the CD's driver |
| Other images | `core/blockio.c`: sector-only devices made byte-exact, BIN/CUE (2352-byte sectors), compressed .dmg recognised |
| Choose dialog | `sdl/chooser.c`, `sdl/fs.c`: Navigation Services style, Shortcuts and location pop-ups, Name/Size, scroll bar, Show filter, keyboard; UTF-8 paths (wide API on Windows) |
| SDL2 front end | `sdl/main.c`: borderless SDL2 window showing the renderer's pixels, title-bar dragging through SDL hit testing, Navigation Services style "Choose a Mac OS Disc Image" dialog, drag a disc image onto the window, Mac keys (Return, Esc, Command/Ctrl-period, Command/Ctrl-Q) |
| Mac OS 9 front end | `macos9/mediacreator9.c` (Retro68): the same core drawn by the real Toolbox and Appearance Manager, laid out like Install EncoreOS; standard Open and Save dialogs; ISO image output; File Manager I/O; job stepped from the event loop; 1 MB copy buffer in temporary memory |

## Build

    cmake -S os/mediacreator -B build/mc && cmake --build build/mc

Windows from Linux: mingw-w64 and SDL2's mingw development files
(`.github/workflows/mediacreator.yml` shows the toolchain file). macOS:
`brew install sdl2`, same commands; the result is an .app bundle.

    encoreos-media-creator [DISC_IMAGE]
    encoreos-media-creator --shot OUT.bmp PANE [DISC_IMAGE] [--alert|--replace|--usb N|--choose DIR]
    encoreos-media-creator --make OUT.iso [DISC_IMAGE]   # no window: CD in a drive, else the image
    disccheck IMAGE...
    tests/cd_test.sh BUILD_DIR [SHOTS]   # end to end with a stand-in disc and drive

## The disc check

Finds the HFS or HFS Plus volume (bare, inside an HFS wrapper, or in an
Apple partition map with 512- or 2048-byte blocks), walks the catalog B*-tree for the blessed System
Folder's System and "Mac OS ROM" files, and reads 'vers' 1 from the
System file's resource fork, and checks that the "Mac OS ROM" file
starts with its Open Firmware boot script. Accepts Mac OS 9.0.4 to
9.2.2; explains anything else in plain words. Checked against the Python reader: the eMac 9.2.2 install CD and a
9.2.2 hard disk image are "ok" with the same name and version; the
PowerBook G4 9.2.2 CD on record, whose ROM file is all zeros, is
"damaged", as `encoreos verify` also says.

## Making the media (`core/media.c`)

The install image is the EncoreOS base (`iso/build-proto.sh` with
`DISC_PARTITION_MB`) with the user's disc image copied unchanged to the
start of the base's MBR partition 4. The same bytes go to a USB stick or
to an ISO image file, so one image boots CD/DVD and USB, BIOS and UEFI.
The job is stepped by the front end; it hashes (SHA-256, `core/sha256.c`,
from FIPS 180-4) what it writes, flushes, then reads the destination
back and compares, as Raspberry Pi Imager and balenaEtcher do.

    mkmedia BASE DISC OUT [--no-verify] [--corrupt]   # the same, from a shell

## Status (2026-12-18)

- Linux: driven end to end under Xvfb with the keyboard; the ISO image
  it wrote is byte-identical to one assembled with dd and its SHA-256
  matches sha256sum; `mkmedia --corrupt` (a byte changed after writing)
  is caught by verification. USB sticks are listed from sysfs (removable
  or on a USB bus, never a disk holding /, /boot, /usr, /home or /var),
  their volumes unmounted through udisks, and the device is opened
  through udisks2's OpenDevice (sd-bus, when built with libsystemd), so
  polkit asks for the password and the program never runs as root;
  otherwise it opens the device itself. The write-and-verify path was
  checked against a file standing in for a stick; not yet tried on a
  real stick or with udisks running.
- Windows and Mac OS X: USB sticks are listed with Raspberry Pi Imager's
  drive enumeration (`vendor/drivelist`, Apache-2.0, commit 5970238,
  unchanged): only USB, SD/MMC or removable disks that are not system,
  virtual or read-only. Windows locks and dismounts the stick's volumes
  and writes `\\.\PhysicalDriveN` unbuffered (the program asks for
  administrator rights in its manifest); Mac OS X runs `diskutil
  unmountDisk` and opens `/dev/rdiskN` through `authopen`, which asks for
  an administrator password. Built in CI; **not yet tried on real
  sticks**. On macOS 26 Raspberry Pi Imager uses a privileged helper
  because writes through authopen's descriptor are restricted there; the
  same is needed here.
- Licence: with the Apache-2.0 drive enumeration linked in, the Windows
  and Mac OS X builds are distributed under GPL-3.0-or-later (EncoreOS's
  own code is GPL-2.0-or-later, which allows it).
- Mac OS 9 (2026-12-18, Mac OS 9.2.2 on paravirt): the eMac 9.2.2 disc
  image was chosen with the Open dialog and checked ("eMac Install CD
  (Mac OS 9.2.2)"), the ISO saved with the Save dialog, written and
  verified; the 736 MB result is byte-identical to the Linux reference.
  The first attempt hung when the output lay beyond the first 2 GB of
  its disk (see PROJECT.md: suspected classicvirtio block driver limit);
  with the output on its own 1 GB disk it completed.
- The base image is found with `--base FILE`, `ENCOREOS_BASE`, or
  `encoreos-base.img` next to the program; downloading it comes later.
