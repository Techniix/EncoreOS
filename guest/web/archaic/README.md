# Archaic for PowerPC Mac OS 9 (EncoreOS "Full web")

[Archaic](https://github.com/tenox7/archaic) (Apache-2.0) is the browser
made for [WRP](https://github.com/tenox7/wrp), the Web Rendering Proxy:
headless Chrome on the PC renders the page, Archaic shows it and sends
clicks and keys back. Archaic builds for 68k Macs; this folder adds what a
PowerPC build needs:

| File | What it is |
|---|---|
| `0001-cmake-powerpc-build.patch` | picks the PowerPC sources when the compiler is PowerPC |
| `dnr_ppc.c` | resolver stand-in: MacTCP's resolver is 68k code (`dnr.c`); dotted addresses only for now, which is all EncoreOS needs (WRP is 10.0.2.2) |
| `ppccompat.c` | `HiWord`/`LoWord`, 68k traps with no PowerPC import |
| `build.sh` | fetches Archaic at the pinned commit and builds it (Retro68 container) |

The networking itself is Archaic's MacTCP code, which runs as it is on
PowerPC through Open Transport's MacTCP support.

**Checked 2026-12-19** in Mac OS 9.2.2 under macrt with WRP 4.14.5 (commit
10c7498) and Chrome 158 on the PC side, on a local test page built with
JavaScript and CSS grid: Archaic started, ran its picture test (WRP chose
AB8), and showed the page at its window's width in about a second (WRP
about 1 s, the 19.6 KB AB8 slice 52 ms). Internet Explorer 5.1 showed
the same page through WRP's ISMAP pages, and a click on a link inside the
picture followed it. Not yet checked: real sites (no general web access
from the build workspace), forms and typing, scrolling speed.

Names are not needed: Archaic only ever connects to WRP, and WRP resolves
the sites. Next: the window fitted to EncoreOS's look, and these changes
offered upstream.
