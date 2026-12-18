# guest/virtio-bridge: the Encore Bridge transport for Mac OS 9

`.EncoreBridge`, a PowerPC NDRV on classicvirtio's transport and
virtqueues (MIT), carrying the Encore Bridge byte stream between
EncoreBridgeLib (`guest/bridge`) and `encored` over a **virtio console**
(virtio-serial port 0, no MULTIPORT): PBWrite sends, PBRead waits for
bytes with a 10-second timeout. Built and appended to the driver loader
by `build.sh` (called from `guest/classicvirtio/build-universal.sh`).

The machine needs its own **modern-only** virtio-serial device for it:

    -device virtio-serial-pci,max_ports=1,disable-legacy=on
    -chardev socket,id=br,path=ENCORED_SOCKET -device virtconsole,chardev=br

Modern-only matters: classicvirtio's debug log writes to the
emergency-write register of any `pci1af4,1003` (transitional) console,
which would mix log text into the Bridge stream; the modern device is
`pci1af4,1043`.

Why a console rather than virtio-vsock (the design's first choice): it
needs no vhost-vsock kernel module on the PC, works in every QEMU, and a
single stream suits the Bridge, whose messages carry ids.

**Status (2026-12-18): not working yet.** The EncoreOS firmware installs
the driver on the device and Mac OS opens it, but the first request from
the test app (`guest/bridge/macos9test`, "Bridge Test" in Startup Items)
never reaches `encored` and the app waits. Next: log the port's state on
the QEMU side (non-MULTIPORT port 0 "guest connected"), check that the
transmit queue is notified, and make PBRead's timeout independent of
TickCount.
