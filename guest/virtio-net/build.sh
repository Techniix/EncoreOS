#!/bin/sh
# Build the EncoreOS virtio-net Open Transport driver (ndrv-net) and a
# driver loader that also installs it.
#
#   guest/virtio-net/build.sh CLASSICVIRTIO_BUILD_SRC OUT_DIR
#
# CLASSICVIRTIO_BUILD_SRC is the patched classicvirtio tree that
# guest/classicvirtio/build-universal.sh leaves in OUT/src (it has already
# built the other drivers there). Runs in the Retro68 container with
# Apple's Universal Interfaces installed (as build-universal.sh does);
# the interfaces are only used to compile.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
cv=$(cd "$1" && pwd)
mkdir -p "$2"; out=$(cd "$2" && pwd)
w="$out/net-build"; rm -rf "$w"; mkdir -p "$w"

SUPPORT="transport-ndrv.c virtqueue.c allocator-ndrv.c cleanup.c log.c log-ndrv.c printf.c panic.c interruptmask.c"
# classicvirtio's own C settings (its Makefile's CDEFS), for C files only
CDEFS="-DTYPE_BOOL -Dbool=_Bool -Dtrue=1 -Dfalse=0 -Wno-scalar-storage-order"
CFLAGS="-Os -ffunction-sections -fdata-sections -I$here/src -I$here/sheepshaver -I$cv"

for f in $SUPPORT; do
    powerpc-apple-macos-gcc $CDEFS $CFLAGS -c -o "$w/${f%.c}.o" "$cv/$f"
done
powerpc-apple-macos-gcc $CDEFS $CFLAGS -c -o "$w/virtio-net.o" "$here/src/virtio-net.c"
# SheepShaver's DLPI code, unmodified; its InitStreamModule and
# TerminateStreamModule are renamed so glue.cpp can start the device first.
powerpc-apple-macos-g++ $CFLAGS -fno-exceptions -fno-rtti -include "$here/src/sysdeps.h" \
    -DInitStreamModule=SheepInitStreamModule -DTerminateStreamModule=SheepTerminateStreamModule \
    -Wno-write-strings -c -o "$w/ether.o" "$here/sheepshaver/ether.cpp"
powerpc-apple-macos-g++ $CFLAGS -fno-exceptions -fno-rtti -include "$here/src/sysdeps.h" \
    -c -o "$w/glue.o" "$here/src/glue.cpp"

printf '%s\n' TheDriverDescription ValidateHardware GetOTInstallInfo InitStreamModule TerminateStreamModule > "$w/net.exp"
powerpc-apple-macos-g++ -o "$w/ndrv-net.so" -T "$cv/ndrv.lds" -Wl,-bE:"$w/net.exp" \
    -Wl,--gc-sections -Wl,--gc-keep-exported \
    "$w"/*.o -lStdCLib -lDriverServicesLib -lNameRegistryLib -lPCILib -lInterfaceLib
MakePEF -o "$out/ndrv-net" "$w/ndrv-net.so"

# Loader with ndrv-net appended to the embedded driver set
cd "$cv"
cat build/ndrv/ndrv-block build/ndrv/ndrv-9p build/ndrv/ndrv-input "$out/ndrv-net" > build/ndrv/allndrv
rm -f build/ndrv/ndrvloader
make build/ndrv/ndrvloader
cp build/ndrv/ndrvloader "$out/ndrvloader"
ls -l "$out/ndrv-net" "$out/ndrvloader"
