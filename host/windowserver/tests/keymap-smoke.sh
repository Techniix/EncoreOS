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
kill $S; wait $S 2>/dev/null || true

# characters Mac OS composed ("char CODE"), more of them than there are spare
# keys at a fast typist's pace, between ordinary keys and with Shift held; in an X11 terminal and, with
# GTK's headers, in a Wayland text field
cat > "$OUT/entry.c" <<'EOF'
#include <gtk/gtk.h>
static void done(GtkEntry *e, gpointer f) { g_file_set_contents(f, gtk_entry_get_text(e), -1, NULL); gtk_main_quit(); }
int main(int argc, char **argv) {
	gtk_init(NULL, NULL);
	GtkWidget *w = gtk_window_new(GTK_WINDOW_TOPLEVEL), *e = gtk_entry_new();
	g_signal_connect(e, "activate", G_CALLBACK(done), argv[argc - 1]);
	gtk_container_add(GTK_CONTAINER(w), e);
	gtk_widget_show_all(w);
	gtk_main();
	return 0;
}
EOF
apps="x11"
cc -o "$OUT/entry" "$OUT/entry.c" $(pkg-config --cflags --libs gtk+-3.0) 2>/dev/null && apps="x11 wayland" || echo "no GTK 3 headers: Wayland not tried"
want="qéêQÉΩ€àèìòùäëïöéw"
for app in $apps; do
	rm -f "$OUT/typed"
	[ $app = x11 ] && run="LC_ALL=C.UTF-8 xterm -u8 -e sh -c 'read l; printf %s \"\$l\" > $OUT/typed'" || run="GDK_BACKEND=wayland $OUT/entry $OUT/typed"
	"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- sh -c "$run" 2>"$OUT/server-$app.log" &
	S=$!
	sleep 0.5
	printf 'screen 1024 768\nkeymap us\nwait new 20000\nsleep 2000\n' | "$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events-$app.log" || true
	id=$(sed -n 's/^new \([0-9]*\) toplevel$/\1/p' "$OUT/events-$app.log" | head -n 1)
	{
		echo "focus $id"; echo "sleep 500"
		printf 'key 16 1\nkey 16 0\nchar 233\nchar 234\nkey 42 1\nkey 16 1\nkey 16 0\nchar 201\nkey 42 0\n'
		for c in 937 8364 224 232 236 242 249 228 235 239 246 233; do echo "sleep 40"; echo "char $c"; done
		printf 'key 17 1\nkey 17 0\nsleep 300\nkey 28 1\nkey 28 0\nsleep 1500\n'
	} | "$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" >> "$OUT/events-$app.log" || true
	[ "$(cat "$OUT/typed" 2>/dev/null)" = "$want" ] || { echo "keymap-smoke: $app: typed '$(cat "$OUT/typed" 2>/dev/null)' instead of '$want'"; tail -3 "$OUT/server-$app.log"; exit 1; }
	kill $S 2>/dev/null; wait $S 2>/dev/null || true
done
echo "encore-ws keyboard layout test passed"
