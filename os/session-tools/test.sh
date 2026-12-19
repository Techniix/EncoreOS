#!/bin/sh
# Tests for the session tools (needs gcc, python3, hfsutils):
# - mkhfs makes the same volume as hfsutils' hformat at several sizes
#   (byte for byte apart from the creation dates), and the volume reads
#   back with hfsutils;
# - mkhfs -a puts MacBinary files in folders; hfsutils lists them with
#   their type and creator and copies both forks back out unchanged (one
#   catalog leaf and many leaves under an index node);
# - Apple's own checker (fsck_hfs from hfsprogs, when installed) finds
#   every volume mkhfs makes clean: Disk First Aid would otherwise report
#   damage Mac OS cannot repair;
# - qmpwatch builds; macdisc builds and finds no Mac OS on a blank volume.
#   os/session-tools/test.sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
cc=${CC:-gcc}
$cc -O2 -std=gnu17 -Wall -Wextra -Werror -o "$t/mkhfs" "$here/mkhfs.c"
$cc -O2 -std=gnu17 -Wall -Wextra -Werror -o "$t/qmpwatch" "$here/qmpwatch.c"
$cc -O2 -std=gnu17 -Wall -Wextra -o "$t/macdisc" "$repo/iso/macdisc/macdisc.c" "$repo/os/mediacreator/core/disc.c"
$cc -O2 -std=gnu17 -Wall -Wextra -Werror -I"$repo/guest/firmware" -o "$t/alert" "$here/alert.c" \
    "$repo/iso/drmfb/drmfb.c" "$repo/guest/firmware/font_sys.c"
fail=0
# the alert draws (into memory) a box on the start-up grey
DRMFB_SHOT="$t/alert.ppm" "$t/alert" -b "Shut Down" "Insert your Mac OS disc." "Some explanation."
if python3 - "$t/alert.ppm" <<'PY'
import sys
d = open(sys.argv[1], 'rb').read()
hdr = b"P6\n1024 768\n255\n"
px = lambda x, y: d[len(hdr) + 3 * (y * 1024 + x):][:3]
sys.exit(0 if d.startswith(hdr) and px(5, 5) == b"\x88\x88\x88" and px(512, 240) == b"\xdd\xdd\xdd" else 1)
PY
then echo "ok   alert draws the Platinum box on grey"; else echo "FAIL alert picture"; fail=1; fi
for mb in 1 3 33 300 1000 2047; do
    rm -f "$t/a.img" "$t/b.img"
    truncate -s "${mb}M" "$t/a.img"
    hformat -l "Macintosh HD" "$t/a.img" >/dev/null 2>&1
    "$t/mkhfs" "$t/b.img" "$mb"
    if python3 - "$t/a.img" "$t/b.img" <<'PY'
import struct, sys
fa, fb = open(sys.argv[1], 'rb'), open(sys.argv[2], 'rb')
size = fa.seek(0, 2)
if fb.seek(0, 2) != size: sys.exit(1)
# creation and modification dates: both MDB copies and the root folder's
# record in the catalog leaf (located through the MDB and the tree header)
fa.seek(1024); mdb = fa.read(512)
block = struct.unpack_from('>I', mdb, 20)[0]
cat = struct.unpack_from('>H', mdb, 28)[0] * 512 + struct.unpack_from('>H', mdb, 150)[0] * block
fa.seek(cat); root = struct.unpack_from('>I', fa.read(512), 16)[0]
fa.seek(cat + root * 512); leaf = fa.read(512)
rec = cat + root * 512 + 14 + 1 + leaf[14]
dates = set(range(1026, 1034)) | set(range(size - 1022, size - 1014)) | set(range(rec + 10, rec + 18))
pos = 0; fa.seek(0); fb.seek(0)
while True:
    x, y = fa.read(1 << 20), fb.read(1 << 20)
    if not x: break
    if x != y and any(x[i] != y[i] and pos + i not in dates for i in range(len(x))):
        sys.exit(1)
    pos += len(x)
PY
    then echo "ok   mkhfs $mb MB = hformat"
    else echo "FAIL mkhfs $mb MB differs from hformat"; fail=1
    fi
    HOME=$t hmount "$t/b.img" >/dev/null && HOME=$t hvol | grep -q "Macintosh HD" && HOME=$t humount \
        && echo "ok   mkhfs $mb MB mounts in hfsutils" || { echo "FAIL hfsutils cannot mount it"; fail=1; }
done
if "$t/macdisc" --installed "$t/b.img" >/dev/null; then
    echo "FAIL macdisc says a blank volume holds Mac OS"; fail=1
else
    echo "ok   macdisc: no Mac OS on a blank volume"
fi
# mkhfs -a: files in folders, read back by hfsutils
python3 - "$t" <<'PY'
import struct, sys, os
t = sys.argv[1]
def macbinary(path, name, typ, creator, data, rsrc):
    h = bytearray(128)
    h[1] = len(name); h[2:2 + len(name)] = name
    h[65:69] = typ; h[69:73] = creator
    struct.pack_into('>II', h, 83, len(data), len(rsrc))
    pad = lambda b: b + bytes(-len(b) % 128)
    open(path, 'wb').write(bytes(h) + pad(data) + pad(rsrc))
macbinary(f"{t}/one.bin", b"One", b"APPL", b"EnTs", b"data fork " * 300, b"resource fork " * 50)
macbinary(f"{t}/two.bin", b"Two", b"appe", b"EnDs", b"", b"only resources " * 4000)
PY
rm -f "$t/c.img"
set -- -a "System Folder:Extensions:Two=$t/two.bin" -a "Read Me=$t/one.bin"
for i in $(seq 1 30); do set -- "$@" -a "Many:File $i=$t/one.bin"; done
if "$t/mkhfs" "$@" "$t/c.img" 200 && hmount "$t/c.img" >/dev/null 2>&1 \
   && hls -l ":System Folder:Extensions" | grep -q "appe/EnDs" \
   && [ "$(hls ":Many" | wc -w)" -eq 60 ] \
   && hcopy -m ":Many:File 27" "$t/back.bin" && hcopy -m ":System Folder:Extensions:Two" "$t/back2.bin" \
   && python3 - "$t" <<'PY'
import struct, sys
t = sys.argv[1]
def forks(p):
    d = open(p, 'rb').read(); dl, rl = struct.unpack('>II', d[83:91]); dp = (dl + 127) & ~127
    return d[65:73], d[128:128 + dl], d[128 + dp:128 + dp + rl]
sys.exit(0 if forks(f"{t}/one.bin") == forks(f"{t}/back.bin") and forks(f"{t}/two.bin") == forks(f"{t}/back2.bin") else 1)
PY
then echo "ok   mkhfs -a: 32 files in folders read back with both forks"
else echo "FAIL mkhfs -a"; fail=1
fi
humount "$t/c.img" >/dev/null 2>&1 || true
if command -v fsck.hfs >/dev/null; then
    rm -f "$t/d.img"
    for spec in "300" "2047 -a System Folder:Extensions:Two=$t/two.bin -a Read Me=$t/one.bin"; do
        set -- $spec
        mb=$1; shift
        rm -f "$t/d.img"
        if [ $# -gt 0 ]; then
            "$t/mkhfs" -a "System Folder:Extensions:Two=$t/two.bin" -a "Read Me=$t/one.bin" "$t/d.img" "$mb"
        else
            "$t/mkhfs" "$t/d.img" "$mb"
        fi
        if fsck.hfs -n "$t/d.img" 2>&1 | grep -q "appears to be OK"; then
            echo "ok   fsck_hfs: mkhfs $mb MB${1:+ with files} is clean"
        else
            echo "FAIL fsck_hfs: mkhfs $mb MB${1:+ with files}"; fsck.hfs -n -d "$t/d.img" 2>&1 | sed -n 5,14p; fail=1
        fi
    done
    # the 32-file volume (catalog leaves under an index node)
    if fsck.hfs -n "$t/c.img" 2>&1 | grep -q "appears to be OK"; then
        echo "ok   fsck_hfs: 32 files under an index node are clean"
    else
        echo "FAIL fsck_hfs: 32 files"; fail=1
    fi
fi
exit $fail
