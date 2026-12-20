# Games, controllers, SDL and media

Status: controllers built (2026-12-20); the rest is design. Tracked in
[PROJECT.md](../PROJECT.md), milestone M12 (with pieces in M7 and P3).

## Controllers as built (2026-12-20)

The plan below had an InputSprocket driver of our own; what was built is
simpler and needs no Mac-side driver at all:

```
PC controller --kernel--> SDL2 game controller layer (macrt, ui/sdl2-pads.c)
   |                         | tuning, use-with, front-window rule, keys
   |                         v
   |                 usb-encore-pad (one per controller, its own name)
   |                         | OHCI, standard USB HID game pad
   |                         v
   |        Mac OS 9: HID Library + InputSprocket 1.7 -> games
   |
   +--evdev/hidraw--> Linux apps (linux-run hides "Mac OS only" pads,
                      shares SDL mappings)

Game Controllers (Mac OS 9) --Bridge--> encored pads service
   --> gamepads.conf + /run/encoreos/pads/{front,rumble,mappings}
   --> macrt follows them; macrt writes /run/encoreos/pads/status
EncoreOS Disks --Bridge pads.front--> the program in front
```

Findings on Mac OS 9.2.2: InputSprocket reports Y-type axes inverted (so
the triggers are Z/Rz, the right stick Rx/Ry); its HID driver offers no
d-pad for a hat switch (the d-pad is also buttons 12-15); its element list
is not in report order (elements are told apart by its names, "Button 3",
"Rz Axis"); it learns devices when it starts (Game Controllers restarts it
when a newly plugged pad is not found). Controller keys are injected into
Mac OS, so they reach Linux apps through Mac OS as well.

The goal is for OS 9 games to run better than they ever did on a real Mac,
with modern controllers, and for modern game code (SDL ports, source
ports, emulators) to build for EncoreOS with little work.

## Controllers

Linux sees every pad first. `macrt` reads them through SDL3's gamepad
layer, so the SDL game controller database covers Xbox, PlayStation
(DualShock 4, DualSense), Switch Pro, 8BitDo and generic HID pads, wired
or Bluetooth. Every pad is normalised to one standard layout before
it reaches Mac OS.

On the Mac side, pads appear three ways, so every kind of OS 9 game can
use them:

1. **InputSprocket driver** (the main path). InputSprocket is Apple's game
   input API, and most OS 9 games that support joysticks use it. Our ISp
   driver exposes each pad as a device with the standard buttons, sticks,
   triggers and D-pad, so games' own configuration screens just work.
2. **HID path.** Games that talk to USB HID directly through Apple's HID
   Library see a virtual USB gamepad.
3. **Key mapping** for games with no joystick support at all: a per-game
   profile turns buttons and sticks into keystrokes and mouse motion,
   managed by the Game Controllers panel.

The Game Controllers control panel also handles dead zones, stick
curves, button remapping and per-game profiles. Rumble isn't
possible through InputSprocket, but it works for native and Linux apps.
Joysticks, wheels and flight sticks go through the same paths, with axes
mapped generically.

## Display modes for games

OS 9 games switch the screen to modes like 640×480 at 8 bits through
DrawSprocket or the Display Manager. EncoreOS never changes the monitor's
real mode. The display driver advertises the classic modes, and the
compositor scales the game's framebuffer to the native panel with no
flicker or resync. Scaling options, set per game:

- aspect-correct, integer, or stretch;
- sharp bilinear, or a CRT shader;
- 8-bit palettes converted on the GPU.

## SDL

SDL matters in two directions.

**Linux SDL apps** already work through the Wayland bridge (M9), with
full controller, rumble and audio support, because they run on the real
host.

**SDL for EncoreOS's own apps.** We ship an SDL3 port as part of the
x86-64 app SDK (M11). Its EncoreOS backend:

- **video:** a Mac proxy window (Platinum frame) whose content is a host GPU
  surface; OpenGL and Vulkan go straight to the host driver;
- **input:** Mac events for the keyboard and mouse while the window is
  frontmost, and the host SDL gamepad stack for controllers;
- **audio:** straight to PipeWire, low latency.

On top of SDL3 we ship **sdl2-compat** and **sdl12-compat**, the official
compatibility layers, so SDL 1.2, 2 and 3 code all builds unchanged. That
opens up the large body of open-source games, source ports (Doom, Quake,
Marathon's Aleph One) and emulators as native EncoreOS apps in Platinum
windows.

For **PowerPC apps built with Retro68**, a smaller SDL2 backend uses the
same bridge for video, input and audio, so retro developers can target
EncoreOS and real Macs from one codebase.

## Audio and MIDI

- **Sound Manager:** an output component on PipeWire with low latency.
  Sample rates are converted on the host, so 22 kHz games sound clean.
- **QuickTime Music Architecture:** a synth component backed by
  FluidSynth with a General MIDI SoundFont. Games and MIDI files get
  high-quality music instead of the QuickTime Musical Instruments set.
- **USB MIDI devices:** keyboards and interfaces are forwarded to an OMS
  driver, so music software sees real MIDI ports.

## Cameras, microphones, scanners

- **Webcams:** a QuickTime video digitizer component over V4L2, so OS 9
  apps that use QuickTime capture see the PC's camera.
- **Microphones:** a Sound Manager input component over PipeWire.
- **Scanners:** a TWAIN data source over SANE (stretch goal).

## Nice to have

- **Instant resume:** save the whole Mac session (a `macrt` snapshot) at
  shutdown and restore it at boot, so the desktop is back in about a second.
- **Screenshots and recording:** host-side capture of the composed screen,
  triggered from a Control Strip module or a hotkey.
- **Per-game profiles:** in one place, the frame cap, tick pacing, CPU
  throttle, display scaling and controller mapping (ties into P3).
- **Game streaming:** the desktop can be streamed to other devices with a
  Sunshine-compatible host and Moonlight clients.
