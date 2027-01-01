# Where Mac OS spends its time

`pages.c` is a QEMU plugin that counts executed instructions per block of
code, in slices of time.

```sh
gcc -O2 -shared -fPIC $(pkg-config --cflags glib-2.0) \
    -I<qemu>/include/qemu -I<qemu>/include/plugins -o libpages.so pages.c
mkdir -p /tmp/plug
qemu-system-ppc ... -plugin ./libpages.so
touch /tmp/plug/mark        # writes /tmp/plug/out.N: address, length, instructions
```

## BlockMove (2026-12-31)

Would a native `BlockMove` be worth having (M8)? Nanoseconds for one copy in
Mac OS 9.2.2, best of five:

| Bytes | BlockMove | BlockMoveData | memcpy (compiled) | Hypercall |
|---|---|---|---|---|
| 16 | 63 | 33 | 29 | 83 |
| 256 | 103 | 74 | 121 | 95 |
| 512 | 140 | 108 | 217 | 91 |
| 4,096 | 691 | 670 | 1,836 | 163 |
| 16,384 | 2,497 | 2,562 | 6,324 | 431 |
| 262,144 | 38,362 | 37,967 | 99,467 | 9,855 |

Faster from 512 bytes on, and up to six times. But:

- the copy routine is under **0.1 %** of the instructions while Mac OS starts
  and while folders are opened in the Finder;
- PowerPC programs reach it in the ROM's library directly, so that a patched
  trap would not be called by them.

Not made.

## Starting (2026-12-31)

In slices of a second: the first two are the firmware, about eight are Mac
OS starting, and then the disk check's dialog keeps the processor busy for
as long as nobody clicks, so that longer slices measure the dialog. Of the
eight seconds, 30 to 64 % of the instructions were three short blocks of
EncoreOS's own block driver, waiting for a read to finish. 9,900 reads of
2 KB on average, each handed from thread to thread in macrt: patch 0049 does
them at once and takes a sixth off the whole start.

### 25 seconds that were no work at all (2027-01-01)

Those figures came from a machine whose disk happened to sit in PCI slot 16.
In the real session it sat in slot 15, and Mac OS spent 25 seconds at a
blinking question mark at every start, with two reads of the disk in all
that time. The driver answers the startup question (Driver Gestalt `boot`)
with a number that has to be the disk's slot, and it gave its unit number
less 32. With the input devices, the disk and a network card moved about:

| Disk in slot | Loaded before it | Driver's answer | Waits |
|---|---|---|---|
| 16 | nothing | 16 | no |
| 18 | tablet, keyboard | 18 | no |
| 17 | tablet | 17 | no |
| 18 | tablet | 17 | yes |
| 16 | tablet | 17 | yes |
| 15 | nothing | 16 | yes |

With classicvirtio patch 0010 (the driver reads its slot) none of eight slots
waits. A measuring machine has to have the devices of the real one, in their
order.

### Ten seconds of AppleTalk (2027-01-01)

With that gone and encored running, a start is finished after 29 seconds, and
in two places the processor has nothing to do. What goes over the network
then: ten address probes 0.2 s apart and six requests for a router 0.5 s
apart while the extensions load, and four rounds of registering the
computer's name 0.8 s apart before the Finder comes. Nobody can answer, as
the network of a session carries TCP/IP only. With AppleTalk inactive the
desktop is finished after 19 seconds, with one core busy from beginning to
end. New installations are set to that (`os/pcdisks/appletalk.c`).

Without encored a start takes ten seconds longer, waiting for the Bridge: one
more thing a measuring machine has to have.

## A wait that looked like work

An idle desktop ran 110 million instructions in a burst every three
seconds: a program waiting for the Bridge. Mac OS stands still while a Bridge
call is answered, so a slow answer is a hitch for everyone.
`ENCORED_TRACE=1` prints how long each call took. Here it was `disks.pc`,
which gave a file server that did not run 100 ms to answer, each time.
