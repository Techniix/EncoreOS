#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The Media Creator end to end, without a window and without anything of
# Apple's (docs/clean-room.md):
#   - a stand-in Mac OS 9.2.2 install disc made with mkhfs (a System file
#     whose resource fork holds our own 'vers' 9.2.2, a "Mac OS ROM" file
#     starting with <CHRP-BOOT>, in a blessed System Folder);
#   - a stand-in CD drive (MC_SYSFS: sysfs with block/sr0; MC_DEV: the disc
#     image in place of /dev/sr0);
#   - the program picks the CD by itself, makes an ISO image and verifies
#     it (--make); the result equals mkmedia's from the same disc file;
#   - the same disc as a BIN/CUE rip gives the same image;
#   - an empty drive, a disc that is not Mac OS and a compressed .dmg are
#     refused with their messages;
#   - the disc pane and the Choose dialog (long names, 300 files, menus)
#     are drawn to files for a look.
#
#   tests/cd_test.sh BUILD_DIR [SHOTS_DIR]
set -eu
B=$(cd "$1" && pwd)
SHOTS=${2:-}
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail=0
ok() { echo "ok   $*"; }
bad() { echo "FAIL $*"; fail=1; }

cc -O2 -o "$T/mkhfs" "$ROOT/os/session-tools/mkhfs.c"

python3 - "$T" <<'PY'
import struct, sys
t = sys.argv[1]
def fork(res):
    data = b''; refs = []
    for typ, rid, body in res:
        refs.append((typ, rid, len(data))); data += struct.pack('>I', len(body)) + body
    tl = struct.pack('>h', len(res) - 1); rl = b''
    for k, (typ, rid, off) in enumerate(refs):
        tl += typ + struct.pack('>hH', 0, 2 + 8 * len(res) + 12 * k)
        rl += struct.pack('>hhI4x', rid, -1, off)
    mlen = 28 + len(tl) + len(rl)
    h = struct.pack('>IIII', 256, 256 + len(data), len(data), mlen)
    return h + bytes(240) + data + h + bytes(8) + struct.pack('>HH', 28, mlen) + tl + rl
def macbinary(path, name, tc, data, rsrc):
    h = bytearray(128); h[1] = len(name); h[2:2 + len(name)] = name; h[65:73] = tc
    struct.pack_into('>II', h, 83, len(data), len(rsrc))
    pad = lambda b: b + bytes(-len(b) % 128)
    open(path, 'wb').write(bytes(h) + pad(data) + pad(rsrc))
vers = bytes([9, 0x22, 0x80, 0, 0, 0, 5]) + b'9.2.2' + bytes([5]) + b'9.2.2'
macbinary(t + '/sys.mb', b'System', b'zsysMACS', b'', fork([(b'vers', 1, vers)]))
macbinary(t + '/rom.mb', b'Mac OS ROM', b'tbxichrp', b'<CHRP-BOOT>\n' + bytes(5000), b'')
PY
"$T/mkhfs" -l "Test Install CD" -a "System Folder:System=$T/sys.mb" \
    -a "System Folder:Mac OS ROM=$T/rom.mb" "$T/disc.img" 64
python3 - "$T/disc.img" <<'PY'
import struct, sys
f = open(sys.argv[1], 'r+b'); f.seek(1024 + 92); f.write(struct.pack('>I', 16))   # bless the System Folder
PY

# a base: MBR entry 4 from 1 MiB, room for the disc
python3 -c "import struct;b=bytearray(80<<20);b[446+48+4]=0x83;struct.pack_into('<II',b,446+48+8,2048,(78<<20)//512);b[510:512]=b'\x55\xaa';open('$T/base.img','wb').write(b)"

mkdir -p "$T/sys/block/sr0/device" "$T/dev" "$T/home/Downloads"
echo "TEST" > "$T/sys/block/sr0/device/vendor"
echo "CD-ROM DRIVE" > "$T/sys/block/sr0/device/model"
echo $(( $(stat -c %s "$T/disc.img") / 512 )) > "$T/sys/block/sr0/size"
cp "$T/disc.img" "$T/dev/sr0"
export MC_SYSFS="$T/sys" MC_DEV="$T/dev" HOME="$T/home" ENCOREOS_BASE="$T/base.img" SDL_VIDEODRIVER=dummy
MC="$B/encoreos-media-creator"

if "$MC" --make "$T/cd.iso" > "$T/log" 2>&1 && grep -q "source: Test Install CD ($T/dev/sr0), Mac OS 9.2.2" "$T/log"; then
    ok "the CD in the drive is chosen by itself and the media made and verified"
else bad "making media from the CD drive"; cat "$T/log"; fi
"$B/mkmedia" "$T/base.img" "$T/disc.img" "$T/ref.iso" > /dev/null
if cmp -s "$T/cd.iso" "$T/ref.iso"; then ok "media from the CD drive equal media from the disc image file"
else bad "CD and file media differ"; fi

# the same disc as a BIN/CUE rip (raw 2352-byte Mode 1 sectors)
python3 - "$T/disc.img" "$T/home/Downloads/rip.bin" <<'PY'
import sys
src = open(sys.argv[1], 'rb'); out = open(sys.argv[2], 'wb')
sync = bytes([0] + [0xff] * 10 + [0]); n = 0
while True:
    d = src.read(2048)
    if not d: break
    out.write(sync + bytes([0, 2, n & 255, 1]) + d.ljust(2048, b'\0') + bytes(288)); n += 1
PY
printf 'FILE "rip.bin" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n' > "$T/home/Downloads/rip.cue"
if MC_SYSFS="$T/nosys" "$MC" --make "$T/bin.iso" "$T/home/Downloads/rip.cue" > "$T/log" 2>&1 &&
   cmp -s "$T/bin.iso" "$T/ref.iso"; then
    ok "a BIN/CUE rip of the disc (chosen by its .cue) gives the same media"
else bad "BIN/CUE"; cat "$T/log"; fi

# refusals
echo 0 > "$T/sys/block/sr0/size"
if ! "$MC" --make "$T/x.iso" > "$T/log" 2>&1 && grep -q "Put your Mac OS 9 install CD in this drive" "$T/log" && [ ! -e "$T/x.iso" ]; then
    ok "an empty drive: asks for the CD, makes nothing"
else bad "empty drive"; cat "$T/log"; fi
head -c 4194304 /dev/zero > "$T/dev/sr0"
echo 8192 > "$T/sys/block/sr0/size"
if ! "$MC" --make "$T/x.iso" > "$T/log" 2>&1 && grep -q "This is not a Mac OS disc" "$T/log"; then
    ok "a CD that is not Mac OS is refused"
else bad "non-Mac CD"; cat "$T/log"; fi
python3 -c "f=open('$T/home/Downloads/os9.dmg','wb');f.write(bytes(100000)+b'koly'+bytes(508))"
if ! MC_SYSFS="$T/nosys" "$MC" --make "$T/x.iso" "$T/home/Downloads/os9.dmg" > "$T/log" 2>&1 &&
   grep -q "compressed disk image" "$T/log"; then
    ok "a compressed .dmg is named as such"
else bad ".dmg"; cat "$T/log"; fi

if [ -n "$SHOTS" ]; then
    mkdir -p "$SHOTS"
    cp "$T/disc.img" "$T/dev/sr0"
    echo $(( $(stat -c %s "$T/disc.img") / 512 )) > "$T/sys/block/sr0/size"
    i=0
    while [ $i -lt 300 ]; do i=$((i + 1)); : > "$T/home/Downloads/file $i.txt"; done
    truncate -s 650M "$T/home/Downloads/Mac OS 9.2.2 Universal Install CD for Power Macintosh G4 Quicksilver and Mirrored Drive Doors (2002).iso"
    "$MC" --shot "$SHOTS/cd-pane.bmp" 1
    "$MC" --shot "$SHOTS/choose.bmp" 1 "" --choose
    MC_SHOT_KEYS=Awdddd "$MC" --shot "$SHOTS/choose-all-files.bmp" 1 "" --choose
    MC_SHOT_KEYS=lu "$MC" --shot "$SHOTS/choose-location-menu.bmp" 1 "" --choose
    MC_SHOT_KEYS=s "$MC" --shot "$SHOTS/choose-shortcuts-menu.bmp" 1 "" --choose
    "$MC" --shot "$SHOTS/dest-small-stick.bmp" 2 "" --usb 1
    "$MC" --shot "$SHOTS/replace-alert.bmp" 3 "" --replace
    ok "screenshots in $SHOTS"
fi
exit $fail
