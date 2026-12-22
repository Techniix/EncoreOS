#!/bin/sh
# Clipboard test for encore-ws: text copied in a Linux app reaches the
# Mac side as "clip TEXT", and "clip TEXT" from the Mac side can be pasted
# in a Linux app; pictures cross as PNG files the same way. Needs a build of encore-ws and ws-probe (BUILD, default
# ./build) and wl-clipboard (wl-copy, wl-paste).
set -eu
BUILD=${BUILD:-build}
export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-$(mktemp -d)}
export WLR_RENDERER=${WLR_RENDERER:-pixman}
OUT=$(mktemp -d)
fail() { echo "clip-smoke: $*" >&2; exit 1; }

# Linux -> Mac OS: wl-copy sets the selection once its window has the
# keyboard (window 1, focused by the script)
"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- \
	sh -c 'printf "Caf\303\251 50%%\nline 2" | wl-copy; sleep 5' 2>"$OUT/server1.log" &
S=$!
sleep 0.5
printf 'screen 1024 768\nwait new\nfocus 1\nwait clip 5000\n' |
	"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events1.log" || fail "no clip event"
kill $S; wait $S 2>/dev/null || true
grep -q '^clip Café%2050%25%0Aline%202$' "$OUT/events1.log" || fail "wrong text: $(grep ^clip "$OUT/events1.log")"

# Mac OS -> Linux: the Mac's text is offered to the focused app
rm -f "$OUT/pasted"
"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- \
	sh -c "sleep 1; wl-paste -n > '$OUT/pasted'; sleep 3" 2>"$OUT/server2.log" &
S=$!
sleep 0.5
printf 'screen 1024 768\nclip Mac%%20text%%0Asecond\nwait new\nfocus 1\nsleep 2500\n' |
	"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events2.log" || true
kill $S; wait $S 2>/dev/null || true
[ "$(cat "$OUT/pasted")" = "$(printf 'Mac text\nsecond')" ] || fail "pasted: $(cat "$OUT/pasted")"
# pictures: 3 MB of noise after a PNG signature, far more than a pipe holds
{ printf '\211PNG\r\n\032\n'; head -c 3000000 /dev/urandom; } > "$OUT/a.png"
"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- \
	sh -c "wl-copy -t image/png < '$OUT/a.png'; sleep 5" 2>"$OUT/server3.log" &
S=$!
sleep 0.5
printf 'screen 1024 768\nwait new\nfocus 1\nwait picture 5000\n' |
	"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events3.log" || fail "no picture event"
kill $S; wait $S 2>/dev/null || true
cmp "$OUT/a.png" "$XDG_RUNTIME_DIR/picture-linux.png" || fail "the picture arrived changed"

cp "$OUT/a.png" "$XDG_RUNTIME_DIR/picture-mac.png"
rm -f "$OUT/pasted"
"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- \
	sh -c "sleep 1; wl-paste -t image/png > '$OUT/pasted'; sleep 3" 2>"$OUT/server4.log" &
S=$!
sleep 0.5
printf 'screen 1024 768\npicture\nwait new\nfocus 1\nsleep 2500\n' |
	"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events4.log" || true
kill $S; wait $S 2>/dev/null || true
cmp "$OUT/a.png" "$OUT/pasted" || fail "the pasted picture is not the one copied"
! grep -q "Assertion" "$OUT"/server[1-4].log || fail "server crashed"
echo "encore-ws clipboard test passed"
