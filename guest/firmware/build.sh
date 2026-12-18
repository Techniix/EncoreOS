#!/bin/sh
# Build the EncoreOS firmware (ELF for QEMU's -bios) with a PowerPC
# cross compiler (Debian/Ubuntu: gcc-powerpc-linux-gnu).
#   guest/firmware/build.sh OUT_DIR
set -eu
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$1"; out=$(cd "$1" && pwd)
CC=${CC:-powerpc-linux-gnu-gcc}
CFLAGS="${EXTRA_CFLAGS:-} -m32 -mbig-endian -Os -ffreestanding -fno-pic -fno-stack-protector -msoft-float -mno-altivec -mregnames -Wall -Wextra -Wno-unused-parameter -nostdlib -nostartfiles"
$CC $CFLAGS -T "$here/link.ld" -Wl,--build-id=none -Wl,-N -o "$out/encoreos-fw.elf" \
    "$here/entry.S" "$here/main.c" "$here/pci.c" "$here/log.c" "$here/lib.c" "$here/fwcfg.c" "$here/tree.c" "$here/devtree.c" "$here/tree_static.c" "$here/mmu.c" "$here/cif.c" "$here/boot.c" "$here/drivers.c" "$here/console.c" "$here/font_sys.c" "$here/exc.S" -lgcc
ls -l "$out/encoreos-fw.elf"
