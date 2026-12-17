# PowerPC FPU research

Tools and the prototype behind `docs/design/ppc-fpu.md`.

| File | What it is |
|---|---|
| `qemu-10.2.4-encore-fastfp.patch` | Host-FPU fast path + lazy FPSCR for QEMU 10.2.4 `target/ppc` (GPL-2.0+, as QEMU). Goes into macrt in M3. |
| `fpdiff.c` | Bit-exact differential test: 28 FP instructions × edge-case operands × 8 FPSCR states, plus random lazy chains; `--frcheck` checks FPSCR[FR] against its definition. |
| `fpbench.c` | Throughput kernels shaped like OS 9 workloads (3D transform, matmul, MathLib pattern, mixed, copy). |
| `fpcount.c` | QEMU TCG plugin: executed FP/AltiVec instructions and FPSCR reads in a running guest. |

## Reproduce

```sh
# guest tools (Ubuntu: apt install gcc-powerpc-linux-gnu)
powerpc-linux-gnu-gcc -O2 -static -mcpu=7450 -o fpdiff fpdiff.c
powerpc-linux-gnu-gcc -O2 -static -mcpu=7450 -o fpbench fpbench.c

# emulators
git clone -b v10.2.4 https://github.com/qemu/qemu && cd qemu
mkdir base && cd base && ../configure --target-list=ppc-linux-user && ninja qemu-ppc && cd ..
git apply ../qemu-10.2.4-encore-fastfp.patch
mkdir enc && cd enc && ../configure --target-list=ppc-linux-user && ninja qemu-ppc && cd ..

# verify: set ENCORE_FPSCR_FR to 0 in target/ppc/fpu_helper.c for the
# bit-identical comparison; with 1, only the FR bit may differ
base/qemu-ppc -cpu 7450 ./fpdiff 2000000 > base.txt
enc/qemu-ppc  -cpu 7450 ./fpdiff 2000000 > enc.txt && diff base.txt enc.txt
enc/qemu-ppc  -cpu 7450 ./fpdiff 500000 --frcheck

# measure
enc/qemu-ppc -cpu 7450 ./fpbench

# dynamic census of a running Mac OS 9 (qemu-system-ppc built with plugins)
gcc -O2 -shared -fPIC $(pkg-config --cflags glib-2.0) -Iqemu/include/qemu -o libfpcount.so fpcount.c
qemu-system-ppc -M mac99,via=pmu -cpu g4 ... -plugin ./libfpcount.so -d plugin -D fp.log
```

Static census of a disc extract: `encoreos fpcensus EXTRACT_DIR --rom`.
