# guest/classicvirtio/

Builds the PowerPC virtio-input driver from
[classicvirtio](https://github.com/elliotnunn/classicvirtio) (MIT, Elliot
Nunn) with Retro68's free Multiversal interfaces, so EncoreOS needs no
copy of Apple's Universal Interfaces.

| File | What it is |
|---|---|
| `build.sh SRC OUT` | Compiles the input NDRV and the Open Firmware loader (`ndrvloader`) from a classicvirtio checkout |
| `compat.h` | Clean-room declarations Multiversal lacks: Driver Services I/O command types and constants, `GetDriverInformation`, CFM locator types, `RegistryEntrySearch`, Mixed Mode procinfo macros, four low-memory setters. Written from Apple's published documentation, not from Apple's header files |
| `include/` | Minimal `DriverSynchronization.h`, `Multiprocessing.h`, `Debugging.h` |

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

The driver handles the pointer (absolute position, two buttons, scroll
wheel), not the keyboard, so USB keyboard input stays until EncoreOS has
a virtio keyboard driver. The 9P and block drivers need the File System
Manager and Disks interfaces and are not built yet.
