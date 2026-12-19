#!/bin/sh
# Build Archaic (tenox7/archaic, Apache-2.0), WRP's own browser, for
# PowerPC Mac OS 9: EncoreOS's "Full web" client (docs/PROJECT.md).
#
#   guest/web/archaic/build.sh OUT_DIR
#
# Runs inside the Retro68 container (as CI's guest job does). Fetches
# Archaic at the pinned commit, adds the PowerPC pieces kept here, builds
# with the retroppc toolchain and leaves OUT_DIR/Archaic.bin (MacBinary).
set -eu
ARCHAIC_COMMIT=08dda316064e0aed512af73bcff29184f7c3da14
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$1"; out=$(cd "$1" && pwd)
w=$(mktemp -d)
git clone -q https://github.com/tenox7/archaic.git "$w/archaic"
git -C "$w/archaic" checkout -q "$ARCHAIC_COMMIT"
cd "$w/archaic/src"
git apply "$here/0001-cmake-powerpc-build.patch"
cp "$here/dnr_ppc.c" "$here/ppccompat.c" .
cmake -S . -B build-ppc \
    -DCMAKE_TOOLCHAIN_FILE=/Retro68-build/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake >/dev/null
cmake --build build-ppc
cp build-ppc/Archaic.bin "$out/Archaic.bin"
ls -l "$out/Archaic.bin"
