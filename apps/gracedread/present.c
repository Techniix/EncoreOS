/*
 * Grace & Dread: showing the map through a native surface (Encore/Surface.h).
 *
 * The map is drawn by the CPU (render.c, on every core) straight into
 * shared-memory Wayland buffers at the screen's real resolution, and
 * EncoreOS's window server composes them into the Mac window: no trip
 * through Mac OS and QuickDraw for the pixels, so the world moves at full
 * frame rate while Mac OS draws the window, its palette and its menus.
 * When there is no surface (not on EncoreOS, or no window server) main.c
 * falls back to EncoreDrawPixels.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#define _GNU_SOURCE
#include "present.h"

#include <Encore/Surface.h>
#include <wayland-client.h>

#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define BUFFERS 3

typedef struct {
    struct wl_buffer *buf;
    uint32_t *px;
    size_t size;
    int busy;
} Buffer;

struct Present {
    EncoreSurface *surf;
    struct wl_display *dpy;
    struct wl_shm *shm;
    int w, h;
    Buffer b[BUFFERS];
    int current;
};

static void global(void *data, struct wl_registry *r, uint32_t name, const char *iface, uint32_t version)
{
    Present *p = data;
    (void)version;
    if (!strcmp(iface, wl_shm_interface.name))
        p->shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
}

static void global_remove(void *data, struct wl_registry *r, uint32_t name)
{
    (void)data;
    (void)r;
    (void)name;
}

static const struct wl_registry_listener kRegistry = { global, global_remove };

static void released(void *data, struct wl_buffer *buf)
{
    Buffer *b = data;
    (void)buf;
    b->busy = 0;
}

static const struct wl_buffer_listener kBuffer = { released };

static void free_buffers(Present *p)
{
    for (int i = 0; i < BUFFERS; i++) {
        Buffer *b = &p->b[i];
        if (b->buf)
            wl_buffer_destroy(b->buf);
        if (b->px)
            munmap(b->px, b->size);
        memset(b, 0, sizeof *b);
    }
}

static int make_buffers(Present *p)
{
    size_t stride = (size_t)p->w * 4, size = stride * (size_t)p->h;
    free_buffers(p);
    for (int i = 0; i < BUFFERS; i++) {
        Buffer *b = &p->b[i];
        int fd = memfd_create("gracedread-map", MFD_CLOEXEC);
        struct wl_shm_pool *pool;
        if (fd < 0 || ftruncate(fd, (off_t)size) < 0) {
            if (fd >= 0) close(fd);
            return 0;
        }
        b->px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (b->px == MAP_FAILED) {
            b->px = NULL;
            close(fd);
            return 0;
        }
        b->size = size;
        pool = wl_shm_create_pool(p->shm, fd, (int32_t)size);
        b->buf = wl_shm_pool_create_buffer(pool, 0, p->w, p->h, (int32_t)stride, WL_SHM_FORMAT_XRGB8888);
        wl_buffer_add_listener(b->buf, &kBuffer, b);
        wl_shm_pool_destroy(pool);
        close(fd);
    }
    return 1;
}

Present *present_new(WindowPtr window, const Rect *area)
{
    Present *p = calloc(1, sizeof *p);
    struct wl_registry *reg;
    if (!p)
        return NULL;
    p->surf = EncoreNewSurface(window, area);
    if (!p->surf) {
        free(p);
        return NULL;
    }
    p->dpy = EncoreSurfaceDisplay(p->surf);
    reg = wl_display_get_registry(p->dpy);
    wl_registry_add_listener(reg, &kRegistry, p);
    wl_display_roundtrip(p->dpy);
    EncoreSurfaceGetSize(p->surf, &p->w, &p->h);
    if (!p->shm || p->w <= 0 || p->h <= 0 || !make_buffers(p)) {
        free_buffers(p);
        EncoreDisposeSurface(p->surf);
        free(p);
        return NULL;
    }
    return p;
}

void present_size(Present *p, int *w, int *h)
{
    *w = p->w;
    *h = p->h;
}

uint32_t *present_begin(Present *p)
{
    /* a buffer the window server has let go of; if none, wait for one */
    for (int tries = 0; tries < 100; tries++) {
        for (int i = 0; i < BUFFERS; i++)
            if (!p->b[i].busy) {
                p->current = i;
                return p->b[i].px;
            }
        if (wl_display_dispatch(p->dpy) < 0)
            break;
    }
    return NULL;
}

void present_end(Present *p)
{
    struct wl_surface *s = EncoreSurfaceWlSurface(p->surf);
    Buffer *b = &p->b[p->current];
    b->busy = 1;
    wl_surface_attach(s, b->buf, 0, 0);
    wl_surface_damage_buffer(s, 0, 0, p->w, p->h);
    wl_surface_commit(s);
    wl_display_flush(p->dpy);
}

int present_poll(Present *p)
{
    if (EncoreSurfacePoll(p->surf)) {
        int w, h;
        EncoreSurfaceGetSize(p->surf, &w, &h);
        if (w != p->w || h != p->h) {
            p->w = w;
            p->h = h;
            make_buffers(p);
            return 1;
        }
    }
    return 0;
}

void present_key(Present *p)
{
    EncoreSurfaceDrawKey(p->surf);
}

void present_moved(Present *p)
{
    EncoreSurfaceUpdate(p->surf, NULL);
}

void present_area(Present *p, const Rect *area)
{
    EncoreSurfaceUpdate(p->surf, area);
}
