#!/bin/sh
# Post-build: EncoreOS's session as the default target; no login prompt on
# the screen (Mac OS is the interface), a serial getty stays for debugging.
set -eu
TARGET=$1
ln -sf /usr/lib/systemd/system/multi-user.target "$TARGET/etc/systemd/system/default.target"
rm -f "$TARGET/etc/systemd/system/getty.target.wants/getty@tty1.service"
# EncoreOS data (installed Mac OS disk, its ROM file, settings): the ext4
# partition labelled ENCOREOS-DATA when the PC has one (internal-disk
# installs); without it (live media) /var/lib/encoreos stays in the RAM
# overlay. nofail and a short device timeout keep a live start quick.
fstab="$TARGET/etc/fstab"
touch "$fstab"
grep -q ENCOREOS-DATA "$fstab" || echo \
  "LABEL=ENCOREOS-DATA /var/lib/encoreos ext4 noatime,nofail,x-systemd.device-timeout=5s 0 2" >> "$fstab"
