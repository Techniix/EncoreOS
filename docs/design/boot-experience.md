# Startup and shutdown: a real-Mac feel from power-on

Status: design (2026-12-17), from the project owner's request: the boot
should look like a Mac OS 9 boot, with a startup chime, and advanced
settings kept out of sight. "It should feel start to finish like we're on
a real Mac." Implementation belongs to M6 (bare-metal ISO); the hooks it
needs in `macrt` (M3/M5) are listed at the end.

## What a real Mac does, and what EncoreOS shows instead

| Real NewWorld Mac (G4, 9.2.2) | EncoreOS on a PC |
|---|---|
| Power on → **startup chime** | Chime as soon as Linux can drive audio (see "The chime") |
| Grey screen, then the **Happy Mac** | Grey screen + Happy Mac drawn by the boot splash, flicker-free from firmware hand-off to `macrt` |
| "Welcome to Mac OS" and the **extensions parade** | Apple's own, unchanged: `macrt` boots the real Mac OS 9, which draws it |
| Desktop | Desktop |
| Shut Down: screen goes dark, power off | Same: Energy Saver/Shut Down powers off the PC (M5 item) |
| Restart: chime again | Same |

Everything Linux would normally show (firmware text, kernel messages,
login prompts, a console cursor) stays hidden on a normal boot. The PC's
own firmware logo may still flash for a moment; we can't change that, but
we take the screen over as early as the boot path allows.

### Pieces, reuse first

* **Boot loader:** hidden, no menu, zero timeout. Candidates: systemd-boot
  (`timeout 0`, a key press shows the menu) or rEFInd (themeable icon
  picker, good for the Option-key picker below). Pick at M6 after a test
  on real PCs; record it in the reuse audit.
* **Kernel command line:** `quiet loglevel=0 vt.global_cursor_default=0`,
  fbcon deferred takeover or no fbcon, no getty on the KMS console.
* **Splash:** Plymouth with an EncoreOS theme (grey background, centred
  Happy Mac), or a ~200-line DRM splash in the initramfs if Plymouth's
  hand-off to `macrt` flickers. The splash keeps the KMS mode it set so
  `macrt` takes the same mode without a blank frame.
* **Artwork:** the Happy Mac, the grey pattern and the "Welcome to Mac
  OS" picture are Apple's. They never enter the repository
  (`clean-room.md`); the ISO builder extracts them from the user's own
  disc at build time, like everything else Apple. Audit task: find where
  each lives on the 9.2.2 disc (System file, Mac OS ROM file, Finder) and
  fall back to an EncoreOS-drawn original if a disc lacks one.

## The chime

The chime on NewWorld Macs is played by the boot ROM in the machine's
flash, before Mac OS loads. It is probably not on the install disc; the
audit should confirm by scanning the disc's `snd ` resources. Apple has
registered the chime as a sound trademark (to verify before release), so
EncoreOS must not ship a recording or a close re-creation of it.

* **Default:** an original EncoreOS chime (our own composition), short
  and warm, in the same role.
* **Optional:** "Use my own startup sound": the user points the build (or
  the EncoreOS panel) at any sound file of theirs. If the audit finds a
  usable startup sound on the user's own disc, offer it the same way,
  extracted at build time, never shipped.
* **Timing:** UEFI has no usable audio on most PCs, so the chime plays
  from the initramfs: load the HD Audio / USB audio driver, play the
  sample with ALSA directly (no PipeWire yet). Target: within ~2 s of the
  kernel starting. Volume follows the last Sound panel setting (stored by
  `encored` in EncoreOS's NVRAM file); muted if the user muted the Mac.

## Hidden advanced settings: the Mac's own key combinations

Advanced options appear only when asked for, through the key combinations
Mac users already know. Held keys are read in the initramfs (evdev) while
the chime plays; anything Mac OS 9 itself handles is passed through to
the guest as "held since power-on".

| Keys at startup | Real Mac | EncoreOS |
|---|---|---|
| Option | Startup Manager: pick a boot volume | Icon picker: EncoreOS installs, recovery, other OSes on the PC (Windows, Linux) as disk icons. Another OS is started by setting the firmware's `BootNext` and restarting |
| Shift | Extensions off | Passed to Mac OS 9 (its own Shift check), so the real "Extensions Off" boot happens |
| Space | Extensions Manager at startup | Passed through, same |
| Cmd-Option-P-R | Reset PRAM, chime twice | Resets EncoreOS's NVRAM file (display, sound, startup disk choices) and chimes twice |
| C | Boot from CD | Boot from an installer USB stick or ISO |
| Cmd-V | (Mac OS X: verbose) | Show the Linux boot log instead of the splash |
| Cmd-Option-O-F | Open Firmware prompt | **EncoreOS Firmware**: a full-screen text console in Open Firmware style (`0 >` prompt) for the advanced settings: safe graphics, CPU count, kernel options, recovery shell, `macrt` logs, reset to defaults. Commands echo Open Firmware names where they exist (`printenv`, `setenv`, `reset-nvram`, `boot`) |

Startup Disk in Mac OS 9 sets the default entry (already an M6 item);
the Option picker changes it for one boot only, like a real Mac.

## What `macrt` needs for this

* Start with a KMS mode already set and keep it (no mode change between
  splash and the guest's first frame).
* Accept "keys held at power-on" from the launcher and present them to
  the guest's ADB/USB keyboard during early boot.
* An NVRAM file in `encored` that Mac OS 9's NVRAM reads and writes
  (startup disk, sound volume), shared with the boot path.
* Restart → play the chime again; Shut Down → power off without showing
  Linux.

## Open questions

* systemd-boot vs rEFInd for the Option picker (look, keyboard and mouse
  support, Secure Boot).
* Whether Plymouth can hand a KMS mode to another DRM client without a
  blank frame on common GPUs, or whether the initramfs splash should be
  `macrt`'s own early stage.
* Exact location of the Happy Mac and Welcome artwork on the 9.0.4 and
  9.2.2 discs.
