#!/bin/sh
# Tests for the session tools (needs gcc, python3, hfsutils):
# - mkhfs makes the same volume as hfsutils' hformat at several sizes
#   (byte for byte apart from the creation dates), and the volume reads
#   back with hfsutils;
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
exit $fail
