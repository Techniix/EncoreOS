#!/bin/sh
# Checks GRUB's choice of system on BIOS PCs (iso/grub.cfg, "Which system
# a BIOS PC starts"): a small disk with GRUB, the environment block on
# its FAT partition and a stand-in bootmgr on an NTFS partition, started
# twice under SeaBIOS. The real block is used, with the Windows start
# replaced by a marker. Also that Intel's IOMMU is tried once. Needs qemu-system-x86_64, grub-mkimage (i386-pc),
# sfdisk, mkfs.vfat, mkntfs, ntfscp and mtools.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
cd "$t"
truncate -s 64M disk.img
printf 'label: dos\nstart=2048, size=40960, type=c, bootable\nstart=43008, type=7\n' | sfdisk -q disk.img
mkfs.vfat -F 16 --offset 2048 disk.img 20480 >/dev/null 2>&1
dd if=/dev/zero of=ntfs.img bs=512 count=$((131072 - 43008)) status=none
mkntfs -q -F -f ntfs.img >/dev/null 2>&1
echo bootmgr > bm
ntfscp -q ntfs.img bm bootmgr
dd if=ntfs.img of=disk.img bs=512 seek=43008 conv=notrunc status=none
python3 - "$here/grub.cfg" <<'PY'
import sys
s = open(sys.argv[1]).read()
blk = s[s.index('# Which system a BIOS PC starts'):s.index('# A normal start boots straight away')]
io = s[s.index("# Intel's IOMMU, which"):s.index('function encoreos_start {')]
blk = blk.replace('        ntldr /bootmgr\n        boot\n', '        echo "TEST: Windows starts"\n        halt\n')
open('grub.cfg', 'w').write('serial --unit=0 --speed=115200\nterminal_input serial\nterminal_output serial\n'
                            'set timeout_style=hidden\n' + io + 'echo "IOMMU: [$encoreos_iommu_arg]"\n' + blk + 'echo "TEST: EncoreOS starts"\nhalt\n')
h = '# GRUB Environment Block\nencoreos_default=windows\nencoreos_once=encoreos\nencoreos_iommu=try\n'
open('grubenv', 'w').write(h + '#' * (1024 - len(h)))
PY
mmd -i disk.img@@1M ::/boot ::/boot/grub
mcopy -i disk.img@@1M grub.cfg grubenv ::/boot/grub/
grub-mkimage -O i386-pc -o core.img -p '(hd0,msdos1)/boot/grub' biosdisk part_msdos fat ntfs \
    normal search search_fs_file loadenv echo test halt serial terminal ntldr
dd if=/usr/lib/grub/i386-pc/boot.img of=disk.img bs=446 count=1 conv=notrunc status=none
dd if=core.img of=disk.img bs=512 seek=1 conv=notrunc status=none
run() { timeout 60 qemu-system-x86_64 -drive file=disk.img,format=raw -display none -serial stdio \
            -no-reboot -m 128 2>/dev/null > out.txt || true
    grep -ao 'IOMMU: \[[a-z_=]*\]' out.txt | head -n 1 >> iommu.txt
    grep -ao 'TEST: [A-Za-z]* starts' out.txt | head -n 1; }
first=$(run); second=$(run)
env=$(mcopy -i disk.img@@1M ::/boot/grub/grubenv - | tr -d '#')
[ "$first" = "TEST: EncoreOS starts" ] || { echo "once: $first"; exit 1; }
[ "$second" = "TEST: Windows starts" ] || { echo "default: $second"; exit 1; }
printf '%s\n' "$env" | grep -qx 'encoreos_once=' || { echo "once not cleared: $env"; exit 1; }
[ "$(tr '\n' ' ' < iommu.txt)" = "IOMMU: [intel_iommu=on] IOMMU: [] " ] || { echo "iommu: $(cat iommu.txt)"; exit 1; }
printf '%s\n' "$env" | grep -qx 'encoreos_iommu=tried' || { echo "iommu not marked: $env"; exit 1; }
echo "GRUB BIOS system choice test passed"
