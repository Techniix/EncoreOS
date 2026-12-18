#!/bin/sh
# Post-build: EncoreOS's session as the default target; no login prompt on
# the screen (Mac OS is the interface), a serial getty stays for debugging.
set -eu
TARGET=$1
ln -sf /usr/lib/systemd/system/multi-user.target "$TARGET/etc/systemd/system/default.target"
rm -f "$TARGET/etc/systemd/system/getty.target.wants/getty@tty1.service"
