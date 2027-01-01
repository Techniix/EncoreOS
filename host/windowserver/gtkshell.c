/* Copyright (c) 2026 Techniix. MIT licence (see LICENSE). See gtkshell.h.
 *
 * That the desktop shows menu bars is said only to programs in whose session
 * somebody takes them (appmenu.py; linux-run then sets ENCOREOS_MENUS): a
 * GtkApplication with a menu bar leaves it out of its window. The others keep
 * showing their menus themselves. Modality, startup IDs and "present" are not used. */
#define _POSIX_C_SOURCE 200809L      /* getdelim */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wayland-server-core.h>

#include "gtk-shell1-protocol.h"
#include "gtkshell.h"
#include "kwin-appmenu-protocol.h"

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
	(void)c; (void)app_id; (void)app_menu; (void)application;
	if (g->surface && menubar && *menubar && bus && *bus)
		shell.cb(shell.data, g->surface, bus, menubar,
			window && *window ? window : NULL);
}

static void nothing(struct wl_client *c, struct wl_resource *r) { (void)c; (void)r; }
static void present(struct wl_client *c, struct wl_resource *r, uint32_t t) { (void)c; (void)r; (void)t; }

static const struct gtk_surface1_interface surface_impl = {
	.set_dbus_properties = set_dbus_properties,
	.set_modal = nothing,
	.unset_modal = nothing,
	.present = present,
};

/* An object of the client that belongs to a surface */
static void surface_object(struct wl_client *c, struct wl_resource *r, uint32_t id,
		struct wl_resource *surface, const struct wl_interface *what, const void *impl) {
	struct gsurf *g = calloc(1, sizeof *g);
	struct wl_resource *n = g ? wl_resource_create(c, what,
		wl_resource_get_version(r), id) : NULL;
	if (!n) {
		free(g);
		wl_client_post_no_memory(c);
		return;
	}
	g->surface = surface;
	g->gone.notify = on_surface_gone;
	wl_resource_add_destroy_listener(surface, &g->gone);
	wl_resource_set_implementation(n, impl, g, surf_free);
}

static void get_gtk_surface(struct wl_client *c, struct wl_resource *r,
		uint32_t id, struct wl_resource *surface) {
	surface_object(c, r, id, surface, &gtk_surface1_interface, &surface_impl);
}

static void set_startup_id(struct wl_client *c, struct wl_resource *r, const char *id) { (void)c; (void)r; (void)id; }
static void system_bell(struct wl_client *c, struct wl_resource *r, struct wl_resource *s) { (void)c; (void)r; (void)s; }

static const struct gtk_shell1_interface shell_impl = {
	.get_gtk_surface = get_gtk_surface,
	.set_startup_id = set_startup_id,
	.system_bell = system_bell,
};

/* Whether the program was started where its menus are taken */
static int menus_taken(struct wl_client *c) {
	static const char want[] = "ENCOREOS_MENUS=1";
	char path[40], *line = NULL;
	size_t size = 0;
	pid_t pid = 0;
	int found = 0;
	wl_client_get_credentials(c, &pid, NULL, NULL);
	snprintf(path, sizeof path, "/proc/%d/environ", (int)pid);
	FILE *f = pid > 0 ? fopen(path, "re") : NULL;
	if (!f)
		return 0;
	while (!found && getdelim(&line, &size, 0, f) > 0)
		found = !strcmp(line, want);
	free(line);
	fclose(f);
	return found;
}

static void bind(struct wl_client *c, void *data, uint32_t version, uint32_t id) {
	struct wl_resource *r = wl_resource_create(c, &gtk_shell1_interface, version, id);
	if (!r) {
		wl_client_post_no_memory(c);
		return;
	}
	wl_resource_set_implementation(r, &shell_impl, data, NULL);
	gtk_shell1_send_capabilities(r, menus_taken(c) ? 2 /* menu bars */ : 0);
}

/* --- org_kde_kwin_appmenu ------------------------------------------------- */

static void set_address(struct wl_client *c, struct wl_resource *r,
		const char *bus, const char *path) {
	struct gsurf *g = wl_resource_get_user_data(r);
	(void)c;
	if (g->surface && *bus && *path)
		shell.cb(shell.data, g->surface, bus, path, NULL);
}

static void release(struct wl_client *c, struct wl_resource *r) {
	(void)c;
	wl_resource_destroy(r);
}

static const struct org_kde_kwin_appmenu_interface appmenu_impl = {
	.set_address = set_address,
	.release = release,
};

static void create_appmenu(struct wl_client *c, struct wl_resource *r,
		uint32_t id, struct wl_resource *surface) {
	surface_object(c, r, id, surface, &org_kde_kwin_appmenu_interface, &appmenu_impl);
}

static const struct org_kde_kwin_appmenu_manager_interface manager_impl = {
	.create = create_appmenu,
	.release = release,
};

static void bind_manager(struct wl_client *c, void *data, uint32_t version, uint32_t id) {
	struct wl_resource *r = wl_resource_create(c, &org_kde_kwin_appmenu_manager_interface, version, id);
	if (!r) {
		wl_client_post_no_memory(c);
		return;
	}
	wl_resource_set_implementation(r, &manager_impl, data, NULL);
}

void gtkshell_create(struct wl_display *display, gtkshell_menubar cb, void *data) {
	shell.cb = cb;
	shell.data = data;
	wl_global_create(display, &gtk_shell1_interface, 1, NULL, bind);
	wl_global_create(display, &org_kde_kwin_appmenu_manager_interface, 2, NULL, bind_manager);
}
