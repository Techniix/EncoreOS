#!/bin/sh
# Build QEMU's Mac OS VGA display driver (QemuMacDrivers' QemuVGADriver,
# GPL-2.0, (C) Benjamin Herrenschmidt, Samuel Rydh and contributors) with
# Retro68 and Apple's Universal Interfaces, plus EncoreOS patches.
#
#   guest/qemu-vga/build.sh QEMUMACDRIVERS_SRC OUT_DIR
#
# Upstream is a CodeWarrior project with classic Mac (CR) line endings;
# the sources are converted to LF first. Runs in the Retro68 container with
# the Universal Interfaces installed (see guest/classicvirtio/build-universal.sh).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$1" && pwd)
mkdir -p "$2"; out=$(cd "$2" && pwd)
w="$out/vga-build"; rm -rf "$w"; mkdir -p "$w/src" "$w/shared"
for f in "$src"/QemuVGADriver/src/* "$src"/shared/*; do
    d="$w/$(basename "$(dirname "$f")")"
    tr '\r' '\n' < "$f" > "$d/$(basename "$f")"
done
for p in "$here"/patches/*.patch; do
    [ -e "$p" ] || continue
    echo "applying $(basename "$p")"
    patch -d "$w" -p1 --no-backup-if-mismatch < "$p"
done
CFLAGS="-Os -Wno-int-conversion -Wno-incompatible-pointer-types -Wno-implicit-function-declaration -Wno-return-mismatch -ffunction-sections -fdata-sections -I$w/src -I$w/shared"
objs=""
for f in DriverDoDriverIO DriverGestaltHandler DriverQDCalls QemuEdid QemuVga; do
    powerpc-apple-macos-gcc $CFLAGS -c -o "$w/$f.o" "$w/src/$f.c"
    objs="$objs $w/$f.o"
done
powerpc-apple-macos-gcc $CFLAGS -c -o "$w/MacDriverUtils.o" "$w/shared/MacDriverUtils.c"
printf '%s\n' TheDriverDescription DoDriverIO > "$w/vga.exp"
powerpc-apple-macos-gcc -o "$w/qemu_vga.so" -nostartfiles -T "$here/ndrv.lds" -Wl,-bE:"$w/vga.exp" -Wl,--gc-sections -Wl,--gc-keep-exported \
    $objs "$w/MacDriverUtils.o" \
    -lDriverServicesLib -lNameRegistryLib -lPCILib -lVideoServicesLib -lInterfaceLib
MakePEF -o "$out/qemu_vga.ndrv" "$w/qemu_vga.so"
ls -l "$out/qemu_vga.ndrv"
