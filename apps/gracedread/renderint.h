/*
 * Grace & Dread: what the drawing files share (render.c, panview.c): pixel
 * arithmetic, clipping, shapes, text and Platinum's controls.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_RENDERINT_H
#define FW_RENDERINT_H

#include "render.h"
#include "art.h"
#include "sheets.h"

static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static inline uint32_t rgb(int r, int g, int b)
{
    return (uint32_t)(clampi(r, 0, 255) << 16 | clampi(g, 0, 255) << 8 | clampi(b, 0, 255));
}

static inline uint32_t mix(uint32_t a, uint32_t b, int t)          /* t/256 of b */
{
    int r = (int)((a >> 16) & 255) * (256 - t) + (int)((b >> 16) & 255) * t;
    int g = (int)((a >> 8) & 255) * (256 - t) + (int)((b >> 8) & 255) * t;
    int bl = (int)(a & 255) * (256 - t) + (int)(b & 255) * t;
    return (uint32_t)((r >> 8) << 16 | (g >> 8) << 8 | (bl >> 8));
}

static inline uint32_t add(uint32_t a, uint32_t b, int t)          /* light: a + b * t/256 */
{
    return rgb((int)((a >> 16) & 255) + (int)((b >> 16) & 255) * t / 256,
               (int)((a >> 8) & 255) + (int)((b >> 8) & 255) * t / 256,
               (int)(a & 255) + (int)(b & 255) * t / 256);
}

static inline uint32_t shade(uint32_t c, int d)
{
    return rgb((int)((c >> 16) & 255) + d, (int)((c >> 8) & 255) + d, (int)(c & 255) + d);
}

static inline uint32_t hash2(int x, int y, uint32_t s)
{
    return (uint32_t)fw_mix(((uint64_t)(uint32_t)x << 32) ^ (uint64_t)(uint32_t)y ^ ((uint64_t)s << 17));
}

/* a triangle wave 0..255 */
static inline int tri(int v) { v &= 511; return v < 256 ? v : 511 - v; }

/* -------------------------------------------------------------- clipping */

typedef struct {
    uint32_t *px;
    int stride, x0, y0, x1, y1;   /* the clip rectangle, in pixels */
} Canvas;

static inline void put(const Canvas *c, int x, int y, uint32_t col)
{
    if (x >= c->x0 && y >= c->y0 && x < c->x1 && y < c->y1)
        c->px[(size_t)y * (size_t)c->stride + x] = col;
}

static inline void blend(const Canvas *c, int x, int y, uint32_t col, int t)
{
    if (t > 0 && x >= c->x0 && y >= c->y0 && x < c->x1 && y < c->y1) {
        uint32_t *p = &c->px[(size_t)y * (size_t)c->stride + x];
        *p = mix(*p, col, t > 256 ? 256 : t);
    }
}

static inline void glow(const Canvas *c, int x, int y, uint32_t col, int t)
{
    if (t > 0 && x >= c->x0 && y >= c->y0 && x < c->x1 && y < c->y1) {
        uint32_t *p = &c->px[(size_t)y * (size_t)c->stride + x];
        *p = add(*p, col, t);
    }
}

/* light, per channel: 256 is as drawn */
static inline uint32_t litc(uint32_t c, const int *L)
{
    int r = (int)(c >> 16 & 255) * L[0] >> 8, g = (int)(c >> 8 & 255) * L[1] >> 8, b = (int)(c & 255) * L[2] >> 8;
    return (uint32_t)((r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b));
}

/* render.c */
void fill(const Canvas *c, int x, int y, int w, int h, uint32_t col);
void line(const Canvas *c, int x0, int y0, int x1, int y1, uint32_t col, int t, int lit);
void disc(const Canvas *c, int cx, int cy, int r, uint32_t col, int t, int lit);
void ring(const Canvas *c, int cx, int cy, int r, int width, uint32_t col, int t);
void text_c(const Canvas *c, int x, int y, const char *s, uint32_t col);
int text_wrap(const Canvas *c, int x, int y, int w, const char *s, uint32_t col);
void text_bold(const Canvas *c, int x, int y, const char *s, uint32_t col);
void text_sh(const Canvas *c, int x, int y, const char *s, uint32_t col);
void button(const Canvas *c, int x, int y, int w, int h, int down);
void bar(const Canvas *c, int x, int y, int w, int h, int val, int max, uint32_t col);
void well(const Canvas *c, int x, int y, int w, int h, uint32_t face);
void to_screen(const FwView *v, float tx, float ty, int ox, int oy, int *sx, int *sy);
void sprite_stamp(Stamp *s, const FwSprite *sp, uint32_t team, uint32_t god, int night, uint32_t frame);
void light_at(int X, int Y, int *out);
void fwr_colours(const FwWorld *w);

/* panview.c: letters (0 text, 1 bold, 2 heading, 3 title), y the top of the line */
int tx_w(int font, const char *s);
int tx_h(int font);
void tx(const Canvas *c, int font, int x, int y, const char *s, uint32_t col);
void tx_mid(const Canvas *c, int font, int x, int y, const char *s, uint32_t col);     /* centred on x */
int tx_wrap(const Canvas *c, int font, int x, int y, int w, const char *s, uint32_t col);  /* the height it took */
/* panview.c: the pantheon on the map */
/* a sheet sprite at num/den of its size, its top left at (x, y); L is the
   light (NULL: as drawn), alpha 0 to 255 */
extern _Thread_local int spr_snow;         /* how much snow lies on what is green in it, 0 to 256 */
void spr_draw(const Canvas *c, const FwSprite *sp, int x, int y, int num, int den, uint32_t team, uint32_t god, const int *L,
              int alpha);
void pv_ward(const FwWorld *w, const FwView *v, const Canvas *c, int ward, int sx, int sy, const int *L, uint32_t frame);
void pv_ground(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy, uint32_t frame);   /* the rifts' scars */
/* the n-th thing that stands about the rifts: 1 and where (in sixteenths of a
   tile), what and how large (16: as drawn); 0 nothing; -1 no more */
int pv_growth(const FwWorld *w, int n, int *tx16, int *ty16, const FwSprite **sp, int *size);
void pv_pointer(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy);
void pv_over_map(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy, uint32_t frame);
void pv_hud(const FwWorld *w, const FwView *v, const Canvas *c, uint32_t frame);
void pv_minimap(const FwWorld *w, const Canvas *c, int x, int y, int mw, int mh, uint32_t frame);
void pv_icon(const FwWorld *w, const FwView *v, uint32_t *px, int stride, int x, int y, int power, uint32_t frame);
int pv_tab(const FwWorld *w, int god, int deity, int *out);      /* the Pantheon tab's buttons */

/* render.c, for the tray (tray.c) */
uint32_t fwr_kingdom_colour(const FwKingdom *K);
void fwr_emblem(const Canvas *c, int x, int y, const FwWorld *w, int god, int s);
void fwr_banner(const Canvas *c, int x, int y, int fw, int fh, const FwKingdom *K, uint32_t frame);
int fwr_tab_powers(int tab, int *out);
/* a person standing at (x, y), each art pixel u wide */
void fwr_person(const Canvas *c, int x, int y, const FwWorld *w, const FwCreature *k, int u, uint32_t frame);
/* tray.c: the card of a town, on the map */
void tray_card(const FwWorld *w, const FwView *v, const Canvas *c, int town, int px, int py, uint32_t frame);

#endif
