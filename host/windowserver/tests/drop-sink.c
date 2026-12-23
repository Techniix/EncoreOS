/* A window that says what was dropped on it (drop-smoke.sh): files in the
 * left half, text in the right half; the bottom strip takes nothing, and
 * the word "strip" can be dragged from it. */
#include <gtk/gtk.h>
#include <string.h>

static void got(GtkWidget *w, GdkDragContext *c, gint x, gint y,
		GtkSelectionData *d, guint info, guint time, gpointer user) {
	(void)c; (void)x; (void)y; (void)info; (void)time; (void)user;
	gchar **uris = gtk_selection_data_get_uris(d);
	guchar *text = gtk_selection_data_get_text(d);
	if (uris)
		for (int i = 0; uris[i]; i++)
			g_print("%s uri %s\n", gtk_widget_get_name(w), uris[i]);
	else
		g_print("%s text %s\n", gtk_widget_get_name(w), text ? (char *)text : "-");
	fflush(stdout);
}

static void give(GtkWidget *w, GdkDragContext *c, GtkSelectionData *d,
		guint info, guint time, gpointer user) {
	(void)w; (void)c; (void)info; (void)time; (void)user;
	/* with a file, too, when asked to (drop-smoke.sh) */
	if (g_getenv("DROP_SINK_FILE")) {
		gchar *uris[] = { (gchar *)g_getenv("DROP_SINK_FILE"), NULL };
		if (gtk_selection_data_set_uris(d, uris))
			return;
	}
	gtk_selection_data_set_text(d, "strip", -1);
}

int main(int argc, char **argv) {
	gtk_init(&argc, &argv);
	GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL), *g = gtk_grid_new();
	const char *names[] = { "files", "words", "none" };
	gtk_window_set_default_size(GTK_WINDOW(win), 400, 300);
	gtk_grid_set_row_homogeneous(GTK_GRID(g), TRUE);
	gtk_grid_set_column_homogeneous(GTK_GRID(g), TRUE);
	gtk_container_add(GTK_CONTAINER(win), g);
	for (int i = 0; i < 3; i++) {
		GtkWidget *e = gtk_event_box_new();
		gtk_widget_set_name(e, names[i]);
		gtk_container_add(GTK_CONTAINER(e), gtk_label_new(names[i]));
		gtk_grid_attach(GTK_GRID(g), e, i == 1, i == 2 ? 2 : 0, i == 2 ? 2 : 1, i == 2 ? 1 : 2);
		if (i == 2) {
			gtk_drag_source_set(e, GDK_BUTTON1_MASK, NULL, 0, GDK_ACTION_COPY);
			gtk_drag_source_add_text_targets(e);
			if (g_getenv("DROP_SINK_FILE"))
				gtk_drag_source_add_uri_targets(e);
			g_signal_connect(e, "drag-data-get", G_CALLBACK(give), NULL);
			continue;
		}
		gtk_drag_dest_set(e, GTK_DEST_DEFAULT_ALL, NULL, 0, GDK_ACTION_COPY);
		if (i == 0)
			gtk_drag_dest_add_uri_targets(e);
		else
			gtk_drag_dest_add_text_targets(e);
		g_signal_connect(e, "drag-data-received", G_CALLBACK(got), NULL);
	}
	gtk_widget_show_all(win);
	gtk_main();
	return 0;
}
