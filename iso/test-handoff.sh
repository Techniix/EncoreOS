#!/bin/sh
# Test the initramfs hand-off to the EncoreOS system (iso/init): a tiny
# test root (busybox) as rootfs.squashfs, on install media (CD and USB,
# BIOS and UEFI) and on the internal-disk layout (BIOS and UEFI, with
# the ENCOREOS-DATA partition). The test root's init reports that it
# runs on the overlay, what the initramfs handed over, and the data
# partition, then powers off.
#   sudo iso/test-handoff.sh KERNEL     (KVER=version of its modules,
#                                        default the running kernel's)
# Needs what build-proto.sh, install-disk-proto.sh and test-proto.sh
# need, plus squashfs-tools and busybox-static. With a distribution
# kernel, its isofs and overlay modules go into the initramfs.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
kernel=$1
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
mkdir -p "$t/r/bin" "$t/r/sbin" "$t/r/proc" "$t/r/sys" "$t/r/dev" "$t/r/run" "$t/r/media"
cp "$(command -v busybox)" "$t/r/bin/busybox"
for c in sh cat ls poweroff mount echo grep kill dd; do ln -s busybox "$t/r/bin/$c"; done
cat > "$t/r/sbin/init" <<'INIT'
#!/bin/sh
mount -t proc proc /proc
mount -t sysfs sysfs /sys
pid=$(cat /run/encoreos/splash.pid 2>/dev/null)
alive=no; [ -n "$pid" ] && kill -0 "$pid" 2>/dev/null && alive=yes
echo "HANDOFF overlay=$(grep -c ' / overlay' /proc/mounts) splash=$alive media=$(ls /media/encoreos-boot/encoreos)" > /dev/ttyS0
# the ext4 volume label (superblock at 1024, s_volume_name at +120)
n=0
for d in /dev/sd[a-z][0-9] /dev/vd[a-z][0-9]; do
    [ -b "$d" ] || continue
    [ "$(dd if="$d" bs=1 skip=1144 count=13 2>/dev/null)" = ENCOREOS-DATA ] && n=$((n + 1))
done
echo "HANDOFF data=$n" > /dev/ttyS0
poweroff -f
INIT
chmod +x "$t/r/sbin/init"
mksquashfs "$t/r" "$t/rootfs.squashfs" -noappend -quiet -comp xz >/dev/null
# the distribution kernel builds CD, USB-storage, ATA and overlay support
# as modules (the EncoreOS kernel has them built in): take them with their
# dependencies, in load order, from modprobe
mods=""
for name in isofs vfat nls_cp437 nls_iso8859_1 overlay ata_piix ahci sd_mod xhci_pci usb_storage virtio_blk; do
    modprobe -S "${KVER:-$(uname -r)}" --show-depends "$name" 2>/dev/null | sed -n 's/^insmod \([^ ]*\).*/\1/p'
done | awk '!seen[$0]++' > "$t/modlist"
while read -r f; do
    b=$(basename "$f"); b=${b%.zst}; b=${b%.xz}
    case "$f" in
        *.zst) zstd -dq "$f" -o "$t/$b" ;;
        *.xz) xz -dc "$f" > "$t/$b" ;;
        *) cp "$f" "$t/$b" ;;
    esac
    mods="$mods $t/$b"
done < "$t/modlist"
echo "modules for the test kernel:$(for m in $mods; do printf ' %s' "$(basename "$m")"; done)"
export INITRD_MODULES="$mods" ROOTFS="$t/rootfs.squashfs"
"$here/build-proto.sh" "$t/media.iso" "$kernel" >/dev/null
fail=0
WANT="HANDOFF overlay=1 splash=yes media=rootfs.squashfs" "$here/test-proto.sh" "$t/media.iso" || fail=1
# NO_DISK=1 skips the internal disk (it needs to mount vfat to build)
if [ -z "${NO_DISK:-}" ]; then
    "$here/install-disk-proto.sh" "$t/disk.img" 700 "$kernel" >/dev/null
    WANT="HANDOFF data=1" "$here/test-proto.sh" --disk "$t/disk.img" || fail=1
fi
exit $fail
