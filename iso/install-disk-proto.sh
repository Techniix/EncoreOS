#!/bin/sh
# EncoreOS internal-disk install prototype (M6): lay out a disk *image*
# so it boots on PCs with legacy BIOS and with UEFI.
#
#   iso/install-disk-proto.sh DISK.img SIZE_MB [KERNEL]
#
# Layout (GPT, with the protective MBR that BIOS boot code sits in):
#   1  1 MiB   BIOS boot partition (EF02): GRUB's core image for BIOS
#   2  256 MiB EFI system partition (EF00, FAT32): GRUB for UEFI at the
#              removable path EFI/BOOT/BOOTX64.EFI, plus kernel, initramfs
#              and grub.cfg (shared by both paths)
#   3  rest    EncoreOS data (ext4, label ENCOREOS-DATA): the installed
#              Mac OS disk, its ROM file and the settings; mounted at
#              /var/lib/encoreos by the system (os/buildroot fstab)
# ROOTFS=FILE puts the EncoreOS system (rootfs.squashfs) in /encoreos on
# the ESP, where the initramfs finds it; the ESP grows to fit.
# Works on image files only, through a loop device, so it can never touch
# a real disk; the real installer (M6, Mac OS 9 style) will reuse the
# layout with the user's confirmation.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
img=$1; size=$2; kernel=${3:-/boot/vmlinuz}
case "$img" in /dev/*) echo "image files only" >&2; exit 1 ;; esac
for t in sgdisk grub-install mkfs.vfat mkfs.ext4 losetup cpio busybox; do
    command -v "$t" >/dev/null || { echo "missing: $t" >&2; exit 1; }
done
esp_mb=256
if [ -n "${ROOTFS:-}" ]; then
    esp_mb=$(( $(stat -c %s "$ROOTFS") / 1048576 + 128 ))
fi
rm -f "$img"
truncate -s "${size}M" "$img"
sgdisk -n 1:2048:+1M -t 1:EF02 -c 1:"BIOS boot" \
          -n 2:0:+${esp_mb}M -t 2:EF00 -c 2:"EFI system" \
          -n 3:0:0 -t 3:8300 -c 3:"EncoreOS data" "$img" >/dev/null
# whole disk, and the ESP on its own loop device by offset (containers
# and build hosts often have no udev to create partition nodes)
first=$(sgdisk -i 2 "$img" | sed -n 's/^First sector: \([0-9]*\).*/\1/p')
last=$(sgdisk -i 2 "$img" | sed -n 's/^Last sector: \([0-9]*\).*/\1/p')
[ -n "$first" ] && [ -n "$last" ] || { echo "partitioning failed" >&2; exit 1; }
dfirst=$(sgdisk -i 3 "$img" | sed -n 's/^First sector: \([0-9]*\).*/\1/p')
dlast=$(sgdisk -i 3 "$img" | sed -n 's/^Last sector: \([0-9]*\).*/\1/p')
dev=$(losetup -f --show "$img")
esp=$(losetup -f --show -o $((first * 512)) --sizelimit $(((last - first + 1) * 512)) "$img")
mnt=$(mktemp -d)
cleanup() { umount "$mnt" 2>/dev/null || true; losetup -d "$esp"; losetup -d "$dev"; rmdir "$mnt"; }
trap cleanup EXIT
mkfs.vfat -F 32 -n ENCOREOS "$esp" >/dev/null
data=$(losetup -f --show -o $((dfirst * 512)) --sizelimit $(((dlast - dfirst + 1) * 512)) "$img")
mkfs.ext4 -q -L ENCOREOS-DATA "$data"
losetup -d "$data"
mount "$esp" "$mnt"
mkdir -p "$mnt/boot/grub"
cp "$kernel" "$mnt/boot/vmlinuz"
if [ -n "${ROOTFS:-}" ]; then
    mkdir -p "$mnt/encoreos"
    cp "$ROOTFS" "$mnt/encoreos/rootfs.squashfs"
fi
"$here/mkinitrd-proto.sh" "$mnt/boot/initrd.gz"
cp "$here/grub.cfg" "$mnt/boot/grub/grub.cfg"
python3 "$here/theme/make-theme.py" "$mnt/boot/grub/theme"
# The ESP is its own loop device here, so GRUB cannot see that it is a
# GPT partition of the disk: name the modules the BIOS core needs.
grub-install --target=i386-pc --modules="part_gpt fat search search_fs_uuid" \
    --boot-directory="$mnt/boot" "$dev" 2>/dev/null
grub-install --target=x86_64-efi --efi-directory="$mnt" --boot-directory="$mnt/boot" \
    --removable --no-nvram 2>/dev/null
sync
echo "made $img (BIOS + UEFI)"
