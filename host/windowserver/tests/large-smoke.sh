#!/bin/sh
# A window that asks to open maximised opens large (the Mac screen less its
# menu bar and a margin); others at the size they want. Needs a build of
# encore-ws and ws-probe (BUILD, default ./build), a C compiler and GTK 3.
set -eu
BUILD=${BUILD:-build}
export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-$(mktemp -d)}
export WLR_RENDERER=${WLR_RENDERER:-pixman} GDK_BACKEND=wayland
OUT=$(mktemp -d)
cat > "$OUT/w.c" <<'C'
#include <gtk/gtk.h>
int main(int argc, char **argv) {
	gtk_init(&argc, &argv);
	GtkWidget *w = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_default_size(GTK_WINDOW(w), 420, 300);
	if (argc > 1)
		gtk_window_maximize(GTK_WINDOW(w));
	gtk_widget_show_all(w);
	g_timeout_add_seconds(5, G_SOURCE_FUNC(gtk_main_quit), NULL);
	gtk_main();
}
C
# shellcheck disable=SC2046
cc -o "$OUT/w" "$OUT/w.c" $(pkg-config --cflags --libs gtk+-3.0)
size() {
	"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- sh -c "sleep 1.5; exec \"$OUT/w\" $*" 2>"$OUT/server.log" &
	S=$!
	sleep 0.5
	printf 'screen 1440 900\nwait size 8000\nsleep 1500\n' |
		"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" | awk '$1 == "size" { s = $3 "x" $4 } END { print s }'
	kill $S; wait $S 2>/dev/null || true
}
A=$(size) B=$(size max)
echo "plain $A, maximised $B"
[ "${A%x*}" -lt 600 ] && [ "$B" = 1340x800 ] || { echo "large-smoke: wrong sizes" >&2; exit 1; }
