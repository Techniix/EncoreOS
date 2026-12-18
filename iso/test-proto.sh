#!/bin/sh
# Boot the prototype ISO four ways under QEMU: CD and USB stick, each with
# legacy BIOS (SeaBIOS) and UEFI (OVMF). Each run must print the init's
# line naming the firmware mode. Needs qemu-system-x86 and ovmf.
#   iso/test-proto.sh ISO
set -eu
iso=$1
ovmf=${OVMF:-/usr/share/OVMF/OVMF_CODE_4M.fd}
fail=0
for media in cd usb; do
    for mode in bios uefi; do
        fw=""
        [ "$mode" = uefi ] && fw="-drive if=pflash,format=raw,readonly=on,file=$ovmf"
        if [ "$media" = cd ]; then
            dev="-cdrom $iso"
        else
            dev="-drive file=$iso,format=raw,if=none,id=usb,snapshot=on -device qemu-xhci -device usb-storage,drive=usb,bootindex=0"
        fi
        want="legacy BIOS"; [ "$mode" = uefi ] && want=UEFI
        # shellcheck disable=SC2086
        out=$(timeout 300 qemu-system-x86_64 -m 512 $fw $dev -nographic -no-reboot 2>&1 | tr -d '\r' || true)
        if echo "$out" | grep -q "started by $want"; then
            echo "ok   $media $mode"
        else
            echo "FAIL $media $mode"; fail=1
        fi
    done
done
exit $fail
