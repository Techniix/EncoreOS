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

## A wait that looked like work

An idle desktop ran 110 million instructions in a burst every three
seconds: a program waiting for the Bridge. Mac OS stands still while a Bridge
call is answered, so a slow answer is a hitch for everyone.
`ENCORED_TRACE=1` prints how long each call took. Here it was `disks.pc`,
which gave a file server that did not run 100 ms to answer, each time.
