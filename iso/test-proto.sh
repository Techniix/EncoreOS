#!/bin/sh
# Boot the prototype ISO four ways under QEMU: CD and USB stick, each with
# legacy BIOS (SeaBIOS) and UEFI (OVMF). Each run must print the init's
# line naming the firmware mode (or WANT=TEXT). Needs qemu-system-x86 and ovmf.
#   iso/test-proto.sh ISO           CD and USB stick, BIOS and UEFI
#   iso/test-proto.sh --disk IMG    internal disk, BIOS and UEFI
set -eu
medias="cd usb"
if [ "$1" = --disk ]; then medias=disk; shift; fi
iso=$1
ovmf=${OVMF:-/usr/share/OVMF/OVMF_CODE_4M.fd}
fail=0
for media in $medias; do
    for mode in bios uefi; do
        fw=""
        [ "$mode" = uefi ] && fw="-drive if=pflash,format=raw,readonly=on,file=$ovmf"
        if [ "$media" = cd ]; then
            dev="-cdrom $iso"
        elif [ "$media" = disk ]; then
            dev="-drive file=$iso,format=raw,snapshot=on"
        else
            dev="-drive file=$iso,format=raw,if=none,id=usb,snapshot=on -device qemu-xhci -device usb-storage,drive=usb,bootindex=0"
        fi
        want="started by legacy BIOS"; [ "$mode" = uefi ] && want="started by UEFI"
        # WANT=TEXT: look for this line instead (test-handoff.sh)
        [ -n "${WANT:-}" ] && want=$WANT
        # shellcheck disable=SC2086
        # QEMU_EXTRA: more devices (test-handoff.sh adds HD Audio for the chime)
        out=$(timeout 300 qemu-system-x86_64 -m 512 $fw $dev ${QEMU_EXTRA:-} -nographic -no-reboot 2>&1 | tr -d '\r' || true)
        if echo "$out" | grep -q "$want"; then
            echo "ok   $media $mode"
        else
            echo "FAIL $media $mode"; fail=1
            echo "$out" | tail -n 15 | sed 's/^/    /'
        fi
    done
done
exit $fail
