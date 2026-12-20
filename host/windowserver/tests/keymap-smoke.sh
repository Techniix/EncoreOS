#!/bin/sh
# Keyboard layout test: after "keymap fr", the key in the Q position
# types "a" in a Linux app (AZERTY), as on a French Mac keyboard. Uses an
# X11 terminal through Xwayland (the keymap reaches X11 and Wayland
# clients from the same seat). Needs encore-ws built with Xwayland and
# ws-probe (BUILD, default ./build), xterm and the XKB data.
set -eu
BUILD=${BUILD:-build}
export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-$(mktemp -d)}
export WLR_RENDERER=${WLR_RENDERER:-pixman}
OUT=$(mktemp -d)
"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- \
	xterm -e sh -c "read l; printf %s \"\$l\" > '$OUT/typed'" 2>"$OUT/server.log" &
S=$!
trap 'kill $S 2>/dev/null' EXIT
sleep 0.5
"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events.log" <<SCRIPT || true
screen 1024 768
keymap fr
wait size 20000
sleep 1000
SCRIPT
id=$(sed -n 's/^new \([0-9]*\) toplevel$/\1/p' "$OUT/events.log" | head -n 1)
[ -n "$id" ] || { echo "keymap-smoke: no terminal window"; exit 1; }
# Q, W, Return (Linux key codes 16, 17, 28): "az" in AZERTY
"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" >> "$OUT/events.log" <<SCRIPT || true
focus $id
sleep 500
key 16 1
key 16 0
key 17 1
key 17 0
key 28 1
key 28 0
sleep 1500
SCRIPT
[ "$(cat "$OUT/typed" 2>/dev/null)" = az ] || { echo "keymap-smoke: typed '$(cat "$OUT/typed" 2>/dev/null)'"; cat "$OUT/events.log"; exit 1; }
echo "encore-ws keyboard layout test passed"
