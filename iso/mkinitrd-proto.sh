#!/bin/sh
# The prototype initramfs (busybox + init), shared by the ISO and disk
# builders.   iso/mkinitrd-proto.sh OUT.gz
# HAPPY_MAC=FILE adds the Happy Mac for the splash: happymac.raw made by
# `encoreos splash-art` from the user's own Mac OS ROM file (build output
# only, never committed).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/bin" "$work/proc" "$work/sys" "$work/dev"
cp "$(command -v busybox)" "$work/bin/busybox"
for c in sh mount umount mkdir switch_root echo cat cp dd sed tail poweroff reboot sleep uname printf dmesg findfs grep cut head; do ln -s busybox "$work/bin/$c"; done
cp "$here/init" "$work/init"
# the startup splash, a small static program (splash/splash.c)
${CC:-gcc} -O2 -static -o "$work/bin/splash" "$here/splash/splash.c"
# the Linux-side Startup Disk chooser (chooser/chooser.c), with the
# firmware's UI font and the theme's pixels
fw="$here/../guest/firmware"
${CC:-gcc} -O2 -static -I"$fw" -o "$work/bin/chooser" "$here/chooser/chooser.c" "$here/drmfb/drmfb.c" "$fw/font_sys.c"
mkdir -p "$work/theme"
python3 "$here/theme/make-theme.py" "$work/theme.tmp" >/dev/null
cp "$work/theme.tmp/chooser.bgra" "$work/theme.tmp/icons/encoreos.bgra" "$work/theme/"
rm -rf "$work/theme.tmp"
# the UEFI boot entries (efiboot/efiboot.c)
${CC:-gcc} -O2 -static -o "$work/bin/efiboot" "$here/efiboot/efiboot.c"
# the user's Mac OS disc on the install media (macdisc/macdisc.c, with
# the Media Creator's disc check)
mc="$here/../os/mediacreator/core"
${CC:-gcc} -O2 -static -o "$work/bin/macdisc" "$here/macdisc/macdisc.c" "$mc/disc.c"
# the startup chime (chime/chime.c, tinyalsa vendored)
ta="$here/chime/vendor/tinyalsa"
${CC:-gcc} -O2 -static -std=gnu17 -I"$ta/include" -o "$work/bin/chime" "$here/chime/chime.c" \
    "$ta/src/pcm.c" "$ta/src/pcm_hw.c" "$ta/src/limits.c" "$ta/src/mixer.c" "$ta/src/mixer_hw.c" \
    "$ta/src/snd_card_plugin.c" -lm
# startup keys held now, from the kernel's input devices (keys/keys.c)
${CC:-gcc} -O2 -static -o "$work/bin/keys" "$here/keys/keys.c"
if [ -n "${HAPPY_MAC:-}" ]; then
    mkdir -p "$work/etc/encoreos"
    cp "$HAPPY_MAC" "$work/etc/encoreos/happymac.raw"
fi
# INITRD_MODULES="a.ko ...": kernel modules the init loads first, for
# testing with a distribution kernel that builds iso9660/overlay as
# modules (the EncoreOS kernel has them built in)
if [ -n "${INITRD_MODULES:-}" ]; then
    mkdir -p "$work/modules"
    for m in $INITRD_MODULES; do
        cp "$m" "$work/modules/"
        basename "$m" >> "$work/modules/order"   # load order (dependencies first)
    done
    ln -s busybox "$work/bin/insmod"
fi
chmod +x "$work/init"
(cd "$work" && find . | cpio -o -H newc --quiet | gzip -9) > "$1"
