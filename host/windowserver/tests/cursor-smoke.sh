#!/bin/sh
# Pointers of X11 apps, which send pictures: with our theme xterm's I-beam
# comes back as "text"; with another theme it is the picture itself.
# Needs encore-ws built with Xwayland (BUILD, default ./build), Xwayland,
# xterm and the Adwaita pointers.
set -eu
BUILD=${BUILD:-build}
export WLR_RENDERER=${WLR_RENDERER:-pixman}
OUT=$(mktemp -d)
"$BUILD/encore-ws" -T "$OUT/EncoreOS"

try() { # THEME LOG
    XDG_RUNTIME_DIR=$(mktemp -d); export XDG_RUNTIME_DIR
    XCURSOR_PATH="$OUT:/usr/share/icons" XCURSOR_THEME=$1 \
        "$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- xterm 2>"$OUT/server.log" &
    S=$!
    sleep 0.5
    "$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$2" <<SCRIPT || true
screen 1440 900
wait size 20000
sleep 1500
SCRIPT
    id=$(sed -n 's/^new \([0-9]*\) toplevel$/\1/p' "$2" | head -n 1)
    "$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" >> "$2" <<SCRIPT || true
place $id 20 40
focus $id
sleep 500
motion $id 100 100
sleep 300
motion $id 120 110
sleep 700
SCRIPT
    kill $S; wait $S 2>/dev/null || true
}

try EncoreOS "$OUT/ours.log"
grep -q "^cursor [0-9]* text$" "$OUT/ours.log" || { echo "cursor-smoke: no I-beam by name"; cat "$OUT/ours.log"; exit 1; }
try Adwaita "$OUT/other.log"
grep -q "^cursor [0-9]* image [0-9]* [0-9]* .*[0-9a-f]" "$OUT/other.log" || { echo "cursor-smoke: no picture"; cat "$OUT/other.log"; exit 1; }
echo "encore-ws pointer test passed"
grep "^cursor.*image" "$OUT/other.log" | tail -n 1 | cut -d' ' -f6 | sed 's/[0-9a-f]\{3\}/#/g' | fold -w 16
