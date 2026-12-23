#!/bin/sh
# Force Quit: "kill" ends a launched app with everything it started, and an
# X11 app by its window's process; a new Mac side hears what was in front.
# Needs GTK 3, a compiler, Xwayland and xterm (BUILD, default ./build).
set -eu
BUILD=${BUILD:-build}
here=$(cd "$(dirname "$0")" && pwd)
export WLR_RENDERER=${WLR_RENDERER:-pixman}
OUT=$(mktemp -d)
XDG_RUNTIME_DIR=$(mktemp -d); export XDG_RUNTIME_DIR
export HOME="$OUT/home"
mkdir -p "$HOME/.local/share/applications"
# shellcheck disable=SC2046
cc -o "$OUT/sink-app" "$here/drop-sink.c" $(pkg-config --cflags --libs gtk+-3.0)
printf '#!/bin/sh\n# ignores what it is asked, and has a helper\ntrap "" TERM HUP\nsleep 4711 &\n%s\nsleep 4712\n' "$OUT/sink-app" > "$OUT/run"
chmod +x "$OUT/run"
printf '[Desktop Entry]\nExec=%s\n' "$OUT/run" > "$HOME/.local/share/applications/stuck.desktop"
"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- xterm 2>"$OUT/server.log" &
S=$!
trap 'kill $S 2>/dev/null' EXIT
sleep 0.5
probe() { "$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/$1.log" || true; }
printf 'screen 1440 900\nwait size 20000\nlaunch stuck\nwait size 20000\nsleep 1000\n' | probe a
x=$(sed -n 's/^app \([0-9]*\) XTerm$/\1/p' "$OUT/a.log"); w=$(sed -n 's/^app \([0-9]*\) sink-app$/\1/p' "$OUT/a.log")
[ -n "$x" ] && [ -n "$w" ] || { cat "$OUT/a.log"; exit 1; }
printf 'focus %s\nsleep 200\n' "$w" | probe b
printf 'hello\nwait focused 3000\nkill %s\nwait gone 5000\nsleep 300\n' "$w" | probe c
grep -q "^focused $w$" "$OUT/c.log" || { echo "kill-smoke: what was in front is not said"; cat "$OUT/c.log"; exit 1; }
grep -q "^gone $w$" "$OUT/c.log" || { echo "kill-smoke: the app is still there"; exit 1; }
! pgrep -f "sleep 471[12]" >/dev/null || { echo "kill-smoke: its helpers are still there"; exit 1; }
printf 'kill %s\nwait gone 5000\n' "$x" | probe d
grep -q "^gone $x$" "$OUT/d.log" || { echo "kill-smoke: the X11 app is still there"; exit 1; }
kill -0 $S
echo "encore-ws force quit test passed"
