#!/bin/sh
# Test the initramfs hand-off to the EncoreOS system (iso/init): a tiny
# test root (busybox) as rootfs.squashfs, on install media (CD and USB,
# BIOS and UEFI) and on the internal-disk layout (BIOS and UEFI, with
# the ENCOREOS-DATA partition). The test root's init reports that it
# runs on the overlay, what the initramfs handed over, and the data
# partition, then powers off.
#   sudo iso/test-handoff.sh KERNEL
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
for c in sh cat ls poweroff mount echo grep kill blkid; do ln -s busybox "$t/r/bin/$c"; done
cat > "$t/r/sbin/init" <<'INIT'
#!/bin/sh
mount -t proc proc /proc
mount -t sysfs sysfs /sys
pid=$(cat /run/encoreos/splash.pid 2>/dev/null)
alive=no; [ -n "$pid" ] && kill -0 "$pid" 2>/dev/null && alive=yes
echo "HANDOFF overlay=$(grep -c ' / overlay' /proc/mounts) splash=$alive media=$(ls /media/encoreos-boot/encoreos)" > /dev/ttyS0
echo "HANDOFF data=$(blkid | grep -c 'LABEL="ENCOREOS-DATA"')" > /dev/ttyS0
poweroff -f
INIT
chmod +x "$t/r/sbin/init"
mksquashfs "$t/r" "$t/rootfs.squashfs" -noappend -quiet -comp xz >/dev/null
mods=""
for m in fs/isofs/isofs fs/overlayfs/overlay; do
    f=$(ls "/lib/modules/$(uname -r)/kernel/$m.ko"* 2>/dev/null | head -n 1) || true
    [ -n "$f" ] || continue
    case "$f" in
        *.zst) zstd -dq "$f" -o "$t/$(basename "$m").ko" ;;
        *.xz) xz -dc "$f" > "$t/$(basename "$m").ko" ;;
        *) cp "$f" "$t/" ;;
    esac
    mods="$mods $t/$(basename "$m").ko"
done
export INITRD_MODULES="$mods" ROOTFS="$t/rootfs.squashfs"
"$here/build-proto.sh" "$t/media.iso" "$kernel" >/dev/null
"$here/install-disk-proto.sh" "$t/disk.img" 700 "$kernel" >/dev/null
fail=0
WANT="HANDOFF overlay=1 splash=yes media=rootfs.squashfs" "$here/test-proto.sh" "$t/media.iso" || fail=1
WANT="HANDOFF data=1" "$here/test-proto.sh" --disk "$t/disk.img" || fail=1
exit $fail
