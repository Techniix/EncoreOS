#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Build the EncoreOS Sleep extension: assemble sleep-init.s (68k) and wrap
# it as an 'INIT' resource. Run in the Retro68 container.
#
#   os/power/sleep/build.sh OUT_DIR      -> OUT_DIR/EncoreOSSleep.bin
set -eu
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$1"; out=$(cd "$1" && pwd)
bin=${RETRO68_BIN:-/Retro68-build/toolchain/bin}
"$bin/m68k-apple-macos-as" -m68020 -o "$out/sleep-init.o" "$here/sleep-init.s"
"$bin/m68k-apple-macos-objcopy" -O binary -j .text "$out/sleep-init.o" "$out/sleep-init.code"
{
    echo '#include "MacTypes.r"'
    echo "data 'INIT' (128, sysheap, locked) {"
    od -An -v -tx1 "$out/sleep-init.code" | sed 's/ //g; s/.*/    $"&"/'
    echo '};'
    echo "resource 'vers' (1) {"
    echo '    0x01, 0x00, release, 0x00, verUS, "1.0", "1.0, EncoreOS: Special > Sleep puts the PC to sleep"'
    echo '};'
} > "$out/sleep.r"
rinc=$(dirname "$(find "$bin/.." -name MacTypes.r | head -n 1)")
"$bin/Rez" -I "$rinc" -I "$out" -t INIT -c EnSl -o "$out/EncoreOSSleep.bin" "$out/sleep.r"
