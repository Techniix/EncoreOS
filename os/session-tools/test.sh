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
# - qmpwatch builds; macdisc finds no Mac OS on a blank volume, and on a
#   stand-in installed system (HFS and HFS Plus) passes the installed
#   check, copies the ROM and builds the HFS wrapper System fork;
# - mkhfs -p writes the HFS wrapper (TN1150), -w and -r work.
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
# with -p: a message and a bar that is 40 % full, no matter what comes first
# the list: Return (what the shot mode answers) takes the first item
printf '2026-12-23 06:20   Before going back\n2026-12-23 06:12   Before EncoreOS preview-20261223\n' > "$t/items"
rc=0
DRMFB_SHOT="$t/list.ppm" "$t/alert" -l -b "Go Back" -c "Cancel" "Go back to an earlier Macintosh HD?" \
    "Everything on it goes back to how it was then. The disk as it is now is kept, too." < "$t/items" || rc=$?
if [ $rc = 10 ] && python3 - "$t/list.ppm" <<'PY'
import sys
d = open(sys.argv[1], 'rb').read(); h = d.split(b'\n', 3); w, H = map(int, h[1].split()); p = h[3]
n = sum(p[i:i + 3] == b'\xcc\xcc\xff' for i in range(0, len(p), 3))
sys.exit(0 if 300 * 15 < n < 480 * 18 else 1)
PY
then [ -z "${KEEP_SHOTS:-}" ] || cp "$t/list.ppm" "$KEEP_SHOTS"; echo "ok   alert -l lists and takes an item"; else echo "FAIL alert -l"; fail=1; fi
printf '7\nSaving a restore point of Macintosh HD...\n10\n40\n' | DRMFB_SHOT="$t/bar.ppm" "$t/alert" -p
if python3 - "$t/bar.ppm" <<'PY'
import sys
d = open(sys.argv[1], 'rb').read()[len(b"P6\n1024 768\n255\n"):]
row = [d[3 * ((222 + 68) * 1024 + x):][:3] for x in range(272, 752)]
sys.exit(0 if 160 < row.count(b"\x99\x99\xcc") < 185 and row.count(b"\xcc\xcc\xcc") > 240 else 1)
PY
then echo "ok   alert -p draws the progress bar"; else echo "FAIL progress picture"; fail=1; fi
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
    # HFS Plus (-p): blank, large and sparse, and with files in folders,
    # several catalog leaves under an index node
    rm -f "$t/p.img"
    if "$t/mkhfs" -p "$t/p.img" 65536 && fsck.hfsplus -n "$t/p.img" 2>&1 | grep -q "appears to be OK"; then
        echo "ok   fsck_hfs: mkhfs -p 64 GB is clean"
    else echo "FAIL fsck_hfs: mkhfs -p 64 GB"; fail=1; fi
    # the HFS wrapper Mac OS 9 needs to start up from HFS Plus: an HFS
    # volume whose drEmbedExtent holds the whole HFS Plus volume, 4 KB
    # aligned, locked and full so HFS-only systems leave it alone
    if python3 - "$t/p.img" <<'PY'
import struct, sys
f = open(sys.argv[1], 'rb'); size = f.seek(0, 2); f.seek(1024); m = f.read(512)
sig, atrb = struct.unpack('>H8xH', m[:12])
nblk, bsize = struct.unpack('>HI', m[18:24]); alst = struct.unpack('>H', m[28:30])[0]
esig, est, ecnt = struct.unpack('>HHH', m[0x7C:0x82])
off = alst * 512 + est * bsize
f.seek(off + 1024); h = f.read(512)
total = struct.unpack('>I', h[44:48])[0] * struct.unpack('>I', h[40:44])[0]
f.seek(size - 1024); alt = f.read(512)
ok = (sig == 0x4244 and esig == 0x482B and (atrb & 0x8100) == 0x8100 and off % 4096 == 0
      and h[:2] == b'H+' and total == ecnt * bsize and est + ecnt == nblk and alt == m)
sys.exit(0 if ok else 1)
PY
    then echo "ok   mkhfs -p: HFS wrapper holds the whole 4 KB-aligned HFS Plus volume"
    else echo "FAIL mkhfs -p wrapper"; fail=1; fi
    if command -v hmount >/dev/null && hmount "$t/p.img" >/dev/null 2>&1; then
        if hvol | grep -q '(locked)' && [ -z "$(hls)" ] \
           && hls -la | grep -q '^fi zsys/MACS .* System$' \
           && hls -la | grep -q '^fi FNDR/MACS .* Finder$'; then
            echo "ok   hfsutils sees a locked wrapper holding only its invisible System and Finder"
        else echo "FAIL hfsutils wrapper view"; fail=1; fi
        humount >/dev/null 2>&1
    fi
    rm -f "$t/p.img"
    # -G then -g: made with room to grow (the live system on a stick), with
    # files, then grown as when installing copies it onto a PC: clean, the
    # wrapper still holds the whole volume, files still there, free space
    # grown by the difference; refused without -G
    rm -f "$t/g.img"
    if "$t/mkhfs" -p -G 131072 -a "Read Me=$t/one.bin" "$t/g.img" 16384 \
       && "$t/mkhfs" -g "$t/g.img" 65536 && [ "$(stat -c %s "$t/g.img")" = $((65536 * 1048576)) ] \
       && fsck.hfsplus -n "$t/g.img" 2>&1 | grep -q "appears to be OK" \
       && python3 - "$t/g.img" <<'PY'
import struct, sys
f = open(sys.argv[1], 'rb'); size = f.seek(0, 2); f.seek(1024); m = f.read(512)
nblk, bsize = struct.unpack('>HI', m[18:24]); alst = struct.unpack('>H', m[28:30])[0]
esig, est, ecnt = struct.unpack('>HHH', m[0x7C:0x82])
off = alst * 512 + est * bsize
f.seek(off + 1024); h = f.read(512)
blk, total, free = struct.unpack('>III', h[40:52])
f.seek(size - 1024); alt = f.read(512)
f.seek(off + total * blk - 1024); valt = f.read(512)
ok = (esig == 0x482B and est + ecnt == nblk and total * blk == ecnt * bsize and alt == m and valt == h
      and free > total - 4096 * 4 and size > 60 << 30)
sys.exit(0 if ok else 1)
PY
    then echo "ok   mkhfs -g: a -G volume with files grows from 16 to 64 GB, clean"
    else echo "FAIL mkhfs -g"; fsck.hfsplus -n -d "$t/g.img" 2>&1 | tail -5; fail=1; fi
    rm -f "$t/g.img"
    if "$t/mkhfs" -p "$t/g.img" 2048 && ! "$t/mkhfs" -g "$t/g.img" 65536 2>/dev/null; then
        echo "ok   mkhfs -g refuses a volume made without room to grow"
    else echo "FAIL mkhfs -g without -G"; fail=1; fi
    rm -f "$t/g.img"
    # -w: the wrapper System file's resource fork as given (the session
    # passes one built from the user's disc; here a fork of our own, 20 KB
    # so it takes more than one wrapper block on a small volume)
    python3 - "$t/w.rsrc" <<'PY'
import struct, sys
body = b'EncoreOS test ' * 1460
data = struct.pack('>I', len(body)) + body
tl = struct.pack('>h4shH', 0, b'TEST', 0, 10) + struct.pack('>hhI4x', 128, -1, 0)
m = struct.pack('>IIII', 256, 256 + len(data), len(data), 28 + len(tl)) + bytes(8) + struct.pack('>HH', 28, 28 + len(tl)) + tl
open(sys.argv[1], 'wb').write(struct.pack('>IIII', 256, 256 + len(data), len(data), len(m)) + bytes(240) + data + m)
PY
    if "$t/mkhfs" -p -w "$t/w.rsrc" "$t/p.img" 16 && fsck.hfsplus -n "$t/p.img" 2>&1 | grep -q "appears to be OK" \
       && hmount "$t/p.img" >/dev/null 2>&1 && hcopy -m :System "$t/sys.bin" && humount >/dev/null 2>&1 \
       && python3 -c "
import struct, sys
mb = open(sys.argv[1], 'rb').read(); rl = struct.unpack('>I', mb[87:91])[0]
sys.exit(0 if mb[128:128 + rl] == open(sys.argv[2], 'rb').read() else 1)" "$t/sys.bin" "$t/w.rsrc"; then
        echo "ok   mkhfs -p -w: the wrapper System file holds the given resource fork"
    else echo "FAIL mkhfs -w"; fail=1; humount >/dev/null 2>&1; fi
    rm -f "$t/p.img"
    # -r: the space is reserved on the PC's disk, not sparse
    if "$t/mkhfs" -p -r "$t/p.img" 64 2>/dev/null; then
        if [ $(( $(stat -c %b "$t/p.img") * $(stat -c %B "$t/p.img") )) -ge $((64 << 20)) ] \
           && fsck.hfsplus -n "$t/p.img" 2>&1 | grep -q "appears to be OK"; then
            echo "ok   mkhfs -p -r: 64 MB reserved and clean"
        else echo "FAIL mkhfs -r reserve"; fail=1; fi
    else echo "skip mkhfs -r: this file system cannot reserve space"; fi
    rm -f "$t/p.img"
    set -- -p -a "System Folder:Extensions:Two=$t/two.bin"
    for i in $(seq 1 60); do set -- "$@" -a "Many:File $i=$t/one.bin"; done
    if "$t/mkhfs" "$@" "$t/p.img" 300 && fsck.hfsplus -n "$t/p.img" 2>&1 | grep -q "appears to be OK"; then
        echo "ok   fsck_hfs: mkhfs -p with 61 files is clean"
    else echo "FAIL fsck_hfs: mkhfs -p with files"; fail=1; fi
    if python3 - "$repo/tools" "$t/p.img" "$t/one.bin" <<'PY'
import struct, sys
sys.path.insert(0, sys.argv[1])
from pathlib import Path
from encoreos.disk.image import open_image
d = open(sys.argv[3], 'rb').read(); dl, rl = struct.unpack('>II', d[83:91]); dp = (dl + 127) & ~127
with open_image(Path(sys.argv[2])) as img:
    v = img.boot_volume
    f = v.child(v.child(2, 'Many').cnid, 'File 42')
    ok = v.read_data(f) == d[128:128 + dl] and v.read_rsrc(f) == d[128 + dp:128 + dp + rl] \
        and f.finder_info[:8] == d[65:73]
sys.exit(0 if ok else 1)
PY
    then echo "ok   mkhfs -p: forks and type/creator read back (EncoreOS HFS Plus reader)"
    else echo "FAIL mkhfs -p read back"; fail=1; fi
    # the disc check on HFS Plus and HFS (macdisc, os/mediacreator/core/
    # disc.c), with a stand-in installed system of our own: a System file
    # whose resource fork has 'vers' 1 = 9.2.2 and a made-up 'boot' 22460,
    # and a "Mac OS ROM" starting with <CHRP-BOOT>, in a blessed folder
    python3 - "$t" <<'PY'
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
boot = bytes(range(256)) * 24
vers = bytes([9, 0x22, 0x80, 0, 0, 0, 5]) + b'9.2.2' + bytes([5]) + b'9.2.2'
macbinary(t + '/sys.mb', b'System', b'zsysMACS', b'', fork([(b'vers', 1, vers), (b'boot', 22460, boot), (b'KCHR', 0, b'keys')]))
macbinary(t + '/rom.mb', b'Mac OS ROM', b'tbxichrp', b'<CHRP-BOOT>\n' + bytes(5000), b'')
open(t + '/boot.bin', 'wb').write(boot)
PY
    bless() {  # bless folder 16 (System Folder, the first item mkhfs adds)
        python3 - "$1" <<'PY'
import struct, sys
f = open(sys.argv[1], 'r+b'); f.seek(1024); m = f.read(512)
if struct.unpack('>H', m[124:126])[0] == 0x482B:      # into the wrapped HFS Plus volume
    bs = struct.unpack('>I', m[20:24])[0]
    off = struct.unpack('>H', m[28:30])[0] * 512 + struct.unpack('>H', m[126:128])[0] * bs + 1024 + 80
else:
    off = 1024 + 92
f.seek(off); f.write(struct.pack('>I', 16))
PY
    }
    for fmt in -p ""; do
        rm -f "$t/i.img"
        "$t/mkhfs" $fmt -a "System Folder:System=$t/sys.mb" -a "System Folder:Mac OS ROM=$t/rom.mb" "$t/i.img" 64
        bless "$t/i.img"
        what=${fmt:+HFS Plus}; what=${what:-HFS}
        if "$t/macdisc" --installed "$t/i.img" | grep -q "^Macintosh HD	9.2.2$" \
           && "$t/macdisc" --rom "$t/i.img" 0 "$t/rom.out" && [ "$(head -c 11 "$t/rom.out")" = "<CHRP-BOOT>" ] \
           && [ "$(stat -c %s "$t/rom.out")" = 5012 ]; then
            echo "ok   macdisc: installed check and ROM copy on $what"
        else echo "FAIL macdisc on $what"; fail=1; fi
        if "$t/macdisc" --wrapper-system "$t/i.img" 0 "$t/ws.rsrc" && python3 - "$t/ws.rsrc" "$t/boot.bin" <<'PY'
import struct, sys
d = open(sys.argv[1], 'rb').read(); boot = open(sys.argv[2], 'rb').read()
doff, moff, dlen, mlen = struct.unpack('>IIII', d[:16]); m = d[moff:moff + mlen]
tl = struct.unpack('>H', m[24:26])[0]; n = struct.unpack('>h', m[tl:tl + 2])[0] + 1; got = {}
for i in range(n):
    typ, c, ro = struct.unpack('>4shH', m[tl + 2 + 8 * i:tl + 10 + 8 * i])
    rid, _, a = struct.unpack('>hhI', m[tl + ro:tl + ro + 8]); o = doff + (a & 0xffffff)
    got[(typ, rid)] = d[o + 4:o + 4 + struct.unpack('>I', d[o:o + 4])[0]]
sys.exit(0 if got.get((b'boot', 2)) == boot and got.get((b'KCHR', 0)) == b'keys'
         and b'EncoreOS' in got.get((b'vers', 1), b'') and len(got) == 3 else 1)
PY
        then echo "ok   macdisc --wrapper-system on $what: 'boot' 22460 as 'boot' 2, KCHR, our 'vers'"
        else echo "FAIL macdisc --wrapper-system on $what"; fail=1; fi
    done
    rm -f "$t/i.img"
    "$t/mkhfs" -p "$t/i.img" 64
    if ! "$t/macdisc" --wrapper-system "$t/i.img" 0 "$t/ws.rsrc" 2>/dev/null && [ ! -e "$t/ws.rsrc" ] \
       && ! "$t/macdisc" --installed "$t/i.img" >/dev/null; then
        echo "ok   macdisc: a blank HFS Plus disk is not installed and has no startup code"
    else echo "FAIL macdisc on a blank HFS Plus disk"; fail=1; fi
    # the 32-file volume (catalog leaves under an index node)
    if fsck.hfs -n "$t/c.img" 2>&1 | grep -q "appears to be OK"; then
        echo "ok   fsck_hfs: 32 files under an index node are clean"
    else
        echo "FAIL fsck_hfs: 32 files"; fail=1
    fi
fi
exit $fail
