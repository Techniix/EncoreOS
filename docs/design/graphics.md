# Graphics

Owner requirements (2026-12-18):

- Graphics are configured in the EncoreOS control panel the same way as
  memory and processor (rule 10).
- Running Mac OS 9 should feel as close as possible to running it on a
  modern graphics card, with excellent frame rates.
- Everything is configurable for hobbyists, 86Box-style: shaders and
  filters (CRT, scan lines), anti-aliasing, texture filtering. Rarely used
  options go behind an "Advanced" switch.

## The card Mac OS sees

There are two choices, picked by the **Graphics card** setting:

| Setting | Device | Driver in Mac OS | 3D |
|---|---|---|---|
| Standard (default for now) | paravirtual VGA | `qemu_vga.ndrv` (EncoreOS-patched) | none |
| ATI Radeon 3D | emulated Radeon R100 (macrt patch 0011, from ClassicMac/RetroBoot) | ATI's own drivers from the user's disc | OpenGL, RAVE and QuickDraw 3D through host GL |

The Radeon becomes the default once it is tested on real hardware.

### Video memory

The setting accepts 16, 32, 64 or 128 MB. The default is 64.

128 MB is a hard ceiling:

- The R100's address registers are 27 bits wide.
- Mac OS 9 is a 32-bit system: RAM (up to 1.5 GB) and every PCI device
  share one 4 GB address space.
- The card's linear aperture is twice its video memory.

macrt patch 0012 widens the paravirt machine's PCI window from 256 MB to
1.75 GB, which is what makes 128 MB fit. Mac OS 9-era games were written
for 16–64 MB cards, so 128 MB is more than any of them uses.

Below 32 MB, the ATI driver puts its back buffer past the end of video
memory and 3D frames come out black. 16 MB is accepted for 2D use only,
and the control panel says so.

### Ultrawide monitors

Ultrawide monitors run at their native size by default: 2560×1080,
3440×1440, 3840×1600 and 5120×1440. The standard display shows them
directly once it has enough video memory (64 MB covers 5120×1440).

"Double the size of everything" halves monitors with 1440 or more lines.
So 3440×1440 becomes 1720×720, rounded down to 1712×720, and a 2560×1080
ultrawide keeps its native size.

The Radeon is limited by ATI's Mac OS 9 driver. Above 2048 pixels wide,
the driver ignores the monitor's EDID and offers only its own list. The
session therefore gives it the widest size that fits:

- It halves the screen while that keeps at least 720 lines, otherwise it
  scales to 2048 wide.
- 2560×1080 becomes 2048×864, and 5120×1440 becomes 2048×576.
- SDL scales the result to the monitor.

### Screen size and refresh rate

**Screen size** is either "Same as the monitor" (the default) or a fixed
size. The rules:

- The session halves the size on large monitors when "Double the size of
  everything" is on.
- The screen may use at most half of the video memory; the other half is
  left for 3D buffers.
- The card's EDID offers exactly that size as its preferred mode, so even
  sizes outside ATI's list, such as 1360 × 768, can be chosen.
- `-prom-env encoreos-display=WxH` carries the size into Mac OS. The
  **EncoreOS Display** extension (guest/display, adapted from ClassicMac,
  MIT) then switches the screen to it at startup.

**Refresh rate** (50–240 Hz, default 60) sets both the EDID's timing and
the card's vertical-blank interrupt (`x-vblank-hz`). Games that pace
themselves on vertical blank therefore run at the chosen rate.

**Hardware cursor** is on by default.

## Speed: presenting frames

Today every 3D flip is read back from GL into guest video memory, and
QEMU's display copies it to the screen.

The goal is zero-copy presentation: the Radeon's GL framebuffer goes
straight to macrt's KMS/SDL output (the model's `x-gl-present`, once a GL
display is attached). That path is also what makes the next options
possible, because the host owns the final image.

## Picture options (86Box-style)

| Option | Values | Where it runs | Advanced |
|---|---|---|---|
| Scaling filter (done, patch 0013) | Sharp and smooth (default: nearest up to the next whole multiple, then bilinear down), Sharp (nearest), Smooth (bilinear) | macrt SDL output | no |
| Integer scaling (done) | on/off | macrt SDL output | no |
| Aspect ratio | Fill, Keep 4:3, Keep the Mac's | macrt display output | no |
| Screen shader | None, CRT, Scan lines, LCD grid, or a RetroArch `.slangp`/`.glslp` preset file | final pass over the Mac screen (librashader, MPL-2.0) | preset file only |
| 3D resolution | 1×, 2×, 3×, 4× (the Radeon renders 3D at a multiple of the Mac's size, like Dolphin's internal resolution) | ati_gl framebuffers; needs zero-copy presentation | yes |
| Anti-aliasing | Off, 2×, 4×, 8× MSAA | ati_gl framebuffers (multisampled, resolved at flip) | yes |
| Texture filtering (done, patch 0014) | As the game asks, Bilinear, Trilinear; Anisotropic off/2–16× (only on textures the game filters) | ati_gl samplers | yes |
| Vertical sync | On, Off | macrt display output | yes |
| Frame rate limit | None, or 30/60/75/120/144 | macrt display output | yes |
| Renderer | GPU, Software (llvmpipe) | EGL device choice | yes |

Each of these becomes a `display-*` key in settings.conf. The control
panel shows it, and encored accepts only known keys.

How the pieces fit:

- Shaders follow 86Box and RetroArch: librashader runs the presets on the
  final image. It is MPL-2.0, so it can be used from GPL-2 macrt as a
  separate library.
- Options that change the 3D image (resolution, MSAA, anisotropy) only
  work with zero-copy presentation. A guest-visible readback has to stay
  at the Mac's own size.

## Order of work

1. Done: the Radeon, video memory up to 128 MB, screen size, refresh
   rate and hardware cursor as settings. These are in the session and
   `encoreos launch`.
2. Graphics section in the control panel (Display → Graphics card, Video
   memory, Screen size, Refresh rate, plus the Advanced switch).
3. Done: scaling filter and integer scaling in macrt's display output
   (aspect ratio is always kept; stretch-to-fill comes later). Ultrawide
   sizes.
4. Zero-copy presentation of the Radeon on KMS.
5. librashader screen shaders, with built-in CRT, Scan lines and LCD
   presets written for EncoreOS.
6. 3D resolution and MSAA in ati_gl (texture filtering and anisotropy are
   done).
7. Frame pacing: vsync, frame limit, and a frame-time overlay for
   benchmarking (Quake III timedemo).
