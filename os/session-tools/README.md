# EncoreOS session tools

Small C programs the EncoreOS session (`os/buildroot/board/encoreos/
rootfs-overlay/usr/libexec/encoreos/session`) uses on the PC. Built into
the image by the `encoreos-tools` Buildroot package; `test.sh` tests them
(CI: `host.yml`).

| Program | Does |
|---|---|
| `mkhfs [-l NAME] IMAGE SIZE_MB` | A blank HFS volume ("Macintosh HD") for the first start, up to 2047 MB. Written from the published HFS format; same layout as hfsutils' `hformat` (the test compares them byte for byte, dates aside) |
| `qmpwatch SOCKET` | Waits on macrt's QMP socket and prints how Mac OS stopped: `guest-shutdown` (Shut Down: the PC powers off) or `guest-reset` (Restart: the session starts Mac OS again, with any new settings) |
| `alert [-b BUTTON] MESSAGE [EXPLANATION]` | A Mac OS 9 Platinum alert on the start-up grey (KMS), for when Mac OS cannot start: no Mac OS and no disc, an unreadable disc, no room. Waits for Return. Shares `iso/drmfb` with the initramfs's chooser; `DRMFB_SHOT=FILE.ppm` draws into a picture for tests |
| `macdisc` (`iso/macdisc`) | Finds the user's disc on the install media; `--rom FILE OFFSET OUT` copies its Mac OS ROM file; `--installed FILE` checks that a disk holds a Mac OS that can start |

## Trying the session on a development machine

The session script takes overrides, so it runs against a local macrt
build without KMS, PipeWire or the real paths:

```sh
ENCOREOS_DATA=/tmp/encoreos-data ENCOREOS_SHARE=$HOME/vm/drivers \
ENCOREOS_QEMU=path/to/qemu-system-ppc ENCOREOS_DISPLAY=gtk ENCOREOS_AUDIO=none \
ENCOREOS_EXTRA="-qmp unix:/tmp/inst.sock,server,nowait" \
PATH=dir-with-the-tools:$PATH sh os/buildroot/.../session
```

Put a `systemctl` stub first in `PATH`: Shut Down in Mac OS ends with
`systemctl poweroff`.
