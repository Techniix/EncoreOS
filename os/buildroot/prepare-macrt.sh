#!/bin/sh
# Prepare the macrt source Buildroot builds as its QEMU: the pinned QEMU
# (macrt/qemu.pin) with macrt/patches applied. Prints the directory; pass
# it as MACRT_SRC to make. Needs git and meson.
#   os/buildroot/prepare-macrt.sh DIR
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
dir=$1
pin() { sed -n "s/^$1=//p" "$repo/macrt/qemu.pin"; }
if [ ! -d "$dir/.git" ]; then
    git clone --quiet --depth 1 --branch "$(pin tag)" "$(pin url)" "$dir"
    for p in "$repo"/macrt/patches/*.patch; do git -C "$dir" apply "$p"; done
    # A git checkout lacks the meson subprojects that QEMU's release
    # tarballs carry, and Buildroot configures with --disable-download:
    # fetch the ones QEMU always needs (pinned by subprojects/*.wrap).
    (cd "$dir" && meson subprojects download keycodemapdb berkeley-softfloat-3 berkeley-testfloat-3 >&2)
fi
echo "$dir"
