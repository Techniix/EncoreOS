#!/bin/sh
# EncoreOS Setup end to end on loop devices (CI, as root; never real disks).
#
#   sudo tools/tests/setup-loop.sh
#
# 1. A disk like a Windows PC's: Windows' EFI partition with its boot
#    manager, Microsoft reserved, an NTFS "Windows" volume with Windows'
#    folders and a file, a recovery partition, 24 GB free.
#    Setup must offer only the free space, never erasing; after installing,
#    every Windows partition entry and the files on Windows' volumes must be
#    unchanged, and EncoreOS's partitions must hold its system.
# 2. Replace on the result: system files replaced, the EncoreOS partition's
#    files kept.
# 3. A blank disk on a BIOS PC: erase offered; the layout gets a BIOS boot
#    partition and GRUB for both firmware kinds.
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
loops=""
cleanup() {
    for m in "$work"/m*; do umount "$m" 2>/dev/null || true; done
    for l in $loops; do losetup -d "$l" 2>/dev/null || true; done
    rm -rf "$work"
}
trap cleanup EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
setup() { PYTHONPATH="$here" python3 -m encoreos.setup "$@"; }

export ENCOREOS_SETUP_TEST_LOOP=1
export ENCOREOS_BOOT_MEDIA="$work/media"
export ENCOREOS_SETUP_EFIVARS="$work/no-efivars"   # no firmware entry in CI
mkdir -p "$work/efi"
export ENCOREOS_SETUP_EFI="$work/efi"              # a UEFI PC

# the install media's files (what the stick has)
mkdir -p "$work/media/encoreos" "$work/media/boot/grub"
head -c 80M /dev/urandom > "$work/media/encoreos/rootfs.squashfs"
cp /boot/vmlinuz-"$(uname -r)" "$work/media/boot/vmlinuz" 2>/dev/null || echo kernel > "$work/media/boot/vmlinuz"
echo initrd > "$work/media/boot/initrd.gz"
cp "$here/../iso/grub.cfg" "$work/media/boot/grub/grub.cfg"
python3 "$here/../iso/theme/make-theme.py" "$work/media/boot/grub/theme" >/dev/null

# --- 1. Windows PC ---------------------------------------------------------
img=$work/win.img
truncate -s 80G "$img"
sgdisk -o -n1:2048:+100M -t1:EF00 -c1:"EFI system partition" \
          -n2:0:+16M -t2:0C01 -c2:"Microsoft reserved partition" \
          -n3:0:+54G -t3:0700 -c3:"Basic data partition" \
          -n4:0:+700M -t4:2700 -c4:"" "$img" >/dev/null
L=$(losetup -f --show "$img"); loops="$loops $L"
partx -a "$L" 2>/dev/null || true
for i in 1 2 3 4; do [ -b "${L}p$i" ] || fail "no ${L}p$i"; done
mkfs.vfat -F 32 "${L}p1" >/dev/null
mkntfs -Q -L Windows "${L}p3" >/dev/null
mkntfs -Q -L Recovery "${L}p4" >/dev/null
mkdir -p "$work/m1"
mount "${L}p1" "$work/m1"; mkdir -p "$work/m1/EFI/Microsoft/Boot"; echo bootmgr > "$work/m1/EFI/Microsoft/Boot/bootmgfw.efi"; umount "$work/m1"
mount -t ntfs3 "${L}p3" "$work/m1" 2>/dev/null || mount "${L}p3" "$work/m1"
mkdir -p "$work/m1/Windows/System32" "$work/m1/Users/Dalton"; echo "my file" > "$work/m1/Users/Dalton/notes.txt"
umount "$work/m1"
sum_before=$(for i in 1 2 3 4; do sha256sum < "${L}p$i"; done)
sfdisk -d "$L" | grep "^$L" > "$work/before"

lines=$(setup probe --lines | awk -v d="$L" '$1 == "disk" { on = ($2 == d) } on')
echo "$lines"
echo "$lines" | grep -q "^option	free" || fail "free space not offered"
echo "$lines" | grep -q "^option	erase" && fail "a Windows disk was offered for erasing"
echo "$lines" | grep -q "Windows is kept" || fail "Windows not named"

setup plan "$L" free --mac-gb 8 --out "$work/plan.json"
setup apply "$work/plan.json" | tail -3 | tee "$work/apply.out"
grep -q "^done ${L}p6" "$work/apply.out" || fail "apply did not finish"

sfdisk -d "$L" | grep "^$L" > "$work/after"
head -n 4 "$work/after" | diff "$work/before" - || fail "Windows' partition entries changed"
sum_after=$(for i in 1 2 3 4; do sha256sum < "${L}p$i"; done)
[ "$sum_before" = "$sum_after" ] || fail "a Windows partition's contents changed"
grep -q "^${L}p5 .*type=C12A7328" "$work/after" || fail "no EncoreOS boot partition"
grep -q "^${L}p6 .*type=0FC63DAF" "$work/after" || fail "no EncoreOS partition"

mount "${L}p5" "$work/m1"
cmp "$work/media/encoreos/rootfs.squashfs" "$work/m1/encoreos/rootfs.squashfs" || fail "system image differs"
[ -f "$work/m1/encoreos/installed" ] || fail "no installed marker"
[ "$(cat "$work/m1/encoreos/data-partuuid")" = "$(blkid -s PART_ENTRY_UUID -o value -p "${L}p6")" ] || fail "data PARTUUID not recorded"
[ -f "$work/m1/EFI/BOOT/BOOTX64.EFI" ] || fail "no UEFI boot loader"
[ -f "$work/m1/boot/grub/grub.cfg" ] && [ -d "$work/m1/boot/grub/theme" ] || fail "no GRUB config/theme"
[ -d "$work/m1/EFI/Microsoft" ] && fail "Windows' boot files were put on EncoreOS's partition"
umount "$work/m1"
mount -o ro "${L}p1" "$work/m1"
[ "$(cat "$work/m1/EFI/Microsoft/Boot/bootmgfw.efi")" = bootmgr ] || fail "Windows' boot manager changed"
[ -d "$work/m1/EFI/EncoreOS" ] && fail "EncoreOS wrote to Windows' EFI partition"
umount "$work/m1"
mount "${L}p6" "$work/m1"
grep -qx "mac-disk-size=8192" "$work/m1/settings.conf" || fail "Mac disk size not saved"
[ -f "$work/m1/setup/partition-table.gpt" ] || fail "no copy of the original partition table"
echo "kept" > "$work/m1/keep-me"
umount "$work/m1"
echo "1: Windows PC, free space: OK"

# --- 2. Replace ----------------------------------------------------------------
lines=$(setup probe --lines | awk -v d="$L" '$1 == "disk" { on = ($2 == d) } on')
echo "$lines" | grep -q "^option	replace" || fail "replace not offered"
echo "$lines" | grep -q "^option	erase" && fail "erase offered on a disk with Windows and EncoreOS"
setup plan "$L" replace --out "$work/plan2.json" >/dev/null
setup apply "$work/plan2.json" | tail -1 | grep -q "^done" || fail "replace failed"
mount "${L}p6" "$work/m1"
[ -f "$work/m1/keep-me" ] || fail "replace lost files on the EncoreOS partition"
umount "$work/m1"
sfdisk -d "$L" | grep "^$L" | head -n 4 | diff "$work/before" - || fail "replace changed Windows' entries"
echo "2: replace: OK"

# --- 3. Blank disk, BIOS PC -----------------------------------------------------------
rmdir "$work/efi"
img2=$work/blank.img
truncate -s 40G "$img2"
L2=$(losetup -f --show "$img2"); loops="$loops $L2"
lines=$(setup probe --lines | awk -v d="$L2" '$1 == "disk" { on = ($2 == d) } on')
echo "$lines" | grep -q "^option	erase" || fail "blank disk not offered"
setup plan "$L2" erase --out "$work/plan3.json" >/dev/null
setup apply "$work/plan3.json" | tail -1 | grep -q "^done ${L2}p3" || fail "erase install failed"
sfdisk -d "$L2" | grep -q "type=21686148" || fail "no BIOS boot partition"
dd if="$L2" bs=512 count=1 2>/dev/null | grep -q GRUB || fail "no GRUB in the boot sector"
echo "3: blank disk, BIOS: OK"
echo "EncoreOS Setup loop tests passed"
