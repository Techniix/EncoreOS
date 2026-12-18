# virtio-sound driver for Mac OS 9 (work in progress)

`ndrv-sound` drives QEMU's virtio-sound PCI device (`pci1af4,1059`) and
registers a Sound Manager output device component ('sdev', "Virtual
Sound"), on classicvirtio's transport. MIT licence; our code.

## Works (2026-12-18)

- The driver starts, checks that stream 0 is an output stream, sets it to
  16-bit stereo 44.1 kHz (4 × 4 KiB periods) and registers the component
  from its first accRun call.
- The Sound control panel lists "Virtual Sound" under Output and it can be
  selected; the choice survives a restart.
- When the Sound Manager uses it (seen once, right after selecting it): it
  opens the component, calls InitOutputDevice (the driver opens Apple's
  mixer for its format) and AddSource; the driver prepares and starts the
  virtio stream and keeps periods flowing (QEMU's WAV backend recorded the
  stream).

## Fixed (2026-12-18, morning): sound plays

The component's routine descriptor (NewComponentRoutineUPP) was
allocated in whatever heap was current at the first accRun, which is not
the system heap during startup. By the time the Sound control panel
called the component it was gone: selecting "Virtual Sound" gave system
error 10 (seen under both the EncoreOS firmware and OpenBIOS), and the
Sound Manager could not use the device. Allocating it in the system heap
fixed both problems listed before ("mixer returns 0 frames" and "not
used after a restart"):

- Selecting "Virtual Sound" and playing an alert from the Sound panel:
  the mixer returns data (10169 frames for SimpleBeep) and QEMU's WAV
  backend records a clean 440 Hz tone (peak 25523), so byte order and
  format are right.
- After Special > Restart the component is registered (and captures the
  built-in 'awgc'), and alerts still play through virtio-sound.

First boot (fresh 9.2.2 disk): the Sound control panel keeps the chosen
device as the 'odev' sound preference ("Output Device": a long, the
ComponentDescription and the name, 280 bytes, seen in Sound Preferences
after choosing "Virtual Sound"). A fresh system has none, so the
Sound Manager used Built-in until the user chose. When registering, the
driver now sets that preference to itself if none exists
(Get/SetSoundPreference, looked up at run time); a choice the user made
is left alone. Checked on a fresh disk: alerts play in the very first
session with no clicks, and after a Restart.

Volume and mute (checked 2026-12-18): Mute silences the output. Dragging
Main Volume sends siHardwareVolume ('hvol') values that follow the
slider (e.g. 0x00430043 near the low end), which the driver applies.
Alerts still play at full level, because the Sound Manager sets the
hardware volume to the Alert Volume (here at maximum) while it plays an
alert, as on real hardware. Still to check: a game's own sound channel
at a reduced Main Volume. Registering in DriverStart still
hangs the boot (retested), so registration stays at the first accRun.
Per-call tracing is off unless built with -DSND_TRACE=1.

## Tried (2026-12-18)

- Selecting "Virtual Sound" in the Sound control panel, shutting down and
  booting again: alerts still go to "Built-in"; the component is not even
  opened when an alert plays.
- Capturing the built-in output device ('sdev'/'awgc', the one
  SheepShaver patches) with CaptureComponent right after registering:
  succeeds, but still no calls: the Sound Manager seems to have opened the
  built-in device before the component is registered (first accRun,
  during the startup disk check). The capture is kept in the code because
  it is needed once registration happens earlier.
- Registering in DriverStart (before the Component Manager is ready) hung
  the boot. Next idea: register from a point that is earlier than the
  Sound Manager's first use but after the Component Manager is up, e.g. a
  notification or a tiny system extension that only calls into the
  driver.

## Earlier thoughts (before the fix)

- Timing alone does not explain the startup problem: third-party PCI
  sound cards registered their 'sdev' from an extension, which loads
  *after* this driver's first accRun. What differs is more likely how the
  Sound Manager and the Sound control panel identify the saved device
  (by component description and flags, perhaps a 'thng' resource) and
  when they re-read it. Next experiment: register with the capability
  bits in componentFlags (stereo, 16-bit output, hardware volume) as
  Apple's documentation for sound output components describes, and log
  the Sound control panel's calls at startup.
- With the firmware now ours, a startup-time hook is possible too (e.g.
  the firmware could name the preferred output device in /chosen), but
  the Sound Manager still has to be told through its own interfaces.

## Notes

- SoundLib is looked up at run time (GetSharedLibrary/FindSymbol): a
  native driver loads before the System file's SoundLib exists, and an
  unresolved import makes the Code Fragment Manager refuse the driver.
- classicvirtio's virtqueue code allowed only two queues; patch 0005
  raises it to four (virtio-sound transmits on queue 2).
- Debug logging (component selectors, GetInfo/SetInfo, mixer results)
  goes to classicvirtio's virtio-serial log.
