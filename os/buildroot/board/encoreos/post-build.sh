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
# which EncoreOS this is (About EncoreOS, updates): "COMMIT DATE" from CI
echo "${ENCOREOS_VERSION:-development}" > "$TARGET/etc/encoreos-release"
# CUPS's own LPD server would take port 515 on every network interface;
# encored serves Mac OS's LaserWriter there, on the loopback only
ln -sf /dev/null "$TARGET/etc/systemd/system/cups-lpd.socket"
rm -f "$TARGET/etc/systemd/system/sockets.target.wants/cups-lpd.socket"

# The scanner service (saned) is the one place that knows the PC's scanners:
# it asks no other one (net), takes no webcam for a scanner (v4l) and leaves
# network scanners to sane-airscan, which would show them twice with escl
sed -i -E 's/^(net|v4l|escl)$/#\1/' "$TARGET/etc/sane.d/dll.conf"
# Control-Alt-Delete restarts a frozen Mac OS (zapkey), never the whole PC
ln -sf /dev/null "$TARGET/etc/systemd/system/ctrl-alt-del.target"
# EncoreOS data (installed Mac OS disk, its ROM file, settings): the ext4
# partition labelled ENCOREOS-DATA when the PC has one (internal-disk
# installs); without it (live media) /var/lib/encoreos stays in the RAM
# overlay. nofail and a short device timeout keep a live start quick.
# (the EncoreOS data partition is mounted by encoreos-data-generator, by
# PARTUUID; an older LABEL= line is removed)
fstab="$TARGET/etc/fstab"
touch "$fstab"
sed -i '/ENCOREOS-DATA/d' "$fstab"
# NVIDIA firmware for nouveau, which Buildroot's linux-firmware package has
# no option for: the GSP and signed firmware of Turing and later (GTX 16,
# RTX 20/30/40/50, e.g. an Acer Nitro 5's GTX 1650 and the owner's RTX
# 5070). Without it nouveau cannot run these cards beyond a bare display,
# and Blackwell (RTX 50) not at all. Taken from the linux-firmware source
# Buildroot already downloaded and built (same version, same licence file,
# LICENCE.nvidia, installed beside it). Symlinks are kept: the chips share
# most files.
fw=$(ls -d "${BUILD_DIR:-/nonexistent}"/linux-firmware-*/nvidia 2>/dev/null | head -n 1)
if [ -n "$fw" ]; then
    mkdir -p "$TARGET/lib/firmware/nvidia"
    for chip in "$fw"/tu1* "$fw"/ga1* "$fw"/ad1* "$fw"/gb* "$fw"/gh1*; do
        [ -e "$chip" ] && cp -a "$chip" "$TARGET/lib/firmware/nvidia/"
    done
    cp "$fw/../LICENCE.nvidia" "$TARGET/lib/firmware/" 2>/dev/null || true
    # a link to a chip left out would be a missing file at runtime: say so
    find "$TARGET/lib/firmware/nvidia" -xtype l -exec echo "post-build: dangling NVIDIA firmware link:" {} \; >&2
else
    echo "post-build: linux-firmware source not found; no NVIDIA firmware" >&2
fi

# The Linux apps menu offers "Terminal" (encoreos-terminal.desktop); foot's
# own entries (the terminal itself, its server and client) are not shown
rm -f "$TARGET"/usr/share/applications/*foot*.desktop
# nor CUPS's web page (Mac OS shows the printers)
rm -f "$TARGET/usr/share/applications/cups.desktop"
