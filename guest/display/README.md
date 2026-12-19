# EncoreOS Display

A background-only Mac OS 9 application for the Extensions folder. When Mac
OS runs on the emulated ATI Radeon (`display-gpu=1`), it sets the screen
to the size the EncoreOS session chose, through the Display Manager, the
way the Monitors control panel does.

Adapted from ClassicMac Display (MIT; see `LICENSE` and `UPSTREAM`), which
itself comes from RetroBoot Display. ClassicMac reads `classicmac-display`;
EncoreOS uses its own option name and nothing else changed in the logic.

## How the size gets there

1. The session works out the screen size from the monitor
   (`mac_screen`), or takes `display-size` from the control panel.
2. macrt gets `-device ati-vga,...,xres=W,yres=H`, so the card's EDID
   offers that exact mode to ATI's driver (it shows up as "W x H
   (built-in)" in Monitors, including sizes such as 1360 x 768 that are not
   in ATI's fixed list), and `-prom-env encoreos-display=WxH`.
3. The EncoreOS firmware copies NVRAM options into `/options`; Mac OS copies
   them into the Name Registry, where this program reads them.

Checked on Mac OS 9.2.2 (2026-12-18): a disk whose last mode was 1024 x
768 starts at 1360 x 768 with the option set.

## Build

Needs Apple's Universal Interfaces (Retro68's multiversal headers have no
`Displays.h`), so CI builds it in the `universal` job of
`classicvirtio.yml`:

    cmake -S guest/display -B build/display \
      -DCMAKE_TOOLCHAIN_FILE=/Retro68-build/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
    cmake --build build/display
