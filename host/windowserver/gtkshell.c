/* Copyright (c) 2026 Techniix. MIT licence (see LICENSE). See gtkshell.h.
 *
 * Nothing is promised: the capabilities are 0, so GTK keeps showing menus
 * itself unless its menu module or the app finds somebody who takes them
 * (appmenu.py). Modality, startup IDs and "present" are not used. */
#include <stdlib.h>
#include <string.h>
#include <wayland-server-core.h>

#include "gtk-shell1-protocol.h"
#include "gtkshell.h"

static struct { gtkshell_menubar cb; void *data; } shell;

struct gsurf {
	struct wl_resource *surface; /* NULL once it is gone */
	struct wl_listener gone;
};

static void on_surface_gone(struct wl_listener *l, void *data) {
	struct gsurf *g = wl_container_of(l, g, gone);
	(void)data;
	wl_list_remove(&g->gone.link);
	g->surface = NULL;
}

static void surf_free(struct wl_resource *r) {
	struct gsurf *g = wl_resource_get_user_data(r);
	if (g->surface)
		wl_list_remove(&g->gone.link);
	free(g);
}

static void set_dbus_properties(struct wl_client *c, struct wl_resource *r,
		const char *app_id, const char *app_menu, const char *menubar,
		const char *window, const char *application, const char *bus) {
	struct gsurf *g = wl_resource_get_user_data(r);
	(void)c; (void)app_id; (void)app_menu; (void)window; (void)application;
	if (g->surface && menubar && *menubar && bus && *bus)
		shell.cb(shell.data, g->surface, bus, menubar);
}

static void nothing(struct wl_client *c, struct wl_resource *r) { (void)c; (void)r; }
static void present(struct wl_client *c, struct wl_resource *r, uint32_t t) { (void)c; (void)r; (void)t; }

static const struct gtk_surface1_interface surface_impl = {
	.set_dbus_properties = set_dbus_properties,
	.set_modal = nothing,
	.unset_modal = nothing,
	.present = present,
};

static void get_gtk_surface(struct wl_client *c, struct wl_resource *r,
		uint32_t id, struct wl_resource *surface) {
	struct gsurf *g = calloc(1, sizeof *g);
	struct wl_resource *n = g ? wl_resource_create(c, &gtk_surface1_interface,
		wl_resource_get_version(r), id) : NULL;
	if (!n) {
		free(g);
		wl_client_post_no_memory(c);
		return;
	}
	g->surface = surface;
	g->gone.notify = on_surface_gone;
	wl_resource_add_destroy_listener(surface, &g->gone);
	wl_resource_set_implementation(n, &surface_impl, g, surf_free);
}

static void set_startup_id(struct wl_client *c, struct wl_resource *r, const char *id) { (void)c; (void)r; (void)id; }
static void system_bell(struct wl_client *c, struct wl_resource *r, struct wl_resource *s) { (void)c; (void)r; (void)s; }

static const struct gtk_shell1_interface shell_impl = {
	.get_gtk_surface = get_gtk_surface,
	.set_startup_id = set_startup_id,
	.system_bell = system_bell,
};

static void bind(struct wl_client *c, void *data, uint32_t version, uint32_t id) {
	struct wl_resource *r = wl_resource_create(c, &gtk_shell1_interface, version, id);
	if (!r) {
		wl_client_post_no_memory(c);
		return;
	}
	wl_resource_set_implementation(r, &shell_impl, data, NULL);
	gtk_shell1_send_capabilities(r, 0);
}

void gtkshell_create(struct wl_display *display, gtkshell_menubar cb, void *data) {
	shell.cb = cb;
	shell.data = data;
	wl_global_create(display, &gtk_shell1_interface, 1, NULL, bind);
}
