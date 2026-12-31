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

- the copy routine is **0.01 to 0.06 %** of the instructions while Mac OS
  starts, and 0.08 to 0.09 % while folders are opened in the Finder;
- PowerPC programs reach it in the ROM's library directly, so that a patched
  trap would not be called by them.

Not made. The same counts while Mac OS starts: 22 to 24 % in one 64 KB of the
ROM's library, 15 to 16 % in the 68K emulator.

## A wait that looked like work

An idle desktop ran 110 million instructions in a burst every three
seconds: a program waiting for the Bridge. Mac OS stands still while a Bridge
call is answered, so a slow answer is a hitch for everyone.
`ENCORED_TRACE=1` prints how long each call took. Here it was `disks.pc`,
which gave a file server that did not run 100 ms to answer, each time.
