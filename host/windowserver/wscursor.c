/*
 * wscursor — see wscursor.h.
 *
 * A marker is a picture whose every pixel is the same, nearly clear
 * purple: alpha, red and blue are the pointer's number, green is 0. Being
 * all one value, it survives being scaled by the app; nobody draws such a
 * pointer, and it is as good as invisible should it ever be shown.
 *
 * Copyright (c) 2026 Techniix. MIT licence (see LICENSE).
 */
#define _GNU_SOURCE
#include "wscursor.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#define CELLS 16

/* The names of the cursor-shape protocol (CSS), each with the names X11
 * programs use for it. A pointer's number is its place here plus 1. */
static const char *const names[][8] = {
	{ "default", "left_ptr", "arrow", "top_left_arrow", "left-arrow" },
	{ "text", "xterm", "ibeam" },
	{ "vertical-text" },
	{ "pointer", "hand", "hand1", "hand2", "pointing_hand" },
	{ "help", "question_arrow", "whats_this", "left_ptr_help" },
	{ "context-menu" },
	{ "wait", "watch" },
	{ "progress", "left_ptr_watch", "half-busy" },
	{ "crosshair", "cross", "tcross", "cross_reverse", "diamond_cross" },
	{ "cell", "plus" },
	{ "grab", "openhand" },
	{ "grabbing", "closedhand", "dnd-none" },
	{ "move", "fleur", "size_all", "dnd-move" },
	{ "all-scroll" },
	{ "not-allowed", "crossed_circle", "forbidden", "circle" },
	{ "no-drop", "dnd-no-drop" },
	{ "copy", "dnd-copy" },
	{ "alias", "link", "dnd-link" },
	{ "ew-resize", "sb_h_double_arrow", "h_double_arrow", "size_hor" },
	{ "col-resize", "split_h" },
	{ "e-resize", "right_side" },
	{ "w-resize", "left_side" },
	{ "ns-resize", "sb_v_double_arrow", "v_double_arrow", "size_ver" },
	{ "row-resize", "split_v" },
	{ "n-resize", "top_side" },
	{ "s-resize", "bottom_side" },
	{ "nesw-resize", "fd_double_arrow", "size_bdiag" },
	{ "ne-resize", "top_right_corner" },
	{ "sw-resize", "bottom_left_corner" },
	{ "nwse-resize", "bd_double_arrow", "size_fdiag" },
	{ "nw-resize", "top_left_corner" },
	{ "se-resize", "bottom_right_corner" },
	{ "zoom-in" },
	{ "zoom-out" },
};
#define N_NAMES (int)(sizeof names / sizeof names[0])

static uint32_t marker(int number) {
	uint32_t n = (uint32_t)number;
	return n << 24 | n << 16 | n;
}

void wsc_describe(const uint32_t *px, int w, int h, int stride,
		double scale, double hot_x, double hot_y, char out[WSC_MAX]) {
	strcpy(out, "none");
	if (w <= 0 || h <= 0 || scale <= 0)
		return;

	int number = px[0] >> 24;
	if (number >= 1 && number <= N_NAMES && px[0] == marker(number)) {
		bool same = true;
		for (int y = 0; y < h && same; y++)
			for (int x = 0; x < w && same; x++)
				same = px[y * stride + x] == px[0];
		if (same) {
			strcpy(out, names[number - 1][0]);
			return;
		}
	}

	/* the part that is there; soft shadows do not count */
	int l = w, t = h, r = 0, b = 0;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
			if (px[y * stride + x] >> 24 >= 128) {
				if (x < l) l = x;
				if (x >= r) r = x + 1;
				if (y < t) t = y;
				if (y >= b) b = y + 1;
			}
	if (l >= r)
		return;
	/* one cell is one point, or more where the picture is too large */
	double cell = scale;
	int longest = r - l > b - t ? r - l : b - t;
	if (longest > cell * CELLS)
		cell = (double)longest / CELLS;

	double hx = floor((hot_x * scale - l) / cell);
	double hy = floor((hot_y * scale - t) / cell);
	hx = hx < 0 ? 0 : hx > CELLS - 1 ? CELLS - 1 : hx;
	hy = hy < 0 ? 0 : hy > CELLS - 1 ? CELLS - 1 : hy;
	int n = snprintf(out, WSC_MAX, "image %d %d ", (int)hx, (int)hy);

	for (int cy = 0; cy < CELLS; cy++)
		for (int cx = 0; cx < CELLS; cx++) {
			/* the average of what the cell covers */
			int x0 = l + (int)(cx * cell), x1 = l + (int)ceil((cx + 1) * cell);
			int y0 = t + (int)(cy * cell), y1 = t + (int)ceil((cy + 1) * cell);
			unsigned long a = 0, red = 0, green = 0, blue = 0, count = 0;
			for (int y = y0; y < y1; y++)
				for (int x = x0; x < x1; x++) {
					uint32_t p = y < h && x < w ? px[y * stride + x] : 0;
					a += p >> 24;
					red += p >> 16 & 255;
					green += p >> 8 & 255;
					blue += p & 255;
					count++;
				}
			if (!count || a / count < 128) {
				out[n++] = '.';
				continue;
			}
			/* premultiplied: divide by the alpha to get the colour */
			unsigned c[3] = { red * 255 / a, green * 255 / a, blue * 255 / a };
			for (int i = 0; i < 3; i++) {
				unsigned v = c[i] > 255 ? 255 : c[i];
				out[n++] = "0123456789abcdef"[(v * 15 + 127) / 255];
			}
		}
	out[n] = 0;
}

static void put32(FILE *f, uint32_t v) {
	for (int i = 0; i < 4; i++)
		fputc(v >> 8 * i & 255, f);
}

static bool make_dir(const char *path) {
	return mkdir(path, 0755) == 0 || errno == EEXIST;
}

/* One picture in the Xcursor file format (man 3 Xcursor). */
static bool write_marker(const char *path, int number) {
	enum { IMAGE = 0xfffd0002u, NOMINAL = 24 };
	FILE *f = fopen(path, "wb");
	if (!f)
		return false;
	fputs("Xcur", f);
	put32(f, 16);           /* header length */
	put32(f, 0x10000);      /* file version */
	put32(f, 1);            /* entries in the table of contents */
	put32(f, IMAGE);
	put32(f, NOMINAL);
	put32(f, 28);           /* where the picture starts */
	put32(f, 36);           /* its header's length */
	put32(f, IMAGE);
	put32(f, NOMINAL);
	put32(f, 1);
	put32(f, CELLS);
	put32(f, CELLS);
	put32(f, 0);            /* hot spot */
	put32(f, 0);
	put32(f, 0);            /* no animation */
	for (int i = 0; i < CELLS * CELLS; i++)
		put32(f, marker(number));
	bool ok = !ferror(f);
	return fclose(f) == 0 && ok;
}

bool wsc_write_theme(const char *dir) {
	char path[1024];
	if (!make_dir(dir))
		return false;
	snprintf(path, sizeof path, "%s/cursors", dir);
	if (!make_dir(path))
		return false;
	for (int i = 0; i < N_NAMES; i++)
		for (int k = 0; k < 8 && names[i][k]; k++) {
			snprintf(path, sizeof path, "%s/cursors/%s", dir, names[i][k]);
			if (!write_marker(path, i + 1))
				return false;
		}
	/* last: its presence says that the theme is complete */
	snprintf(path, sizeof path, "%s/index.theme", dir);
	FILE *f = fopen(path, "w");
	if (!f)
		return false;
	fputs("[Icon Theme]\nName=EncoreOS\n"
		"Comment=Markers that encore-ws shows as Mac OS's own pointers\n"
		"Inherits=Adwaita\n", f);
	return fclose(f) == 0;
}
