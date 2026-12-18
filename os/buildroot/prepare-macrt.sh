#!/bin/sh
# Prepare the macrt source Buildroot builds as its QEMU: the pinned QEMU
# (macrt/qemu.pin) with macrt/patches applied. Prints the directory; pass
# it as MACRT_SRC to make.
#   os/buildroot/prepare-macrt.sh DIR
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
dir=$1
pin() { sed -n "s/^$1=//p" "$repo/macrt/qemu.pin"; }
if [ ! -d "$dir/.git" ]; then
    git clone --quiet --depth 1 --branch "$(pin tag)" "$(pin url)" "$dir"
    for p in "$repo"/macrt/patches/*.patch; do git -C "$dir" apply "$p"; done
fi
echo "$dir"
