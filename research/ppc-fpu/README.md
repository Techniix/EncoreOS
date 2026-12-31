# PowerPC FPU research

Tools and the prototype behind `docs/design/ppc-fpu.md`.

The QEMU patch itself now lives in `macrt/patches/` (0001–0006, 0034–0036)
(host-FP TCG opcodes, inline guarded FP fast paths and lazy FPSCR, inline
lfs/stfs, AltiVec float and vperm on host SIMD, the inline jump-cache
probe, the BAT flush threshold and the SMC code-range fast path).

| File | What it is |
|---|---|
| `fpdiff.c` | Bit-exact differential test: 28 FP instructions × edge-case operands × 8 FPSCR states, plus random lazy chains; `--frcheck` checks FPSCR[FR] against its definition, `--fxcheck` when FX is set and that compares leave FI and FR alone. |
| `fpbench.c` | Throughput kernels shaped like OS 9 workloads (3D transform, matmul, MathLib pattern, mixed, copy). Also builds as a Mac OS 9 app (`probe/fpbench`, adds Apple MathLib sin/cos). |
| `vfpdiff.c` | AltiVec differential test (float ops and vperm, Java and non-Java mode); `--bench` for throughput. |
| `vintdiff.c` | The other AltiVec instructions (102: sums, packs, multiplies, saturation, shifts, conversions, estimates, compares) with VSCR[SAT] and CR6; `--bench` for throughput; `--estimates` holds `vrefp`, `vrsqrtefp`, `vexptefp` and `vlogefp` to the architecture's accuracy. |
| `vexhaust.c` | Every one of the 2^32 single operands through `vrefp`, `vrsqrtefp`, `vlogefp` or `vexptefp`, a checksum per 1/256 of the range; the output of two builds must be the same. |
| `fpcount.c` | QEMU TCG plugin: executed FP/AltiVec instructions and FPSCR reads in a running guest. |

## Reproduce

```sh
# guest tools (Ubuntu: apt install gcc-powerpc-linux-gnu)
powerpc-linux-gnu-gcc -O2 -static -mcpu=7450 -o fpdiff fpdiff.c
powerpc-linux-gnu-gcc -O2 -static -mcpu=7450 -o fpbench fpbench.c

# emulators
git clone -b v10.2.4 https://github.com/qemu/qemu && cd qemu
mkdir base && cd base && ../configure --target-list=ppc-linux-user && ninja qemu-ppc && cd ..
for p in $(cat ../macrt/patches/series); do git apply ../macrt/patches/$p; done   # paths from the EncoreOS repo
mkdir enc && cd enc && ../configure --target-list=ppc-linux-user && ninja qemu-ppc && cd ..

# verify: set ENCORE_FPSCR_FR to 0 in target/ppc/fpu_helper.c for the
# bit-identical comparison; with 1, only the FR bit may differ
base/qemu-ppc -cpu 7450 ./fpdiff 2000000 > base.txt
enc/qemu-ppc  -cpu 7450 ./fpdiff 2000000 > enc.txt && diff base.txt enc.txt
enc/qemu-ppc  -cpu 7450 ./fpdiff 500000 --frcheck

# AltiVec
powerpc-linux-gnu-gcc -O2 -static -mcpu=7450 -maltivec -mabi=altivec -o vfpdiff vfpdiff.c
base/qemu-ppc -cpu 7450 ./vfpdiff 2000000 > vbase.txt
enc/qemu-ppc  -cpu 7450 ./vfpdiff 2000000 > venc.txt && diff vbase.txt venc.txt

# measure
enc/qemu-ppc -cpu 7450 ./fpbench

# inside Mac OS 9 (patched qemu-system-ppc as the oracle emulator)
ENCOREOS_QEMU=enc-sys/qemu-system-ppc encoreos oracle run BOOT.img EncoreOSFPBench.bin \
    --expect fpbench.done --collect out

# dynamic census of a running Mac OS 9 (qemu-system-ppc built with plugins)
gcc -O2 -shared -fPIC $(pkg-config --cflags glib-2.0) -Iqemu/include/qemu -o libfpcount.so fpcount.c
qemu-system-ppc -M mac99,via=pmu -cpu g4 ... -plugin ./libfpcount.so -d plugin -D fp.log
```

Static census of a disc extract: `encoreos fpcensus EXTRACT_DIR --rom`.
