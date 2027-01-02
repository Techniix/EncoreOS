# QuickDraw copies with the emulated Radeon (2027-01-01)

`QDBench` measures what Mac programs do most: copies from off-screen pictures
(GWorlds) in three depths and two sizes, fills, scrolling, text, lines, and a
few Toolbox calls, two seconds each. It is a Mac program built with Retro68:

```sh
cmake -S research/quickdraw -B build/qdbench -DCMAKE_TOOLCHAIN_FILE=…/retroppc.toolchain.cmake
cmake --build build/qdbench
```

Put it into Startup Items to have it run by itself; the results are in its
window and in the file "QDBench Results". `-DDEPTH=32` switches the screen to
millions of colours first, `-DONLY="Copy, 16 bits"` stays at one test, for a
profile of macrt.

## What was found

The same program, without the Radeon and with it (560 x 200 and 32 x 32
pixels, 16-bit picture, thousands of colours):

| | plain display | Radeon before | Radeon now |
|---|---|---|---|
| large copy | 55 us | 6803 us | 536 us |
| small copy | 4 us | 108 us | 43 us |

ATI's accelerator for Mac OS gives every copy to the card: word by word
through a register (HOST_DATA), or, when picture and screen have different
depths, as a texture drawn by the 3D engine. That suits the card. In an
emulator a register access is expensive and the frame buffer is plain memory.

| us per copy | thousands: before | now | millions: before | now |
|---|---|---|---|---|
| 560x200, 32 bits | 6104 | 1184 | 12965 | 827 |
| 560x200, 16 bits | 6803 | 536 | 4097 | 732 |
| 560x200, 8 bits | 1332 | 528 | 2029 | 726 |
| 32x32, 32 bits | 940 | 39 | 131 | 32 |
| 32x32, 16 bits | 108 | 43 | 999 | 110 |
| 32x32, 8 bits | 46 | 37 | 49 | 32 |

Old and new ran in turn on the same disk. Fills, inverting and scrolling are 15
to 25 % faster; text, lines and Toolbox calls are the same within 3 %, and
EventAvail varies between 44 and 156 us from run to run with either. The pictures on the screen and the screen's video memory were
compared byte by byte between old and new, in both depths: no difference.

What macrt does now (patch 0053): a store-multiple into HOST_DATA is one
access, not eight, and takes no lock until rows are drawn; an access to the
card no longer ends the translation block; data in command buffers and plain
pictures are copied whole; and the unscaled, opaque texture between depths is
converted in video memory as long as GL holds neither picture nor screen.

The plain display is still much faster at copies: there the processor writes
the picture itself. Fills, inverting and scrolling are faster with the Radeon.

3D is not slower: Quake III Arena's timedemo demo001 (1346 frames, 3D drawn by
the processor in Mesa's llvmpipe) ran at 23.7 frames a second with the patch
and at 22.6 without, one run each.
