#!/bin/sh
# Build all of classicvirtio's PowerPC drivers (input, 9P, block) with
# Apple's Universal Interfaces, using classicvirtio's own Makefile, plus
# EncoreOS's keyboard support (src/keyboard.c, patches/).
#
#   guest/classicvirtio/build-universal.sh SRC_DIR OUT_DIR
#
# Run inside the Retro68 container after its docker-entrypoint.sh has
# installed the Universal Interfaces (INTERFACES=universal plus
# INTERFACESFILE, a MacBinary DiskCopy image such as MPW 3.5 GM). The
# interfaces are only used to compile; nothing from them is copied into
# EncoreOS or its artifacts, which hold our compiled drivers only.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
orig=$(cd "$1" && pwd)
mkdir -p "$2"; out=$(cd "$2" && pwd)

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
make ndrv
cp build/ndrv/ndrvloader build/ndrv/ndrv-* "$out"/ 2>/dev/null || true
cp build/ndrv/ndrvloader "$out"/
# EncoreOS virtio-net Open Transport driver; replaces the loader with one
# that also installs it.
"$here"/../virtio-net/build.sh "$src" "$out"
# EncoreOS virtio-sound driver; appended to the same loader.
"$here"/../virtio-sound/build.sh "$src" "$out"
# EncoreOS Encore Bridge transport (virtio console); appended too.
"$here"/../virtio-bridge/build.sh "$src" "$out"

ls -l "$out"
