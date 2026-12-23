#!/bin/sh
# Files and text dropped on a window reach the widget under them, a place
# that takes nothing says so, and the app's own drags work afterwards; for a
# Wayland app and, with GDK_BACKEND=x11, through Xwayland. Needs GTK 3 and
# a compiler (BUILD, default ./build).
set -eu
BUILD=${BUILD:-build}
here=$(cd "$(dirname "$0")" && pwd)
export WLR_RENDERER=${WLR_RENDERER:-pixman}
OUT=$(mktemp -d)
# shellcheck disable=SC2046
cc -o "$OUT/sink" "$here/drop-sink.c" $(pkg-config --cflags --libs gtk+-3.0)
for backend in ${BACKENDS:-wayland x11}; do
    XDG_RUNTIME_DIR=$(mktemp -d); export XDG_RUNTIME_DIR
    ENCORE_WS_SYSPATHS=/mac/home=/home/linux "$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- \
        env GDK_BACKEND=$backend "$OUT/sink" > "$OUT/$backend.sink" 2>"$OUT/server.log" &
    S=$!
    sleep 0.5
    "$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events.log" <<SCRIPT || true
screen 1440 900
wait size 20000
sleep 1500
SCRIPT
    id=$(sed -n 's/^new \([0-9]*\) toplevel$/\1/p' "$OUT/events.log" | tail -n 1)
    "$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events2.log" <<SCRIPT || true
place $id 20 40
focus $id
sleep 500
drop $id 100 100 files /mac/home/A%20b%25.txt /c
sleep 2500
drop $id 300 100 text Hello%20there
sleep 2500
drop $id 100 280 files /c
wait refused 5000
sleep 300
motion $id 50 50
button 272 1
button 272 0
sleep 300
motion $id 200 260
sleep 100
button 272 1
sleep 100
motion $id 215 250
sleep 100
motion $id 250 200
sleep 200
motion $id 300 100
sleep 200
motion $id 301 100
sleep 300
button 272 0
sleep 1500
SCRIPT
    kill $S; wait $S 2>/dev/null || true
    printf 'files uri file:///home/linux/A%%20b%%25.txt\nfiles uri file:///c\nwords text Hello there\nwords text strip\n' > "$OUT/want"
    diff "$OUT/want" "$OUT/$backend.sink" || { echo "drop-smoke: $backend"; cat "$OUT/events2.log" "$OUT/server.log" | tail -n 20; exit 1; }
    grep -q "^refused $id$" "$OUT/events2.log" || { echo "drop-smoke: $backend: not refused"; exit 1; }
    echo "encore-ws drop test passed ($backend)"
done
