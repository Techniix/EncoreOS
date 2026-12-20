#!/bin/sh
# Smoke test for encore-ws: runs gtk3-demo inside it, clicks Run, opens
# the launched app's Application menu and saves the three windows as PPM
# files in $OUT (default /tmp/ws-smoke). Needs a build of encore-ws
# (BUILD, default ./build), gtk3-demo and gtk3-demo-application.
#   SCALE=1.5 tests/gtk-smoke.sh
set -eu
BUILD=${BUILD:-build}
OUT=${OUT:-/tmp/ws-smoke}
mkdir -p "$OUT"
export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-$(mktemp -d)}
export WLR_RENDERER=${WLR_RENDERER:-pixman}
"$BUILD/encore-ws" -s "${SCALE:-1}" -c "$XDG_RUNTIME_DIR/ctl" -- gtk3-demo \
	2>"$OUT/server.log" &
SERVER=$!
trap 'kill $SERVER 2>/dev/null' EXIT
"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events.log" <<SCRIPT
screen 1440 900
wait size 15000
focus 1
place 1 100 80
motion 1 60 25
button 272 1
button 272 0
wait new 8000
wait size 8000
sleep 1000
focus 2
place 2 300 200
motion 2 20 10
button 272 1
button 272 0
wait new 5000
sleep 1500
dump 1 $OUT/demo.ppm
dump 2 $OUT/app.ppm
dump 3 $OUT/menu.ppm
SCRIPT
grep -q "^new 3 popup 2 " "$OUT/events.log"
echo "encore-ws smoke test passed; frames in $OUT"
