/*
 * wscursor — Linux apps' mouse pointers for Mac OS.
 *
 * Copyright (c) 2026 Techniix. MIT licence (see LICENSE).
 */
#ifndef WSCURSOR_H
#define WSCURSOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The longest description wsc_describe writes, with its NUL. */
#define WSC_MAX 800

/* Describes a pointer picture for the "cursor" event. pixels: ARGB8888,
 * premultiplied, w x h with stride in pixels; scale: picture pixels per
 * Mac point; the hot spot in points. Writes one of
 *   NAME                the picture is one of our own theme's markers
 *   none                nothing in it is visible
 *   image HX HY PIXELS  16 x 16 points, row by row: "." for a clear pixel,
 *                       otherwise three hexadecimal digits (red, green,
 *                       blue). A larger picture is made smaller. */
void wsc_describe(const uint32_t *pixels, int w, int h, int stride,
	double scale, double hot_x, double hot_y, char out[WSC_MAX]);

/* Writes a pointer theme into dir (created; the parent must exist). Its
 * pictures are markers that wsc_describe knows, so apps that ask for a
 * standard pointer by name but send a picture (X11 apps, older toolkits)
 * get Mac OS's own. */
bool wsc_write_theme(const char *dir);

#endif
