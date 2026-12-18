# Display driver for the standard VGA (Mac OS 9)

QEMU ships `qemu_vga.ndrv`, a Mac OS display driver for its standard VGA
(QemuMacDrivers, GPL-2.0; Benjamin Herrenschmidt, Samuel Rydh and
contributors; upstream commit in `UPSTREAM`). EncoreOS builds it from
source with Retro68 and Apple's Universal Interfaces, with
`patches/0001-encoreos.patch`:

1. **Builds with GCC:** `defaultVModes` was declared `extern` in the
   header and `static` in the source.
2. **Offers the host's preferred mode:** reads EDID detailed timing
   descriptors, where QEMU puts the preferred mode (1280×800 by default,
   or the VGA's `xres`/`yres`). Upstream only read the standard and
   extended timing bitmaps.
3. **Keeps the mode Mac OS booted in:** upstream reported every mode as
   VESA 640×480 and as the default, so the Display Manager switched to
   the first mode (640×480) when the Finder started. Modes are now a
   fixed-rate panel timing, and only the mode set at boot (the host's
   `-g` size) is the default.
4. **Refresh rate:** reported as 60 Hz in 16.16 fixed point; the
   Monitors control panel showed "0Hz".

Upstream is a CodeWarrior project with Mac (CR) line endings; `build.sh`
converts the sources to LF before patching. `ndrv.lds` is classicvirtio's
NDRV linker script (MIT).

## Use

    -M paravirt,...,display-ndrv=PATH/qemu_vga.ndrv -g 1920x1080x32

(leave `vga-ndrv?` at its default, true). Checked on the installed 9.2.2
disk: boots and stays at 1024×768, 1280×800 and 1920×1080; the Monitors
control panel lists 640×480 up to 2560×1080 and switches live (1024×768 →
1280×800 checked).

## Not done

The EDID extension block parser upstream maps CEA video codes through a
table that does not match the codes (it lists 5120×2160 for QEMU's
extension block); modes too big for video memory are dropped, so this is
harmless today. Host window resizing still needs a resize event from the
host and a driver that re-reads the EDID (M5).
