/*
 * Firmament: drawing (render.c). Everything is drawn by code into the
 * program's own 32-bit pixels (0x00RRGGBB); main.c puts them in windows
 * with EncoreDrawPixels.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_RENDER_H
#define FW_RENDER_H

#include "sim.h"

/* overlays on the map */
enum { OV_NONE, OV_KINGDOMS, OV_FAITH, OV_PLAGUE, OV_COUNT };

typedef struct {
    int x, y, w, h;          /* the map's place in the pixels */
    int cam_x, cam_y;        /* the tile at its top left */
    int zoom;                /* pixels a tile, 1-8 */
    int overlay;             /* OV_* */
    int god;                 /* whose eyes: the faith overlay and the HUD */
    int minimap;             /* draw the minimap in the corner */
    int threads;             /* cores to draw with */
    int no_night;            /* always day */
} FwView;

/* a day and a night, in ticks */
#define FW_DAY 1200

/* the colour each god shows as (banners of faith, its name in texts) */
extern const uint32_t fw_god_colour[FW_MAX_GODS];

/* the map: land, buildings, creatures, particles, overlay, minimap */
void fw_render_map(const FwWorld *w, const FwView *v, uint32_t *px, int stride, uint32_t frame);
/* the effects of the tick just run (w->fx) become particles; call after
   every tick, before w->nfx is cleared */
void fw_render_take_fx(const FwWorld *w);
/* the minimap's rectangle in the pixels, and the tile under a point on it */
void fw_minimap_rect(const FwView *v, int *x, int *y, int *w, int *h);
int fw_minimap_hit(const FwWorld *w, const FwView *v, int px, int py, int *tx, int *ty);

/* --- the powers palette (a column at the left of the window) --- */

#define FW_TOOLBAR_W 140
#define FW_BUTTON 32
#define FW_BRUSH 22
enum { TAB_LAND, TAB_WEATHER, TAB_LIFE, TAB_CREATURES, TAB_WILDS, TAB_MONSTERS, TAB_DIVINE, TAB_COUNT };
extern const char *const fw_tab_names[TAB_COUNT];
int fw_tab_of(int power);

typedef struct {
    int tab, power, brush;
    int hover;               /* the power under the mouse, -1 none */
} FwPalette;

void fw_render_toolbar(const FwWorld *w, const FwView *v, const FwPalette *p, uint32_t *px, int stride,
                       int height, uint32_t frame);
/* 1 a power, 2 a brush, 3 a tab, 4 the faith panel (opens Evolution); 0 nothing */
int fw_toolbar_hit(const FwPalette *p, int height, int x, int y, int *power, int *brush, int *tab);

/* a power's icon, 24x24, at (x, y) */
void fw_draw_icon(uint32_t *px, int stride, int x, int y, int power);

/* --- the Evolution window: seven families, three tiers, two branches --- */

#define FW_EVO_W 612
#define FW_EVO_H 400
void fw_render_evolution(const FwWorld *w, int god, int hover_fam, int hover_tier, int hover_branch,
                         uint32_t *px, int stride, uint32_t frame);
/* the card under a point: 1 and family, tier (1-3), branch (0-1); 0 none */
int fw_evolution_hit(int x, int y, int *fam, int *tier, int *branch);

/* a small text renderer (a 5x7 pixel font) for drawing into pixels */
void fw_text(uint32_t *px, int stride, int x, int y, const char *s, uint32_t colour);
int fw_text_width(const char *s);

#endif
