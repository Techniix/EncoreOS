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

**Status (2026-12-18): working end to end.** In Mac OS 9.2.2, the
"Bridge Test" app (`guest/bridge/macos9test`) called every method
through EncoreBridgeLib and this driver to a live `encored`:
bridge.version (protocol 1, three services), prefs.set
(mac-memory-mb=768, which encored saved), prefs.get, and icons.for_app,
which returned LibreOffice Writer's 14,452-byte classic icon family,
converted on the PC, inside Mac OS 9.

The first version hung in PBWrite: classicvirtio's QSend waits for a
non-zero used length, and the device reports 0 for a buffer it only
reads. The driver now waits for the transmit completion itself (with a
timeout). Reads wait with a 10-second timeout.
