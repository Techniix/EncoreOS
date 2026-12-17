# PowerPC control-flow research

`cpubench.c`: call, return, function-pointer (TVector), cross-fragment,
Toolbox, jump-table and recursion kernels. Builds as a Mac OS 9 app
(`probe/cpubench`, timed with Microseconds(), writes
`Results:cpubench.out` under the oracle VM) and as a Linux program for
`qemu-ppc` user mode:

```sh
powerpc-linux-gnu-gcc -O2 -mcpu=750 -fno-builtin -o cpubench cpubench.c -lm
qemu-ppc -cpu 7450 -L /usr/powerpc-linux-gnu ./cpubench
```

The emulator changes it measures (inline jump-cache probe, BAT flush
threshold) are part of `macrt/patches/0001-tcg-ppc-encoreos-fast-paths.patch`;
results are in `docs/design/translation-roadmap.md`.
