#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Soak test for the classicvirtio block driver with two virtio-blk disks
# (PROJECT.md: "Mac OS 9 can freeze with two or more virtio-blk disks").
#
# Each run boots Mac OS 9 on the paravirt machine with the system on the
# first disk and a work volume on the second, starts EncoreOS Media
# Creator from Startup Items, has it read the disc image on the second
# disk and write an install image to the same volume, then compares the
# output with a reference made earlier. A run that stops moving bytes on
# the second disk for 45 s counts as a stall: the script records the
# guest's NIP and a screenshot. A run whose copy never began (under
# 1 MB read: the fixed clicks went astray) is reported but not counted.
#
# Nothing here ships Apple files: every input is the user's own.
#
#   RUNS=10 ./soak-two-disks.sh
#
# Inputs (environment):
#   QEMU     macrt's qemu-system-ppc
#   ROM      Mac OS ROM file from the user's disc
#   DRIVERS  folder with ndrvloader and qemu_vga.ndrv
#   SYSDISK  HFS image with an installed Mac OS 9 (copied per run)
#   WORKVOL  HFS(+) volume holding the disc image Media Creator reads
#   MEDIACREATOR  EncoreOSMediaCreator.bin (MacBinary)
#   REFERENCE     install image from an earlier good run
#   OUT      folder for logs and stall screenshots (default ./soak-out)
#   QEMU_EXTRA  more QEMU options, e.g. tracing:
#            "-trace virtio_queue_notify -trace virtio_notify -D trace-%d.log"
#            (%d becomes the run number)
#
# Media Creator's window is driven with fixed clicks for its 2026-12-18
# layout at 1024x768; update CLICKS when the app's layout changes.
set -u
here=$(cd "$(dirname "$0")" && pwd)
: "${QEMU:?}" "${ROM:?}" "${DRIVERS:?}" "${SYSDISK:?}" "${WORKVOL:?}"
: "${MEDIACREATOR:?}" "${REFERENCE:?}"
RUNS=${RUNS:-10}
OUT=${OUT:-./soak-out}
mkdir -p "$OUT"
export HOME=$(mktemp -d)          # hfsutils keeps state in ~/.hcwd
export VMCTL_QMP=$OUT/qmp.sock
V="python3 $here/vmctl.py"
OUTNAME="EncoreOS Install.iso"

CLICKS="722,563 305,563 630,208 400,177 630,283 400,251 630,283 722,563 722,563 630,305 722,563 key:ret 420,213 630,283"
WAITS="1.5 2 1.5 0.8 1.5 0.8 3 1.5 2 2 3 2 0.8 0"

pass=0; fail=0; skip=0
for i in $(seq 1 "$RUNS"); do
    sys=$OUT/sys.hfs
    hmount "$WORKVOL" >/dev/null && hdel ":$OUTNAME" 2>/dev/null; humount >/dev/null 2>&1
    cp "$SYSDISK" "$sys"
    hmount "$sys" >/dev/null && hcopy -m "$MEDIACREATOR" ":System Folder:Startup Items:"; humount
    rm -f "$VMCTL_QMP"
    "$QEMU" -M "paravirt,usb-input=off,macos-rom=$ROM,ndrvloader=$DRIVERS/ndrvloader,display-ndrv=$DRIVERS/qemu_vga.ndrv" \
        -cpu g4 -m 512 -g 1024x768x32 \
        -device virtio-tablet-pci -device virtio-keyboard-pci \
        -drive "file=$sys,format=raw,if=none,id=hd0" -device virtio-blk-pci,drive=hd0 \
        -drive "file=$WORKVOL,format=raw,if=none,id=hd1" -device virtio-blk-pci,drive=hd1 \
        -display none -qmp "unix:$VMCTL_QMP,server,nowait" ${QEMU_EXTRA:+${QEMU_EXTRA//%d/$i}} >"$OUT/qemu-$i.log" 2>&1 &
    sleep 115
    set -- $WAITS
    for c in $CLICKS; do
        case $c in key:*) $V key "${c#key:}" ;; *) $V click "${c%,*}" "${c#*,}" ;; esac
        sleep "${1:-1}"; shift || true
    done
    last=""; same=0
    for _ in $(seq 1 40); do
        sleep 15
        s=$($V hmp info blockstats | grep -o "hd1: rd_bytes=[0-9]* wr_bytes=[0-9]*")
        if [ "$s" = "$last" ]; then same=$((same+1)); else same=0; fi
        last=$s; [ $same -ge 3 ] && break
    done
    nip=$($V hmp info registers | grep -o "NIP [0-9a-f]*" | head -1)
    $V shot "$OUT/end-$i.png"
    $V quit; sleep 2
    got=$OUT/out.iso; rm -f "$got"
    hmount "$WORKVOL" >/dev/null && hcopy -r ":$OUTNAME" "$got" 2>/dev/null; humount >/dev/null 2>&1
    rd=$(echo "$last" | sed -n 's/.*rd_bytes=\([0-9]*\).*/\1/p')
    if cmp -s "$got" "$REFERENCE"; then
        pass=$((pass+1)); echo "run $i: identical ($last)"
    elif [ "${rd:-0}" -lt 1048576 ]; then
        # under 1 MB read from the second disk: the copy never began.
        # Seen once (2026-12-21) with Mac OS still running normally and
        # Media Creator on its disc page: a scripted click landed before
        # the Open dialog was up. Not a driver stall; not counted.
        skip=$((skip+1)); echo "run $i: copy never started ($last, see end-$i.png); not counted"
    else
        fail=$((fail+1)); echo "run $i: DIFFERENT OR MISSING ($last, $nip, see end-$i.png)"
    fi
    rm -f "$got" "$sys"
done
echo "passed $pass of $((RUNS-skip)) ($skip runs did not start)"
rm -rf "$HOME"
[ $fail -eq 0 ]
