#!/bin/sh
# EncoreOS PC boot prototype (M6): one hybrid ISO that boots on PCs with
# legacy BIOS (MBR, El Torito) and with UEFI, from a USB stick or a CD.
#
#   iso/build-proto.sh OUT.iso [KERNEL]
#
# Boot loader: GRUB 2 via grub-mkrescue (packages grub-pc-bin,
# grub-efi-amd64-bin, xorriso, mtools), which writes both boot paths into
# one image. Hidden and instant (timeout 0, no menu); holding Option/Alt
# while it starts shows the menu, the PC counterpart of the Mac startup
# picker. The kernel comes from the build host for now (default
# /boot/vmlinuz); the initramfs is busybox and reports how the PC booted.
# With ROOTFS= and the Buildroot kernel it starts the EncoreOS system.
set -eu
for t in grub-mkrescue xorriso mformat cpio gzip busybox; do
    command -v "$t" >/dev/null || { echo "missing: $t" >&2; exit 1; }
done
here=$(cd "$(dirname "$0")" && pwd)
out=$1
kernel=${2:-/boot/vmlinuz}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

"$here/mkinitrd-proto.sh" "$work/initrd.gz"

mkdir -p "$work/root/boot/grub"
cp "$kernel" "$work/root/boot/vmlinuz"
cp "$work/initrd.gz" "$work/root/boot/initrd.gz"
# ROOTFS=FILE: the EncoreOS system (os/buildroot's rootfs.squashfs). The
# initramfs mounts it from /encoreos on the boot media and switches root;
# use it with the Buildroot kernel (bzImage) as KERNEL.
if [ -n "${ROOTFS:-}" ]; then
    mkdir -p "$work/root/encoreos"
    cp "$ROOTFS" "$work/root/encoreos/rootfs.squashfs"
fi
python3 "$here/theme/make-theme.py" "$work/root/boot/grub/theme"
if [ -n "${SHOW_MENU:-}" ]; then
    sed 's/^#@SHOW_MENU@$/set timeout=-1; set timeout_style=menu/' "$here/grub.cfg"
else
    cat "$here/grub.cfg"
fi > "$work/root/boot/grub/grub.cfg"
# DISC_PARTITION_MB=N (the Media Creator's base image): an appended
# partition of N MiB, MBR entry 4 / GPT entry, type 0x83, all zeros; the
# Media Creator writes the user's Mac OS disc image into it unchanged and
# the initramfs finds it there (macdisc/macdisc.c)
extra=""
if [ -n "${DISC_PARTITION_MB:-}" ]; then
    truncate -s "${DISC_PARTITION_MB}M" "$work/disc-partition.img"
    extra="-append_partition 4 0x83 $work/disc-partition.img"
fi
# UPDATE_TAR=FILE: also the system as an update bundle (boot files and
# rootfs.squashfs, as tools/encoreos/update.py installs them)
if [ -n "${UPDATE_TAR:-}" ]; then
    tar -C "$work/root" -cf "$UPDATE_TAR" boot encoreos
fi
grub-mkrescue -o "$out" "$work/root" -- -volid ENCOREOS $extra >/dev/null 2>&1
echo "built $out"
