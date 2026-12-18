# EncoreOS Media Creator

Makes EncoreOS install media from the user's own Mac OS 9 disc. It looks
like a Mac OS 9 application on every system it runs on (rule 8), and
runs on Windows, Mac OS X, Linux and (next) Mac OS 9. Design:
`docs/design/media-creator.md`.

| Part | Files |
|---|---|
| Shared core, portable C99 | `core/panes.c` (pane sequence, every text), `core/disc.c` (disc check) |
| Platinum renderer | `platinum/platinum.c`: Mac OS 9 window frame with pinstriped title bar and close box, push buttons with the default ring, checkboxes, lists with the lavender selection, progress bar, caution alert, small icons; text in the EncoreOS UI font (`guest/firmware/font_sys.c`). Original drawing. |
| SDL2 front end | `sdl/main.c`: borderless SDL2 window showing the renderer's pixels, title-bar dragging through SDL hit testing, Navigation Services style "Choose a Mac OS Disc Image" dialog, drag a disc image onto the window, Mac keys (Return, Esc, Command/Ctrl-period, Command/Ctrl-Q) |
| Mac OS 9 front end | next: Retro68, Toolbox + Appearance, same core |

## Build

    cmake -S os/mediacreator -B build/mc && cmake --build build/mc

Windows from Linux: mingw-w64 and SDL2's mingw development files
(`.github/workflows/mediacreator.yml` shows the toolchain file). macOS:
`brew install sdl2`, same commands; the result is an .app bundle.

    encoreos-media-creator [DISC_IMAGE]
    encoreos-media-creator --shot OUT.bmp PANE [DISC_IMAGE] [--alert|--choose]
    disccheck IMAGE...

## The disc check

Finds the HFS volume (bare, or in an Apple partition map with 512- or
2048-byte blocks), walks the catalog B*-tree for the blessed System
Folder's System and "Mac OS ROM" files, and reads 'vers' 1 from the
System file's resource fork. Accepts Mac OS 9.0.4 to 9.2.2; explains
anything else in plain words. HFS+ volumes are recognised but not yet
checked. Checked against the Python reader on the eMac and PowerBook G4
9.2.2 install CDs and a 9.2.2 hard disk image (all "ok", same name and
version).

## Status (2026-12-18)

- Works on Linux (driven end to end under Xvfb with the keyboard: the
  disc image was copied byte-identical and the manifest written) and
  builds for Windows (mingw, CI runs it on Windows) and macOS (CI).
- The only destination so far is a folder ("EncoreOS Install Media")
  holding the disc image and a manifest. USB sticks, the stick layout
  (GPT, FAT32 with FatFs) and the EncoreOS base are next.
