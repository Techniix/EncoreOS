/*
 * EncoreOS native SDK: native surfaces (docs/native-sdk.md, section 8).
 *
 * A native surface is a rectangle of one of your Mac windows that you draw
 * with the PC's GPU (OpenGL ES, OpenGL or Vulkan through EGL or WSI on
 * Wayland), at the screen's real resolution. Mac OS keeps drawing
 * everything else: the window frame, controls, menus and other windows
 * over it, all exactly.
 *
 *   EncoreSurface *s = EncoreNewSurface(window, &area);
 *   struct wl_egl_window *ew = wl_egl_window_create(EncoreSurfaceWlSurface(s), w, h);
 *   ... eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, EncoreSurfaceDisplay(s), NULL) ...
 *
 * Link with the SDK's surface library: add_application(... SURFACE).
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef ENCORE_SURFACE_H
#define ENCORE_SURFACE_H

#include <Encore/Encore.h>

#ifdef __cplusplus
extern "C" {
#endif

struct wl_display;
struct wl_surface;
typedef struct EncoreSurface EncoreSurface;

/* A surface covering area (in the window's local coordinates). NULL when
   EncoreOS cannot give one (not on EncoreOS, or no GPU path): draw with
   QuickDraw or EncoreDrawPixels instead. */
EncoreSurface *EncoreNewSurface(WindowPtr window, const Rect *area);
void EncoreDisposeSurface(EncoreSurface *s);

/* The Wayland objects to create the GPU's surface from. */
struct wl_display *EncoreSurfaceDisplay(EncoreSurface *s);
struct wl_surface *EncoreSurfaceWlSurface(EncoreSurface *s);

/* The size to render at, in pixels (the area's Mac size times the
   screen's scale: 1.5 at 150% "Size of items"). */
void EncoreSurfaceGetSize(EncoreSurface *s, int *width, int *height);

/* Call after the window moved or was resized, or with a new area (NULL
   keeps it). Paints the area for the surface to show through. */
void EncoreSurfaceUpdate(EncoreSurface *s, const Rect *area);

/* Paint the area for the surface to show through: call it in your
   update event's drawing, between BeginUpdate and EndUpdate. */
void EncoreSurfaceDrawKey(EncoreSurface *s);

/* Handle EncoreOS's and Wayland's messages without waiting; call once a
   frame. Returns true when the size to render at changed. */
Boolean EncoreSurfacePoll(EncoreSurface *s);

#ifdef __cplusplus
}
#endif
#endif
