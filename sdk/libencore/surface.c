/*
 * libencore: native surfaces (Encore/Surface.h, docs/native-sdk.md
 * section 8, docs/design/native-apps.md "Native surfaces").
 *
 * The program draws into a Wayland toplevel of its own on encore-ws,
 * EncoreOS's window server for Linux apps, with any GPU API. Its app id is
 * "encoreos.native.TOKEN", and the program claims TOKEN on encore-ws's
 * native socket, so the window gets no Mac proxy of its own; instead the
 * program places it over an area of its own Mac window (place/configure,
 * in Mac points) and paints that area with the key colour. macrt, which
 * presents the Mac screen, shows the window's pixels wherever the key
 * colour is (ui/sdl2-ws.c), so Mac OS's windows, menus and drags cover
 * it exactly. The surface shows only; input stays with the Mac window.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "Encore/Surface.h"

#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"
#include "viewporter-client-protocol.h"

/* the key: Mac RGB 0x0202 0xFDFD 0x0303 (macrt ui/sdl2-ws.c, WS_KEY) */
static const RGBColor kKey = { 0x0202, 0xFDFD, 0x0303 };

struct EncoreSurface {
    WindowPtr window;
    Rect area;                       /* local coordinates */
    struct wl_display *display;
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    struct xdg_wm_base *wm;
    struct wp_viewporter *viewporter;
    struct wl_surface *surface;
    struct xdg_surface *xsurface;
    struct xdg_toplevel *toplevel;
    struct wp_viewport *viewport;
    int ctl;                         /* encore-ws's native socket */
    char in[2048];
    size_t inlen;
    unsigned id;                     /* encore-ws's window number, once mapped */
    double scale;
    int px_w, px_h;                  /* size to render at */
    Boolean changed;
    char token[40];
    int claim;                       /* 1 claimed, -1 refused, 0 no answer yet */
};

static void send_line(EncoreSurface *s, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

static void send_line(EncoreSurface *s, const char *fmt, ...)
{
    char line[256];
    va_list ap;
    int n;
    if (s->ctl < 0)
        return;
    va_start(ap, fmt);
    n = vsnprintf(line, sizeof line - 1, fmt, ap);
    va_end(ap);
    if (n < 0 || n >= (int)sizeof line - 1)
        return;
    line[n++] = '\n';
    if (send(s->ctl, line, (size_t)n, MSG_NOSIGNAL) != n)
        fprintf(stderr, "libencore: the window server did not take a command\n");
}

/* --- Wayland --- */

static void wm_ping(void *data, struct xdg_wm_base *wm, uint32_t serial)
{
    (void)data;
    xdg_wm_base_pong(wm, serial);
}

static const struct xdg_wm_base_listener wm_listener = { wm_ping };

static void reg_global(void *data, struct wl_registry *r, uint32_t name, const char *iface,
                       uint32_t version)
{
    EncoreSurface *s = data;
    if (!strcmp(iface, wl_compositor_interface.name))
        s->compositor = wl_registry_bind(r, name, &wl_compositor_interface, version < 4 ? version : 4);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) {
        s->wm = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
        xdg_wm_base_add_listener(s->wm, &wm_listener, s);
    } else if (!strcmp(iface, wp_viewporter_interface.name))
        s->viewporter = wl_registry_bind(r, name, &wp_viewporter_interface, 1);
}

static void reg_remove(void *data, struct wl_registry *r, uint32_t name)
{
    (void)data; (void)r; (void)name;
}

static const struct wl_registry_listener reg_listener = { reg_global, reg_remove };

static void xs_configure(void *data, struct xdg_surface *xs, uint32_t serial)
{
    (void)data;
    xdg_surface_ack_configure(xs, serial);
}

static const struct xdg_surface_listener xs_listener = { xs_configure };

static void tl_configure(void *data, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *states)
{
    (void)data; (void)t; (void)w; (void)h; (void)states;
    /* the size is ours to choose: the area's, from EncoreSurfaceUpdate */
}

static void tl_close(void *data, struct xdg_toplevel *t)
{
    (void)data; (void)t;     /* the Mac window's close box closes it, not this */
}

static const struct xdg_toplevel_listener tl_listener = { tl_configure, tl_close };

/* --- sizes and places --- */

static void resize(EncoreSurface *s)
{
    int w = s->area.right - s->area.left, h = s->area.bottom - s->area.top;
    int pw = (int)(w * s->scale + 0.5), ph = (int)(h * s->scale + 0.5);
    if (w <= 0 || h <= 0)
        return;
    if (s->viewport)
        wp_viewport_set_destination(s->viewport, w, h);
    else if (s->scale >= 2)
        wl_surface_set_buffer_scale(s->surface, (int)s->scale);
    if (pw != s->px_w || ph != s->px_h) {
        s->px_w = pw;
        s->px_h = ph;
        s->changed = true;
    }
}

static void place(EncoreSurface *s)
{
    GrafPtr old;
    Point pt;
    if (!s->id)
        return;                      /* not shown yet: placed when it is */
    GetPort(&old);
    SetPortWindowPort(s->window);
    pt.h = s->area.left;
    pt.v = s->area.top;
    LocalToGlobal(&pt);
    SetPort(old);
    send_line(s, "place %u %d %d", s->id, pt.h, pt.v);
    send_line(s, "configure %u %d %d", s->id, s->area.right - s->area.left,
              s->area.bottom - s->area.top);
}

static void line_in(EncoreSurface *s, char *line)
{
    unsigned id;
    double sc;
    if (!strncmp(line, "claimed", 7)) {
        s->claim = 1;
    } else if (!strncmp(line, "taken", 5)) {
        s->claim = -1;
    } else if (sscanf(line, "scale %lf", &sc) == 1 && sc >= 0.5 && sc <= 4) {
        if (sc != s->scale) {
            s->scale = sc;
            resize(s);
        }
    } else if (sscanf(line, "new %u", &id) == 1 && strstr(line, "toplevel")) {
        s->id = id;
        place(s);
    } else if (sscanf(line, "size %u", &id) == 1 && !s->id) {
        s->id = id;                  /* claimed after it was shown */
        place(s);
    } else if (sscanf(line, "gone %u", &id) == 1 && id == s->id) {
        s->id = 0;
    }
}

static void read_ctl(EncoreSurface *s, int wait_ms)
{
    struct pollfd p = { s->ctl, POLLIN, 0 };
    while (s->ctl >= 0 && poll(&p, 1, wait_ms) > 0) {
        ssize_t n = recv(s->ctl, s->in + s->inlen, sizeof s->in - 1 - s->inlen, MSG_DONTWAIT);
        char *start, *nl;
        if (n <= 0) {
            if (n < 0 && (errno == EAGAIN || errno == EINTR))
                break;
            close(s->ctl);
            s->ctl = -1;
            break;
        }
        s->inlen += (size_t)n;
        s->in[s->inlen] = 0;
        start = s->in;
        while ((nl = strchr(start, '\n'))) {
            *nl = 0;
            line_in(s, start);
            start = nl + 1;
        }
        s->inlen -= (size_t)(start - s->in);
        memmove(s->in, start, s->inlen);
        if (s->inlen == sizeof s->in - 1)
            s->inlen = 0;
        wait_ms = 0;
    }
}

/* --- the API --- */

EncoreSurface *EncoreNewSurface(WindowPtr window, const Rect *area)
{
    static unsigned count;
    EncoreSurface *s = calloc(1, sizeof *s);
    const char *path = getenv("ENCORE_WS_NATIVE");
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    char app[64];

    if (!s)
        return NULL;
    s->window = window;
    s->area = *area;
    s->scale = 1;
    s->ctl = -1;
    if (!path)
        path = "/run/encoreos-linux/native.sock";
    s->display = wl_display_connect(NULL);
    if (!s->display || strlen(path) >= sizeof a.sun_path) {
        fprintf(stderr, "libencore: no window server for a native surface (WAYLAND_DISPLAY)\n");
        goto fail;
    }
    s->ctl = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    strcpy(a.sun_path, path);
    if (s->ctl < 0 || connect(s->ctl, (struct sockaddr *)&a, sizeof a) < 0) {
        fprintf(stderr, "libencore: no native-surface socket at %s\n", path);
        goto fail;
    }
    /* a token nobody can guess (in the sandbox every program is pid 2):
       128 random bits, and encore-ws says whether the claim was taken */
    {
        unsigned char r[16];
        (void)count;
        if (getrandom(r, sizeof r, 0) != (ssize_t)sizeof r) {
            fprintf(stderr, "libencore: no random numbers for a native surface\n");
            goto fail;
        }
        for (int i = 0; i < 16; i++)
            snprintf(s->token + 2 * i, 3, "%02x", r[i]);
    }
    send_line(s, "claim %s", s->token);
    read_ctl(s, 500);                /* hello, the scale and the answer */
    if (s->claim != 1) {
        fprintf(stderr, "libencore: the window server did not give this program a surface\n");
        goto fail;
    }

    s->registry = wl_display_get_registry(s->display);
    wl_registry_add_listener(s->registry, &reg_listener, s);
    wl_display_roundtrip(s->display);
    if (!s->compositor || !s->wm) {
        fprintf(stderr, "libencore: the window server lacks wl_compositor or xdg_wm_base\n");
        goto fail;
    }
    s->surface = wl_compositor_create_surface(s->compositor);
    s->xsurface = xdg_wm_base_get_xdg_surface(s->wm, s->surface);
    xdg_surface_add_listener(s->xsurface, &xs_listener, s);
    s->toplevel = xdg_surface_get_toplevel(s->xsurface);
    xdg_toplevel_add_listener(s->toplevel, &tl_listener, s);
    snprintf(app, sizeof app, "encoreos.native.%s", s->token);
    xdg_toplevel_set_app_id(s->toplevel, app);
    if (s->viewporter)
        s->viewport = wp_viewporter_get_viewport(s->viewporter, s->surface);
    resize(s);
    wl_surface_commit(s->surface);
    wl_display_roundtrip(s->display);
    EncoreSurfaceDrawKey(s);
    return s;
fail:
    EncoreDisposeSurface(s);
    return NULL;
}

void EncoreDisposeSurface(EncoreSurface *s)
{
    if (!s)
        return;
    if (s->viewport) wp_viewport_destroy(s->viewport);
    if (s->toplevel) xdg_toplevel_destroy(s->toplevel);
    if (s->xsurface) xdg_surface_destroy(s->xsurface);
    if (s->surface) wl_surface_destroy(s->surface);
    if (s->viewporter) wp_viewporter_destroy(s->viewporter);
    if (s->wm) xdg_wm_base_destroy(s->wm);
    if (s->compositor) wl_compositor_destroy(s->compositor);
    if (s->registry) wl_registry_destroy(s->registry);
    if (s->display) {
        wl_display_flush(s->display);
        wl_display_disconnect(s->display);
    }
    if (s->ctl >= 0)
        close(s->ctl);
    free(s);
}

struct wl_display *EncoreSurfaceDisplay(EncoreSurface *s) { return s->display; }
struct wl_surface *EncoreSurfaceWlSurface(EncoreSurface *s) { return s->surface; }

void EncoreSurfaceGetSize(EncoreSurface *s, int *width, int *height)
{
    *width = s->px_w;
    *height = s->px_h;
}

void EncoreSurfaceDrawKey(EncoreSurface *s)
{
    GrafPtr old;
    RGBColor fore;
    GetPort(&old);
    SetPortWindowPort(s->window);
    GetForeColor(&fore);
    RGBForeColor((RGBColor *)&kKey);
    PaintRect(&s->area);
    RGBForeColor(&fore);                 /* the program's colour again */
    SetPort(old);
}

void EncoreSurfaceUpdate(EncoreSurface *s, const Rect *area)
{
    if (area)
        s->area = *area;
    resize(s);
    wl_surface_commit(s->surface);
    wl_display_flush(s->display);
    place(s);
    EncoreSurfaceDrawKey(s);
}

Boolean EncoreSurfacePoll(EncoreSurface *s)
{
    Boolean c;
    read_ctl(s, 0);
    wl_display_dispatch_pending(s->display);
    wl_display_flush(s->display);
    if (wl_display_prepare_read(s->display) == 0) {
        struct pollfd p = { wl_display_get_fd(s->display), POLLIN, 0 };
        if (poll(&p, 1, 0) > 0)
            wl_display_read_events(s->display);
        else
            wl_display_cancel_read(s->display);
        wl_display_dispatch_pending(s->display);
    }
    c = s->changed;
    s->changed = false;
    return c;
}
