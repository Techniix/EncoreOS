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
| `patches/` | EncoreOS patches applied to the classicvirtio copy before building: 0001 keyboard hook in `device-input.c`; 0002 block driver writes and reliable mounting; 0003 loader only touches PCI function nodes and can chain-boot from virtio-blk; 0004 one driver instance per device; 0005 four virtqueues; 0006 block driver 64-bit (wide) positions and Driver Gestalt 'wide' for disks over 2 GB; 0007 QSend's wait recovers a lost completion (polls and re-notifies); 0008 always notify the device (the NO_NOTIFY shortcut raced with QEMU's device thread); 0009 pointer scaled to the cursor's rectangle; 0010 disk drivers name their PCI slot to Mac OS, so that it finds the startup disk at once (`research/hot-code`) |
| `include/` | Minimal `DriverSynchronization.h`, `Multiprocessing.h`, `Debugging.h` |

| `build-universal.sh SRC OUT` | Builds all drivers (input, 9P, block) with classicvirtio's own Makefile and Apple's Universal Interfaces, plus our keyboard support |

The 9P and block drivers need File Manager declarations that Multiversal
lacks, and getting their layouts wrong could corrupt files, so they are
built with Apple's Universal Interfaces in the Retro68 container on the
build machine, from the owner's MPW 3.5 Golden Master image:

```sh
docker run --rm -v "$PWD:/src" -v /path/to/mpw-gm.img.bin:/mpw.bin:ro \
  -e INTERFACES=universal -e INTERFACESFILE=/mpw.bin ghcr.io/autc04/retro68 \
  sh -c 'export PATH=/Retro68-build/toolchain/bin:$PATH;
         /src/guest/classicvirtio/build-universal.sh /src/ext/classicvirtio /src/build/cv'
```

The interfaces are used to compile and are never copied into the
repository. The `universal` CI job does the same on GitHub only if a
repository secret `INTERFACESFILE` (a direct-download URL) is ever
added; it is optional and skips itself otherwise.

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
typing "t" in the Finder selected the Trash and Command-O opened it.
Held keys repeat through the Event Manager (KeyLast/KeyTime, rate from
the Keyboard control panel) and dead keys compose: in Stickies on the
installed 9.2.2 disk, holding X for 2.5 s gave 24 x's, Option-E E gave
é, Option-U O gave ö, and Option-N T gave the tilde followed by t (the
accent cannot combine with t, so both are posted, as on a real Mac). Mac OS 9 did not finish
booting with USB switched off (`usb=off`), so the USB controller stays
for now even when input is all virtio. The 9P and block drivers need the File System
Manager and Disks interfaces and are not built yet.

## All drivers with Universal Interfaces (input, 9P, block)

Built on 2026-12-17 with `build-universal.sh` in the Retro68 container,
using the MPW 3.5 Golden Master image (`mpw-gm.img.bin`) the project
owner supplied; the "MPW-PR" disk does not work (its Interfaces &
Libraries folder holds only `assert.h`). The image stays outside the
repository; only the compiled drivers are kept, locally.

Checked with the result:

- **9P host folders:** with `ENCOREOS_SHARE=/some/folder` (oracle) or
  `-fsdev local,id=hostfs,security_model=none,path=...` plus
  `-device virtio-9p-pci,fsdev=hostfs,mount_tag="Host Files"`, a "Host
  Files" volume appears on the desktop (mac99 and `paravirt`). It opens
  in the Finder, shows host files and folders, takes type/creator from
  `*.idump` files (a `TEXT`/`ttxt` file shows as a SimpleText
  document), and the Finder writes to it (it created its
  `Desktop Folder`, `Trash` and `TheVolumeSettingsFolder` on the host).
- **Input:** pointer and keyboard (with EncoreOS's keyboard support) on
  `paravirt,usb-input=off`; all 479 probe cases match there.
- **Block (virtio-blk):** works read-write after EncoreOS patches:
  - 0002 adds writes (VIRTIO_BLK_T_OUT, the mirror of the read path)
    and makes the volume mount: the driver's early diskEvt was lost, so
    it now asks for accRun time (every 60 ticks) and re-posts the event
    40 times. A first version that walked the VCB queue at accRun time
    hung startup (the queue isn't valid that early); it doesn't now.
  - 0004: Mac OS started a second instance of the block driver for the
    same device; two instances on one virtqueue steal each other's
    completions. The first instance now marks the device in the Name
    Registry (`EncoreOS,driver-active`) and later ones decline.
  - 0003 makes the loader skip device-tree nodes without
    `assigned-addresses` (defensive; the second instance did not come
    from there).
  Checked: a 32 MB HFS image on virtio-blk mounts as "VDisk"; the Finder
  duplicated a folder on it and put it away, and on the host the image
  holds "Stuff copy". All 479 probe cases match with these drivers.

QEMU needs VirtFS: macrt's build.sh now configures `--enable-virtfs`
(needs libattr headers).

## Booting Mac OS 9 from a virtio disk (no CD, no Apple IDE)

OpenBIOS can't read a Mac disk over virtio-blk, so the Mac OS ROM file is
put in memory by QEMU and the loader chain-boots it (patch 0003 extends
classicvirtio's 9P chain-boot to virtio-blk). Mac OS then finds its
startup volume through the block driver:

```sh
qemu-system-ppc -M paravirt,usb-input=off -cpu g4 -m 512 -g 1024x768x32 \
  -prom-env 'vga-ndrv?=false' \
  -device loader,addr=0x4000000,file=ndrvloader \
  -device loader,addr=0x4400000,file="Mac OS ROM" \
  -prom-env 'boot-command=init-program go' \
  -device virtio-tablet-pci -device virtio-keyboard-pci \
  -drive file=macintosh-hd.hfs,format=raw,if=none,id=hd0 \
  -device virtio-blk-pci,drive=hd0
```

The "Mac OS ROM" file comes from the user's disc (`System Folder:Mac OS
ROM`); it never enters the repository.

The CD's own System Folder refuses to run from a hard disk ("only
functions on the original media"), so a real install is needed. Done
2026-12-17 by running Apple's Mac OS Install from the CD (booted from the
IDE CD-ROM, `paravirt`) onto a blank 1.5 GB HFS volume on virtio-blk:
Options → "Update Apple Hard Disk Drivers" off, "Ignore Warning" for
"could not be checked", license accepted with the owner's permission;
about four minutes, all writes through the EncoreOS-patched block
driver. The installed disk boots to the desktop over virtio with Apple's
Setup Assistant on first start.

## Support for the virtio-net driver (2026-12-18)

`guest/virtio-net` builds an Open Transport Ethernet driver on this
transport. For it, patch 0004 adds `VInitEntry()` (start the transport
from a Name Registry entry, which is what Open Transport passes to
`InitStreamModule`), and patch 0003 makes the loader set
`device_type "network"` on the virtio-net node. `build-universal.sh` calls
`guest/virtio-net/build.sh`, which appends `ndrv-net` to the loader's
driver set.

## Startup keys

Keys held on the host before Mac OS's keyboard driver starts never reach
it (virtio-input reports key changes, not which keys are down), so Mac
OS 9's startup checks (Shift for extensions off, and others) would never
see them. The EncoreOS firmware passes keys the host names
(`-fw_cfg name=opt/encoreos/startup-keys,string=shift`) in /chosen
"encoreos,startup-keys"; `src/keyboard.c` holds them in KeyMap from the
driver's start, setting them again every 100 ms from an interrupt timer
(the Event Manager clears KeyMap when it starts, after the driver), until
the first key or mouse button from the host or 15 seconds. Names: shift,
command, option, control, space, c, d, n, p, r, t, v, x, z. Checked:
"shift" boots with extensions off (no extension icons, no Control Strip).

## Two-disk soak test

`tests/soak-two-disks.sh` repeats the run that used to freeze the block
driver with two virtio-blk disks (patches 0007 and 0008): Mac OS 9 on
the first disk, EncoreOS Media Creator reading a disc image from the
second disk and writing an install image to the same volume. Each run's
output is compared with a reference image; a run that stops moving bytes
on the second disk for 45 s is reported with the guest's NIP and a
screenshot. All inputs are the user's own files, given through
environment variables (see the script's header). `tests/vmctl.py` is the
small QMP helper it uses (screenshots, clicks, keys, HMP commands) and
works for manual testing too.
