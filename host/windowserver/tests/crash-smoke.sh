#!/bin/sh
# Crash report test: an app started with "launch" that dies of a
# segmentation fault is reported as "crashed ID 11" (Mac OS then says it
# unexpectedly quit); one that exits normally is not. Needs encore-ws and
# ws-probe (BUILD, default ./build).
set -eu
BUILD=${BUILD:-build}
export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-$(mktemp -d)}
export WLR_RENDERER=${WLR_RENDERER:-pixman}
OUT=$(mktemp -d)
export XDG_DATA_DIRS="$OUT/share"
mkdir -p "$OUT/share/applications"
printf '[Desktop Entry]\nType=Application\nName=Crashy\nExec=sh -c "kill -SEGV \\$\\$"\n' > "$OUT/share/applications/test.crashy.desktop"
printf '[Desktop Entry]\nType=Application\nName=Calm\nExec=sh -c "exit 3"\n' > "$OUT/share/applications/test.calm.desktop"
"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" 2>"$OUT/server.log" &
S=$!
trap 'kill $S 2>/dev/null' EXIT
sleep 0.5
"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events.log" <<SCRIPT || true
screen 1024 768
launch test.calm
launch test.crashy
sleep 1500
SCRIPT
grep -qx "crashed test.crashy 11" "$OUT/events.log" || { echo "crash-smoke: no crash report"; cat "$OUT/events.log"; exit 1; }
! grep -q "crashed test.calm" "$OUT/events.log" || { echo "crash-smoke: a normal exit was reported"; exit 1; }
echo "encore-ws crash report test passed"
