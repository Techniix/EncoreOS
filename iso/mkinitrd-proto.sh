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
# the startup splash, a small static program (splash/splash.c)
${CC:-gcc} -O2 -static -o "$work/bin/splash" "$here/splash/splash.c"
# startup keys held now, from the kernel's input devices (keys/keys.c)
${CC:-gcc} -O2 -static -o "$work/bin/keys" "$here/keys/keys.c"
chmod +x "$work/init"
(cd "$work" && find . | cpio -o -H newc --quiet | gzip -9) > "$1"
