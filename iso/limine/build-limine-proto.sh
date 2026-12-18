#!/bin/sh
# Comparison build: the same kernel and initramfs as build-proto.sh, with
# Limine instead of GRUB, as one hybrid BIOS + UEFI, CD + USB image.
# Kept so the GRUB-vs-Limine comparison (docs/PROJECT.md decision log,
# 2026-12-18) can be re-run; not the release boot loader.
#
#   LIMINE=DIR iso/limine/build-limine-proto.sh OUT.iso [KERNEL]
#
# DIR is a checkout of Limine's binary release with its host tool built:
#   git clone --depth 1 -b v11.4.1-binary \
#       https://github.com/limine-bootloader/limine.git DIR && make -C DIR
# Limine is BSD-2-Clause. HAPPY_MAC is passed on to mkinitrd-proto.sh.
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
out=$1
kernel=${2:-/boot/vmlinuz}
L=${LIMINE:?set LIMINE to a Limine binary-release directory}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/root/boot/limine" "$work/root/EFI/BOOT"
"$here/mkinitrd-proto.sh" "$work/root/boot/initrd.gz"
cp "$kernel" "$work/root/boot/vmlinuz"
cp "$L/limine-bios.sys" "$L/limine-bios-cd.bin" "$L/limine-uefi-cd.bin" "$work/root/boot/limine/"
cp "$L/BOOTX64.EFI" "$work/root/EFI/BOOT/"
# Hidden and instant, like the GRUB build. Limine cannot see held keys
# itself (no keystatus), so Option and Shift are left to keys.c and the
# Linux-side chooser in the initramfs.
cat > "$work/root/boot/limine/limine.conf" <<'CONF'
timeout: 0
quiet: yes
/EncoreOS
    protocol: linux
    path: boot():/boot/vmlinuz
    module_path: boot():/boot/initrd.gz
    cmdline: quiet loglevel=0 console=ttyS0 vt.global_cursor_default=0 ENCOREOS_HOLD=1
CONF
xorriso -as mkisofs -R -r -J -b boot/limine/limine-bios-cd.bin \
    -no-emul-boot -boot-load-size 4 -boot-info-table -hfsplus \
    -apm-block-size 2048 --efi-boot boot/limine/limine-uefi-cd.bin \
    -efi-boot-part --efi-boot-image --protective-msdos-label \
    "$work/root" -o "$out" >/dev/null 2>&1
"$L/limine" bios-install "$out" >/dev/null 2>&1
echo "built $out"
