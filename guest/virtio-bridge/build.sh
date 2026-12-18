#!/bin/sh
# Build the EncoreOS virtio-bridge driver (ndrv-bridge) on classicvirtio's
# transport, and append it to the driver loader.
#
#   guest/virtio-bridge/build.sh CLASSICVIRTIO_BUILD_SRC OUT_DIR
#
# Same environment as guest/virtio-net/build.sh (Retro68 + Universal
# Interfaces); run after it, since it extends the loader that one made.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
cv=$(cd "$1" && pwd)
mkdir -p "$2"; out=$(cd "$2" && pwd)
w="$out/bridge-build"; rm -rf "$w"; mkdir -p "$w"

CDEFS="-DTYPE_BOOL -Dbool=_Bool -Dtrue=1 -Dfalse=0 -Wno-scalar-storage-order"
CFLAGS="-Os -ffunction-sections -fdata-sections -I$cv"
SUPPORT="runtime-ndrv.c transport-ndrv.c virtqueue.c allocator-ndrv.c cleanup.c log.c log-ndrv.c printf.c panic.c interruptmask.c"
for f in $SUPPORT; do
    powerpc-apple-macos-gcc $CDEFS $CFLAGS -c -o "$w/${f%.c}.o" "$cv/$f"
done
powerpc-apple-macos-gcc $CDEFS $CFLAGS -c -o "$w/virtio-bridge.o" "$here/src/virtio-bridge.c"
powerpc-apple-macos-gcc -o "$w/ndrv-bridge.so" -T "$cv/ndrv.lds" -Wl,-bE:"$cv/ndrv.exp" \
    -Wl,--gc-sections -Wl,--gc-keep-exported \
    "$w"/*.o -lStdCLib -lDriverServicesLib -lNameRegistryLib -lPCILib -lInterfaceLib -lDriverLoaderLib
MakePEF -o "$out/ndrv-bridge" "$w/ndrv-bridge.so"

cd "$cv"
cat "$out/ndrv-bridge" >> build/ndrv/allndrv
rm -f build/ndrv/ndrvloader
make build/ndrv/ndrvloader
cp build/ndrv/ndrvloader "$out/ndrvloader"
ls -l "$out/ndrv-bridge" "$out/ndrvloader"
