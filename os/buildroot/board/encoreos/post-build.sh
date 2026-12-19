#!/bin/sh
# Post-build: EncoreOS's session as the default target and no login prompt
# anywhere: Mac OS 9 is single-user and starts straight into the Finder, and
# so does EncoreOS (owner, 2026-12-18). Neither the screen's getty nor the
# serial-port getty that systemd's generator would start for console=ttyS0.
# (Development builds can unmask serial-getty@.service.)
set -eu
TARGET=$1
ln -sf /usr/lib/systemd/system/multi-user.target "$TARGET/etc/systemd/system/default.target"
rm -f "$TARGET/etc/systemd/system/getty.target.wants/getty@tty1.service"
ln -sf /dev/null "$TARGET/etc/systemd/system/serial-getty@.service"
ln -sf /dev/null "$TARGET/etc/systemd/system/getty@.service"
# EncoreOS data (installed Mac OS disk, its ROM file, settings): the ext4
# partition labelled ENCOREOS-DATA when the PC has one (internal-disk
# installs); without it (live media) /var/lib/encoreos stays in the RAM
# overlay. nofail and a short device timeout keep a live start quick.
fstab="$TARGET/etc/fstab"
touch "$fstab"
grep -q ENCOREOS-DATA "$fstab" || echo \
  "LABEL=ENCOREOS-DATA /var/lib/encoreos ext4 noatime,nofail,x-systemd.device-timeout=5s 0 2" >> "$fstab"
