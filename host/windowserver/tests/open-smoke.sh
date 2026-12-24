#!/bin/sh
# Documents opened with an app: where its Exec= line wants them, by the
# path the app sees them at, and a Flatpak app is let into their folder.
# A web address takes the same way as it is.
# Stand-in apps write down what they were started with.
set -eu
BUILD=${BUILD:-build}
export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-$(mktemp -d)}
export WLR_RENDERER=${WLR_RENDERER:-pixman}
OUT=$(mktemp -d)
export HOME="$OUT/home" ENCORE_WS_SYSROOT="$OUT/sys" ENCORE_WS_SYSRUN="$OUT/enter"
export ENCORE_WS_SYSPATHS="$OUT/home=/home/linux:/run/pc=/media"
mkdir -p "$HOME/.local/share/applications" "$OUT/sys/usr/share/applications"
printf '#!/bin/sh\nfor a; do printf "[%%s]" "$a"; done >> "%s/log"; echo >> "%s/log"\n' "$OUT" "$OUT" > "$OUT/flatpak"
printf '#!/bin/sh\nexec "$@"\n' > "$OUT/enter"
chmod +x "$OUT/flatpak" "$OUT/enter"
entry() { printf '[Desktop Entry]\nExec=%s\n' "$2" > "$1.desktop"; }
entry "$HOME/.local/share/applications/one" "$OUT/flatpak x %f y"
entry "$OUT/sys/usr/share/applications/all" "$OUT/flatpak z -- %U"
entry "$OUT/sys/usr/share/applications/pak" "$OUT/flatpak run --file-forwarding org.a.App @@u %U @@"
"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" 2>"$OUT/server.log" &
S=$!
trap 'kill $S 2>/dev/null' EXIT
sleep 0.5
"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events.log" <<SCRIPT || true
launch one $OUT/home/A%20b.txt /c
sleep 300
launch one
sleep 300
launch all $OUT/home/A%20b.txt /run/pc/USB/c.txt /run/pcx
sleep 300
launch pak $OUT/home/d.txt /run/pc/USB/Sub%20dir/c.txt
sleep 300
launch pak https://example.com/a%2520b
sleep 300
SCRIPT
cat > "$OUT/want" <<WANT
[x][$OUT/home/A b.txt][y]
[x][y]
[z][--][/home/linux/A b.txt][/media/USB/c.txt][/run/pcx]
[run][--filesystem=/media/USB/Sub dir][--filesystem=/home/linux/d.txt][--file-forwarding][org.a.App][/home/linux/d.txt][/media/USB/Sub dir/c.txt]
[run][--file-forwarding][org.a.App][https://example.com/a%20b]
WANT
diff "$OUT/want" "$OUT/log"
echo "encore-ws documents test passed"
