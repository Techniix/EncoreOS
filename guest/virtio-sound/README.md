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

## Not working yet

- **No sound data:** the mixer returned 0 frames on every
  SoundComponentGetSourceData call, and after a restart with "Virtual
  Sound" selected the Sound Manager never opened the component when an
  alert played: sounds still go to "Built-in". Next steps: find how the
  Sound Manager picks the default device at startup (the component is
  registered at accRun, during the startup disk check; registering in
  DriverStart hung the boot), compare with an Apple sdev component's
  flags/registration, and test with an application that opens its own
  sound channel.
- (Restart now works: the EncoreOS firmware replaced OpenBIOS for
  ROM-file boots, 2026-12-18.)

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

## Thoughts for the next attempt (2026-12-18)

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
