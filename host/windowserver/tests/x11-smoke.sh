#!/bin/sh
# X11 apps through Xwayland: GTK forced to X11 must open as a toplevel,
# and its combo box's list as a popup of it, at its place in the window.
# Needs encore-ws built with Xwayland (BUILD, default ./build), Xwayland
# and gtk3-widget-factory.
set -eu
BUILD=${BUILD:-build}
export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-$(mktemp -d)}
export WLR_RENDERER=${WLR_RENDERER:-pixman}
OUT=$(mktemp -d)
"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- env GDK_BACKEND=x11 gtk3-widget-factory 2>"$OUT/server.log" &
S=$!
trap 'kill $S 2>/dev/null' EXIT
sleep 0.5
# the factory's first window gets the first id after Xwayland's helpers;
# the probe reads it from the "new ... toplevel" line
"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events.log" <<SCRIPT || true
screen 1440 900
wait size 20000
sleep 2000
SCRIPT
id=$(sed -n 's/^new \([0-9]*\) toplevel$/\1/p' "$OUT/events.log" | head -n 1)
[ -n "$id" ] || { echo "x11-smoke: no X11 toplevel"; cat "$OUT/events.log"; exit 1; }
grep -q "^app $id Gtk3-widget-factory" "$OUT/events.log" || { echo "x11-smoke: no app class"; exit 1; }
"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events2.log" <<SCRIPT || true
place $id 20 40
focus $id
sleep 1500
motion $id 468 254
sleep 300
button 272 1
button 272 0
wait new 5000
SCRIPT
grep -q "^new [0-9]* popup $id " "$OUT/events2.log" || { echo "x11-smoke: the combo box list did not open as a popup"; cat "$OUT/events2.log"; exit 1; }
echo "encore-ws X11 test passed: $(grep "popup $id" "$OUT/events2.log")"
