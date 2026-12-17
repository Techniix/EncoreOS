#!/bin/sh
# Build classicvirtio's PowerPC virtio-input NDRV (and the Open Firmware
# loader that installs it) against Retro68's Multiversal interfaces plus
# EncoreOS's clean-room declarations in this folder.
#
#   guest/classicvirtio/build.sh SRC_DIR OUT_DIR
#
# StdCLib is not linked: Retro68 ships no import stub for it, and its own
# C library provides what the drivers use.
#
# Only the input driver for now: the 9P and block drivers need the File
# System Manager and Disks interfaces (see docs/PROJECT.md, known issues).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
orig=$(cd "$1" && pwd)
mkdir -p "$2"; out=$(cd "$2" && pwd)

# Work on a copy with EncoreOS's patches applied (patches/*.patch) and our
# own sources (src/) alongside classicvirtio's.
src="$out/src"
rm -rf "$src"; mkdir -p "$src"
cp -R "$orig"/. "$src"/
rm -rf "$src/.git" "$src/build"
for p in "$here"/patches/*.patch; do
    [ -e "$p" ] || continue
    echo "applying $(basename "$p")"
    patch -d "$src" -p1 --no-backup-if-mismatch < "$p"
done
cp "$here"/src/*.c "$here"/src/*.h "$src"/
cd "$src"

CDEFS="-DTYPE_BOOL -Dbool=_Bool -Dtrue=1 -Dfalse=0 -Wno-scalar-storage-order -Wall"
INC="-I$here/include -include $here/compat.h"
SUPPORT="keyboard.c transport-ndrv.c virtqueue.c allocator-ndrv.c runtime-ndrv.c log-ndrv.c log.c printf.c panic.c interruptmask.c scrollwheel.c cleanup.c"

powerpc-apple-macos-gcc -o "$out/ndrv-input.so" $CDEFS $INC \
    -Os -ffunction-sections -fdata-sections \
    -T ndrv.lds -Wl,-bE:ndrv.exp -Wl,--gc-sections -Wl,--gc-keep-exported \
    device-input.c $SUPPORT \
    -lDriverServicesLib -lNameRegistryLib -lPCILib -lVideoServicesLib \
    -lDriverLoaderLib -lInterfaceLib -lControlsLib
MakePEF -o "$out/ndrv-input" "$out/ndrv-input.so"

# The loader embeds build/ndrv/allndrv (ndrvloader.s .incbin)
mkdir -p build/ndrv
cp "$out/ndrv-input" build/ndrv/allndrv
powerpc-apple-macos-gcc $CDEFS -Os -e entrytvec \
    -Wl,--section-start=.data=0x100000 -Wl,--section-start=.text=0x200000 \
    -o "$out/ndrvloader" ndrvloader.s ndrvloader.c
ls -l "$out"
