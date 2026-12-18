# guest/classicvirtio/

Builds the PowerPC virtio-input driver from
[classicvirtio](https://github.com/elliotnunn/classicvirtio) (MIT, Elliot
Nunn) with Retro68's free Multiversal interfaces, so EncoreOS needs no
copy of Apple's Universal Interfaces.

| File | What it is |
|---|---|
| `build.sh SRC OUT` | Compiles the input NDRV and the Open Firmware loader (`ndrvloader`) from a classicvirtio checkout |
| `compat.h` | Clean-room declarations Multiversal lacks: Driver Services I/O command types and constants, `GetDriverInformation`, CFM locator types, `RegistryEntrySearch`, Mixed Mode procinfo macros, four low-memory setters. Written from Apple's published documentation, not from Apple's header files |
| `src/keyboard.c` | EncoreOS's keyboard support (MIT, like the driver): Linux key codes → Mac virtual key codes, KeyMap ($174), keyDown/keyUp events with the character from the current 'KCHR' via KeyTranslate, modifier keys, Caps Lock |
| `patches/` | Small patches applied to the classicvirtio copy before building (hooks `KeyEvent` into `device-input.c`) |
| `include/` | Minimal `DriverSynchronization.h`, `Multiprocessing.h`, `Debugging.h` |

| `build-universal.sh SRC OUT` | Builds all drivers (input, 9P, block) with classicvirtio's own Makefile and Apple's Universal Interfaces, plus our keyboard support |

The 9P and block drivers need File Manager declarations that Multiversal
lacks, and getting their layouts wrong could corrupt files, so they are
built with Apple's Universal Interfaces in CI only: the `universal` job
runs when the repository secret `INTERFACESFILE` holds a URL to a
MacBinary DiskCopy image of them (for example from MPW 3.5 Golden
Master), the way classicvirtio's own CI works. The interfaces are used to
compile and are never copied into the repository or artifacts.

CI (`.github/workflows/classicvirtio.yml`) builds a pinned classicvirtio
commit and uploads `ndrvloader` and `ndrv-input` as the `classicvirtio`
artifact.

Use with QEMU (`mac99` or macrt's `paravirt`):

```sh
qemu-system-ppc -M paravirt ... \
    -device loader,addr=0x4000000,file=ndrvloader \
    -prom-env "boot-command=init-program go" \
    -device virtio-tablet-pci
```

With the oracle, set `ENCOREOS_NDRVLOADER=/path/to/ndrvloader` and the
VM gets both automatically.

Checked 2026-12-17 on Mac OS 9.2.2 (eMac CD) under both machines: the
driver loads and QMP absolute pointer events place the Mac cursor where
expected (e.g. 28000/24000 of 32767 → about 876,568 on a 1024×768 screen).

With `-device virtio-keyboard-pci` the same driver now also handles the
keyboard (EncoreOS's `keyboard.c`). Checked on mac99 and on `paravirt`
(macrt build with screendump support): with the
pointer-only build, QMP key events did nothing; with keyboard support,
typing "t" in the Finder selected the Trash and Command-O opened it. Not
yet done: auto-repeat, dead keys across events. Mac OS 9 did not finish
booting with USB switched off (`usb=off`), so the USB controller stays
for now even when input is all virtio. The 9P and block drivers need the File System
Manager and Disks interfaces and are not built yet.
