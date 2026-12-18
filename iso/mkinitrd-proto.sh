#!/bin/sh
# The prototype initramfs (busybox + init), shared by the ISO and disk
# builders.   iso/mkinitrd-proto.sh OUT.gz
set -eu
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/bin" "$work/proc" "$work/sys" "$work/dev"
cp "$(command -v busybox)" "$work/bin/busybox"
for c in sh mount echo cat poweroff sleep uname; do ln -s busybox "$work/bin/$c"; done
cp "$here/init" "$work/init"
chmod +x "$work/init"
(cd "$work" && find . | cpio -o -H newc --quiet | gzip -9) > "$1"
