#!/bin/sh
# Clipboard test for encore-ws: text copied in a Linux app reaches the
# Mac side as "clip TEXT", and "clip TEXT" from the Mac side can be pasted
# in a Linux app; pictures cross as PNG files the same way, and so does the
# HTML of styled text. Needs a build of encore-ws and ws-probe (BUILD, default
# ./build) and wl-clipboard (wl-copy, wl-paste).
set -eu
BUILD=${BUILD:-build}
export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-$(mktemp -d)}
export WLR_RENDERER=${WLR_RENDERER:-pixman}
OUT=$(mktemp -d)
fail() { echo "clip-smoke: $*" >&2; exit 1; }

# Linux -> Mac OS: wl-copy sets the selection once its window has the
# keyboard (window 1, focused by the script)
"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- \
	sh -c 'printf "Caf\303\251 50%%\nline 2" | wl-copy; sleep 5' 2>"$OUT/server1.log" &
S=$!
sleep 0.5
printf 'screen 1024 768\nwait new\nfocus 1\nwait clip 5000\n' |
	"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events1.log" || fail "no clip event"
kill $S; wait $S 2>/dev/null || true
grep -q '^clip Café%2050%25%0Aline%202$' "$OUT/events1.log" || fail "wrong text: $(grep ^clip "$OUT/events1.log")"

# Mac OS -> Linux: the Mac's text is offered to the focused app
rm -f "$OUT/pasted"
"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- \
	sh -c "sleep 1; wl-paste -n > '$OUT/pasted'; sleep 3" 2>"$OUT/server2.log" &
S=$!
sleep 0.5
printf 'screen 1024 768\nclip Mac%%20text%%0Asecond\nwait new\nfocus 1\nsleep 2500\n' |
	"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events2.log" || true
kill $S; wait $S 2>/dev/null || true
[ "$(cat "$OUT/pasted")" = "$(printf 'Mac text\nsecond')" ] || fail "pasted: $(cat "$OUT/pasted")"
# pictures: 3 MB of noise after a PNG signature, far more than a pipe holds
{ printf '\211PNG\r\n\032\n'; head -c 3000000 /dev/urandom; } > "$OUT/a.png"
"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- \
	sh -c "wl-copy -t image/png < '$OUT/a.png'; sleep 5" 2>"$OUT/server3.log" &
S=$!
sleep 0.5
printf 'screen 1024 768\nwait new\nfocus 1\nwait picture 5000\n' |
	"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events3.log" || fail "no picture event"
kill $S; wait $S 2>/dev/null || true
cmp "$OUT/a.png" "$XDG_RUNTIME_DIR/picture-linux.png" || fail "the picture arrived changed"

cp "$OUT/a.png" "$XDG_RUNTIME_DIR/picture-mac.png"
rm -f "$OUT/pasted"
"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- \
	sh -c "sleep 1; wl-paste -t image/png > '$OUT/pasted'; sleep 3" 2>"$OUT/server4.log" &
S=$!
sleep 0.5
printf 'screen 1024 768\npicture\nwait new\nfocus 1\nsleep 2500\n' |
	"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events4.log" || true
kill $S; wait $S 2>/dev/null || true
cmp "$OUT/a.png" "$OUT/pasted" || fail "the pasted picture is not the one copied"
# styled text: GTK offers a text and its HTML, as browsers do; one app gives
# its HTML at once, one never does (its text must still arrive)
cat > "$OUT/copies.c" <<'EOF'
#include <gtk/gtk.h>
#include <string.h>
static int slow;
static void give(GtkClipboard *c, GtkSelectionData *d, guint info, gpointer u) {
	(void)c; (void)u;
	static char html[100015];
	if (info == 0) {
		gtk_selection_data_set_text(d, "Bold text", -1);
		return;
	}
	if (slow)
		g_usleep(4 * G_USEC_PER_SEC);
	memset(html, ' ', sizeof html);
	memcpy(html, "<b>Bold</b> text", 16);
	gtk_selection_data_set(d, gtk_selection_data_get_target(d), 8, (guchar *)html, sizeof html);
}
static void forget(GtkClipboard *c, gpointer u) { (void)c; (void)u; }
static gboolean copy(gpointer u) {
	(void)u;
	static GtkTargetEntry t[] = { { "UTF8_STRING", 0, 0 }, { "text/plain;charset=utf-8", 0, 0 }, { "text/html", 0, 1 } };
	gtk_clipboard_set_with_data(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), t, 3, give, forget, NULL);
	return FALSE;
}
static gboolean focused(GtkWidget *w, GdkEvent *e, gpointer u) { (void)w; (void)e; (void)u; g_timeout_add(300, copy, NULL); return FALSE; }
int main(int argc, char **argv) {
	slow = argc > 1 && !strcmp(argv[1], "slow");
	gtk_init(NULL, NULL);
	GtkWidget *w = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	g_signal_connect(w, "focus-in-event", G_CALLBACK(focused), NULL);
	gtk_widget_show_all(w);
	gtk_main();
	return 0;
}
EOF
if cc -o "$OUT/copies" "$OUT/copies.c" $(pkg-config --cflags --libs gtk+-3.0) 2>/dev/null; then
	for how in fast slow; do
		rm -f "$XDG_RUNTIME_DIR/clip-linux.html"
		"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- \
			sh -c "GDK_BACKEND=wayland '$OUT/copies' $how" 2>"$OUT/server-$how.log" &
		S=$!
		sleep 0.5
		word=styled
		[ $how = fast ] || word=clip
		printf 'screen 1024 768\nwait new 15000\nfocus 1\nwait %s 8000\n' $word |
			"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events-$how.log" || fail "$how HTML: $(grep -v frame "$OUT/events-$how.log" | tail -3)"
		kill $S; wait $S 2>/dev/null || true
		grep -q "^$word Bold%20text\$" "$OUT/events-$how.log" || fail "$how HTML: wrong text"
	done
	[ ! -e "$XDG_RUNTIME_DIR/clip-linux.html" ] || fail "HTML that never came"
else
	echo "no GTK 3 headers: styled text from Linux not tried"
fi

# and Mac OS's: the same selection as text and as HTML
{ printf '<b>Mac</b> text'; head -c 200000 /dev/zero | tr '\0' ' '; } > "$XDG_RUNTIME_DIR/clip-mac.html"
"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- \
	sh -c "sleep 1; wl-paste -l > '$OUT/types'; wl-paste -n -t text/html > '$OUT/pasted.html'; wl-paste -n -t text/plain > '$OUT/pasted'; sleep 3" 2>"$OUT/server5.log" &
S=$!
sleep 0.5
printf 'screen 1024 768\nstyled Mac%%20text\nwait new\nfocus 1\nwait new\nfocus 2\nwait new\nfocus 3\nsleep 1500\n' |
	"$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > "$OUT/events5.log" || true
kill $S; wait $S 2>/dev/null || true
grep -qx text/html "$OUT/types" || fail "types: $(cat "$OUT/types")"
cmp "$XDG_RUNTIME_DIR/clip-mac.html" "$OUT/pasted.html" || fail "the pasted HTML is not Mac OS's"
[ "$(cat "$OUT/pasted")" = "Mac text" ] || fail "styled text pasted plain: $(cat "$OUT/pasted")"
# the reader leaves while a picture is announced and windows still draw: the
# server must live on (SIGPIPE ended it, and every app with it)
"$BUILD/encore-ws" -c "$XDG_RUNTIME_DIR/ctl" -- \
	sh -c "for i in 1 2 3 4 5 6 7 8; do echo \$i | wl-copy; sleep 0.2; done; sleep 6" 2>"$OUT/server6.log" &
S=$!
sleep 0.5
for i in 1 2 3 4 5 6; do
	printf 'screen 1024 768\nwait new\nfocus %s\n' $i | "$BUILD/ws-probe" "$XDG_RUNTIME_DIR/ctl" > /dev/null || true
	kill -0 $S || fail "the server ended when its reader left"
done
kill $S; wait $S 2>/dev/null || true
! grep -q "Assertion" "$OUT"/server*.log || fail "server crashed"
echo "encore-ws clipboard test passed"
