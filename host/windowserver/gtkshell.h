/* Where a window's menus are on D-Bus (docs/design/linux-app-menus.md):
 * gtk_shell1, GTK's private protocol, as far as it says that, and KDE's
 * org_kde_kwin_appmenu, which Firefox and KDE programs use.
 * Copyright (c) 2026 Techniix. MIT licence (see LICENSE). */
#ifndef ENCORE_WS_GTKSHELL_H
#define ENCORE_WS_GTKSHELL_H

struct wl_display;
struct wl_resource;

/* surface: the window's wl_surface; the menu bar's object path and the
 * app's name on the bus; and of GTK programs the window's own object, which
 * has the actions of that window alone (or NULL) */
typedef void (*gtkshell_menubar)(void *data, struct wl_resource *surface,
	const char *bus, const char *path, const char *window);

void gtkshell_create(struct wl_display *display, gtkshell_menubar cb, void *data);

#endif
