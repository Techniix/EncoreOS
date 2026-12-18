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
# Buildroot replaces both later (M6 checklist).
set -eu
for t in grub-mkrescue xorriso mformat cpio gzip busybox; do
    command -v "$t" >/dev/null || { echo "missing: $t" >&2; exit 1; }
done
here=$(cd "$(dirname "$0")" && pwd)
out=$1
kernel=${2:-/boot/vmlinuz}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# initramfs: busybox + our init
mkdir -p "$work/initrd/bin" "$work/initrd/proc" "$work/initrd/sys" "$work/initrd/dev"
cp "$(command -v busybox)" "$work/initrd/bin/busybox"
for c in sh mount echo cat poweroff sleep uname; do ln -s busybox "$work/initrd/bin/$c"; done
cp "$here/init" "$work/initrd/init"
chmod +x "$work/initrd/init"
(cd "$work/initrd" && find . | cpio -o -H newc --quiet | gzip -9) > "$work/initrd.gz"

mkdir -p "$work/root/boot/grub"
cp "$kernel" "$work/root/boot/vmlinuz"
cp "$work/initrd.gz" "$work/root/boot/initrd.gz"
cp "$here/grub.cfg" "$work/root/boot/grub/grub.cfg"
grub-mkrescue -o "$out" "$work/root" -- -volid ENCOREOS >/dev/null 2>&1
echo "built $out"
