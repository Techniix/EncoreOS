#!/bin/sh
# Test the startup chime (iso/chime): boot the prototype from CD with an
# emulated HD Audio card whose output QEMU records to a WAV file, and
# check that the initramfs played the chime into it.
#   iso/test-chime.sh KERNEL      (KVER, MODROOT: where its modules are)
# A distribution kernel builds HD Audio as modules; they go into the
# initramfs with their dependencies. If the kernel has none (no
# linux-modules-extra), the test says so and passes.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
kernel=$1
kver=${KVER:-$(uname -r)}
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
mods=""
for name in snd_hda_intel snd_hda_codec_generic; do
    modprobe ${MODROOT:+-d "$MODROOT"} -S "$kver" --show-depends "$name" 2>/dev/null \
        | sed -n 's/^insmod \([^ ]*\).*/\1/p'
done | awk '!seen[$0]++' > "$t/modlist"
if ! grep -q snd-hda-intel "$t/modlist" && ! modprobe -S "$kver" --show-depends snd_hda_intel 2>/dev/null | grep -q builtin; then
    echo "skip chime: this kernel has no HD Audio driver available"
    exit 0
fi
while read -r f; do
    b=$(basename "$f"); b=${b%.zst}; b=${b%.xz}
    case "$f" in
        *.zst) zstd -dq "$f" -o "$t/$b" ;;
        *.xz) xz -dc "$f" > "$t/$b" ;;
        *) cp "$f" "$t/$b" ;;
    esac
    mods="$mods $t/$b"
done < "$t/modlist"
INITRD_MODULES="$mods" "$here/build-proto.sh" "$t/c.iso" "$kernel" >/dev/null 2>&1
out=$(timeout 300 qemu-system-x86_64 -m 512 -cdrom "$t/c.iso" -nographic -no-reboot \
    -audiodev wav,id=snd,path="$t/out.wav" -device intel-hda -device hda-output,audiodev=snd 2>&1 \
    | tr -d '\r' || true)
if python3 - "$t/out.wav" <<'PY'
import struct, sys
d = open(sys.argv[1], 'rb').read()[44:]
s = struct.unpack('<%dh' % (len(d) // 2), d[:len(d) // 2 * 2])
loud = sum(1 for x in s if abs(x) > 1000)
print(f"recorded {len(s) / 2 / 44100:.1f} s, peak {max(map(abs, s), default=0)}, {loud} loud samples")
sys.exit(0 if loud > 20000 else 1)
PY
then echo "ok   chime played"
else
    echo "FAIL no chime recorded"
    echo "$out" | grep -a -i "chime\|insmod" | sed 's/^/    /'
    exit 1
fi
