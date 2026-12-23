/*
 * Firmament: drawing the world, its creatures and their effects, the
 * powers palette and the Evolution window into the program's own pixels
 * (32-bit 0x00RRGGBB), which main.c puts in windows with EncoreDrawPixels.
 *
 * All the art is drawn here, by code: EncoreOS's own, MIT
 * (docs/design/firmament.md). The land is drawn in bands on every core;
 * the particles (sparks, smoke, rain, bolts, explosions, faith rising from
 * villages) live only here, made from the effects each tick reports
 * (w->fx), so they never touch the simulation and network games stay in
 * step.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "renderint.h"
#include <stdint.h>

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

uint32_t fw_god_colour[FW_MAX_GODS] = {
    0xf0c030, 0x3c8cf0, 0xe0303c, 0x40c050, 0xa050e0, 0xf0f0f0, 0xf08c28, 0x708090,
};

/* a god with a name of its own shows in that god's colour */
void fwr_colours(const FwWorld *w)
{
    static const uint32_t plain[FW_MAX_GODS] = {
        0xf0c030, 0x3c8cf0, 0xe0303c, 0x40c050, 0xa050e0, 0xf0f0f0, 0xf08c28, 0x708090,
    };
    static const uint32_t own[D_COUNT] = { 0, 0x3ca0f0, 0xa08cff, 0xc89058, 0x60c848, 0xff7428, 0xa850d8, 0xffd040, 0xf05ca8, 0xf0f0f0 };
    for (int g = 0; g < FW_MAX_GODS; g++) {
        int d = w->pan.god[g].deity;
        fw_god_colour[g] = d && d < D_COUNT ? own[d] : plain[g];
    }
}

void fill(const Canvas *c, int x, int y, int w, int h, uint32_t col)
{
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++)
            put(c, xx, yy, col);
}

void line(const Canvas *c, int x0, int y0, int x1, int y1, uint32_t col, int t, int lit)
{
    int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (int n = 0; n < 4000; n++) {
        int e2;
        if (lit) glow(c, x0, y0, col, t); else blend(c, x0, y0, col, t);
        if (x0 == x1 && y0 == y1)
            break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void disc(const Canvas *c, int cx, int cy, int r, uint32_t col, int t, int lit)
{
    if (r > 200) r = 200;
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++) {
            int d2 = dx * dx + dy * dy;
            if (d2 <= r * r) {
                int a = lit ? t * (r * r - d2 + 1) / (r * r + 1) : t;
                if (lit) glow(c, cx + dx, cy + dy, col, a); else blend(c, cx + dx, cy + dy, col, a);
            }
        }
}

void ring(const Canvas *c, int cx, int cy, int r, int width, uint32_t col, int t)
{
    if (r > 600) r = 600;
    for (int dy = -r - width; dy <= r + width; dy++) {
        int y = cy + dy;
        if (y < c->y0 || y >= c->y1)
            continue;
        for (int dx = -r - width; dx <= r + width; dx++) {
            int d = (int)sqrtf((float)(dx * dx + dy * dy));
            if (d >= r - width && d <= r + width)
                glow(c, cx + dx, y, col, t * (width + 1 - abs(d - r)) / (width + 1));
        }
    }
}

/* ------------------------------------------------------------------- font */

/* 5x7, columns, bit 0 at the top (printable ASCII) */
static const uint8_t kFont[95][5] = {
    {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x14,0x7F,0x14},
    {0x24,0x2A,0x7F,0x2A,0x12},{0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},
    {0x00,0x1C,0x22,0x41,0x00},{0x00,0x41,0x22,0x1C,0x00},{0x08,0x2A,0x1C,0x2A,0x08},{0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},
    {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},
    {0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1E},{0x00,0x36,0x36,0x00,0x00},{0x00,0x56,0x36,0x00,0x00},
    {0x00,0x08,0x14,0x22,0x41},{0x14,0x14,0x14,0x14,0x14},{0x41,0x22,0x14,0x08,0x00},{0x02,0x01,0x51,0x09,0x06},
    {0x32,0x49,0x79,0x41,0x3E},{0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x01,0x01},{0x3E,0x41,0x41,0x51,0x32},
    {0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},
    {0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x04,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},
    {0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x7F,0x20,0x18,0x20,0x7F},
    {0x63,0x14,0x08,0x14,0x63},{0x03,0x04,0x78,0x04,0x03},{0x61,0x51,0x49,0x45,0x43},{0x00,0x00,0x7F,0x41,0x41},
    {0x02,0x04,0x08,0x10,0x20},{0x41,0x41,0x7F,0x00,0x00},{0x04,0x02,0x01,0x02,0x04},{0x40,0x40,0x40,0x40,0x40},
    {0x00,0x01,0x02,0x04,0x00},{0x20,0x54,0x54,0x54,0x78},{0x7F,0x48,0x44,0x44,0x38},{0x38,0x44,0x44,0x44,0x20},
    {0x38,0x44,0x44,0x48,0x7F},{0x38,0x54,0x54,0x54,0x18},{0x08,0x7E,0x09,0x01,0x02},{0x08,0x14,0x54,0x54,0x3C},
    {0x7F,0x08,0x04,0x04,0x78},{0x00,0x44,0x7D,0x40,0x00},{0x20,0x40,0x44,0x3D,0x00},{0x00,0x7F,0x10,0x28,0x44},
    {0x00,0x41,0x7F,0x40,0x00},{0x7C,0x04,0x18,0x04,0x78},{0x7C,0x08,0x04,0x04,0x78},{0x38,0x44,0x44,0x44,0x38},
    {0x7C,0x14,0x14,0x14,0x08},{0x08,0x14,0x14,0x18,0x7C},{0x7C,0x08,0x04,0x04,0x08},{0x48,0x54,0x54,0x54,0x20},
    {0x04,0x3F,0x44,0x40,0x20},{0x3C,0x40,0x40,0x20,0x7C},{0x1C,0x20,0x40,0x20,0x1C},{0x3C,0x40,0x30,0x40,0x3C},
    {0x44,0x28,0x10,0x28,0x44},{0x0C,0x50,0x50,0x50,0x3C},{0x44,0x64,0x54,0x4C,0x44},{0x00,0x08,0x36,0x41,0x00},
    {0x00,0x00,0x7F,0x00,0x00},{0x00,0x41,0x36,0x08,0x00},{0x08,0x04,0x08,0x10,0x08},
};

int fw_text_width(const char *s)
{
    return (int)strlen(s) * 6;
}

void text_c(const Canvas *c, int x, int y, const char *s, uint32_t col)
{
    for (; *s; s++, x += 6) {
        int ch = (unsigned char)*s;
        if (ch < 32 || ch > 126)
            ch = '?';
        for (int cx = 0; cx < 5; cx++)
            for (int cy = 0; cy < 7; cy++)
                if (kFont[ch - 32][cx] >> cy & 1)
                    put(c, x + cx, y + cy, col);
    }
}

void fw_text(uint32_t *px, int stride, int x, int y, const char *s, uint32_t colour)
{
    Canvas c = { px, stride, 0, 0, 1 << 20, 1 << 20 };
    text_c(&c, x, y, s, colour);
}

/* text in a box, broken at spaces; returns the lines used */
int text_wrap(const Canvas *c, int x, int y, int w, const char *s, uint32_t col)
{
    char ln[128];
    int lines = 0, per = w / 6;
    while (*s) {
        int n = (int)strlen(s), cut = n;
        if (n > per) {
            cut = per;
            while (cut > 0 && s[cut] != ' ')
                cut--;
            if (!cut) cut = per;
        }
        if (cut > 127) cut = 127;
        memcpy(ln, s, (size_t)cut);
        ln[cut] = 0;
        text_c(c, x, y + lines * 9, ln, col);
        lines++;
        s += cut;
        while (*s == ' ') s++;
    }
    return lines;
}

/* ---------------------------------------------------------------- stamps */


/* a stamp onto the canvas, its foot at (fx, fy), u pixels a stamp pixel;
   flip faces it left; alpha 255 is solid */
static void blit(const Canvas *c, const Stamp *s, int fx, int fy, int u, int flip, const int *L, uint32_t tint,
                 int tint_t, int flash, int alpha)
{
    for (int y = s->y0; y <= s->y1; y++)
        for (int x = s->x0; x <= s->x1; x++) {
            int a = s->a[y][x], px, py;
            uint32_t col;
            if (!a)
                continue;
            col = s->col[y][x];
            if (tint_t) col = mix(col, tint, tint_t);
            if (flash) col = mix(col, 0xffffff, 170);
            if (!s->emit[y][x] && L) col = litc(col, L);
            px = fx + (flip ? s->fx - x : x - s->fx) * u - u / 2;
            py = fy - (s->fy - y) * u - u + 1;
            a = a * alpha / 255;
            for (int yy = 0; yy < u; yy++)
                for (int xx = 0; xx < u; xx++) {
                    if (a >= 250) put(c, px + xx, py + yy, col);
                    else blend(c, px + xx, py + yy, col, a);
                }
        }
}

/* ------------------------------------------------------------- particles */

enum { PT_SPARK, PT_SMOKE, PT_BLOOD, PT_DUST, PT_DROP, PT_ACID, PT_MOTE, PT_EMBER, PT_RING, PT_BOLT, PT_BEAM,
       PT_CLOUD, PT_PRAYER, PT_SNOW };

typedef struct {
    float x, y, vx, vy, z, vz;    /* tiles; z is height above the ground, in tiles */
    float life, max;
    float x2, y2;                 /* lines: the other end */
    uint32_t col;
    uint8_t type, size;
} Particle;

#define MAX_PARTICLES 16384
static Particle gP[MAX_PARTICLES];
static int gNP;
static float gShake;              /* screen shake, in pixels */
static float gFlash;              /* full-screen flash, 0-1 */
static uint32_t gSeed = 1;

static float frand(void)
{
    gSeed = gSeed * 1664525u + 1013904223u;
    return (float)(gSeed >> 8) / 16777216.0f;
}

static Particle *spawn(int type, float x, float y, float life, uint32_t col)
{
    Particle *p;
    if (gNP >= MAX_PARTICLES)
        return NULL;
    p = &gP[gNP++];
    memset(p, 0, sizeof *p);
    p->type = (uint8_t)type;
    p->x = x;
    p->y = y;
    p->life = p->max = life;
    p->col = col;
    p->size = 1;
    return p;
}

static void burst(int type, float x, float y, int n, float speed, float up, float life, uint32_t col)
{
    for (int i = 0; i < n; i++) {
        Particle *p = spawn(type, x + frand() - 0.5f, y + frand() - 0.5f, life * (0.6f + frand() * 0.8f), col);
        float a = frand() * 6.2832f, s = speed * (0.3f + frand());
        if (!p)
            return;
        p->vx = cosf(a) * s;
        p->vy = sinf(a) * s * 0.6f;
        p->vz = up * (0.5f + frand());
    }
}

static void falling(int type, float x, float y, int n, float spread, uint32_t col)
{
    for (int k = 0; k < n; k++) {
        Particle *p = spawn(type, x + (frand() - 0.5f) * spread, y + (frand() - 0.5f) * spread, 30, col);
        if (p) {
            p->z = 8 + frand() * 6;
            p->vz = -0.5f;
            p->vx = 0.05f;
        }
    }
}

void fw_render_take_fx(const FwWorld *w)
{
    fwr_colours(w);
    fw_render_events(w);
    for (int i = 0; i < w->nfx; i++) {
        const FwFx *f = &w->fx[i];
        float x = f->x + 0.5f, y = f->y + 0.5f;
        Particle *p;
        switch (f->type) {
        case FX_BOOM:
            burst(PT_EMBER, x, y, 30 + f->size * 12, 0.25f + f->size * 0.04f, 0.6f, 40, 0xffa030);
            burst(PT_SMOKE, x, y, 10 + f->size * 6, 0.05f, 0.08f, 90, 0x505050);
            if ((p = spawn(PT_RING, x, y, 18, 0xffd080))) p->size = f->size;
            gShake += f->size;
            break;
        case FX_FLASH:
            if (gFlash < 0.5f + f->size * 0.12f) gFlash = 0.5f + f->size * 0.12f;
            break;
        case FX_SPLASH:
            burst(PT_DROP, x, y, 12, 0.1f, 0.4f, 20, 0x80b0f0);
            break;
        case FX_SMOKE:
            burst(PT_SMOKE, x, y, 8 + f->size * 6, 0.04f, 0.1f, 120, 0x403c3c);
            break;
        case FX_SPARK:
            if (f->x2 || f->y2) {
                if ((p = spawn(PT_BEAM, x, y, 8, 0xffe080))) { p->x2 = f->x2 + 0.5f; p->y2 = f->y2 + 0.5f; }
            } else {
                burst(PT_SPARK, x, y, 8, 0.15f, 0.3f, 16, 0xfff0a0);
            }
            break;
        case FX_BLOOD:
            burst(PT_BLOOD, x, y, 4 + f->size * 3, 0.08f, 0.25f, 20, 0xa01010);
            break;
        case FX_DUST:
            burst(PT_DUST, x, y, 8 + f->size * 5, 0.12f, 0.1f, 40, 0xb0a080);
            break;
        case FX_BOLT:
            if ((p = spawn(PT_BOLT, x, y, 10, 0xe8f0ff))) {
                p->x2 = f->x2 ? f->x2 + 0.5f : x + (frand() - 0.5f) * 6;
                p->y2 = f->y2 ? f->y2 + 0.5f : y - 40;
                p->size = (uint8_t)(frand() * 255);
            }
            burst(PT_SPARK, x, y, 14, 0.2f, 0.4f, 14, 0xd0e0ff);
            break;
        case FX_HEAL:
            burst(PT_MOTE, x, y, 10 + f->size * 8, 0.04f + f->size * 0.03f, 0.05f, 50, 0xfff0a0);
            break;
        case FX_SUNFALL:
            if ((p = spawn(PT_RING, x, y, 60, 0xfff0c0))) p->size = f->size;
            burst(PT_EMBER, x, y, 400, 1.0f, 1.2f, 80, 0xffc060);
            burst(PT_CLOUD, x, y, 120, 0.05f, 0.45f, 300, 0x8a7060);
            gShake += 40;
            break;
        case FX_QUAKE:
            gShake += 6 + f->size;
            burst(PT_DUST, x, y, 30 + f->size * 4, 0.1f + f->size * 0.03f, 0.05f, 50, 0xa09070);
            break;
        case FX_ACID:
            falling(PT_ACID, x, y, 6 + f->size * 3, f->size * 2.0f, 0x90e040);
            break;
        case FX_RAIN:
            falling(PT_DROP, x, y, 6 + f->size * 3, f->size * 2.0f, 0xa0c0ff);
            break;
        case FX_BREATH:
            for (int k = 0; k < 24; k++) {
                float t = frand();
                if ((p = spawn(PT_EMBER, x + (f->x2 + 0.5f - x) * t, y + (f->y2 + 0.5f - y) * t, 14 + frand() * 10,
                               0xff8020))) {
                    p->z = 1.5f * (1 - t);
                    p->vx = (frand() - 0.5f) * 0.1f;
                    p->vy = (frand() - 0.5f) * 0.1f;
                    p->vz = 0.05f;
                }
            }
            break;
        case FX_BEAM:
            if ((p = spawn(PT_BEAM, x, y, 10, 0x60ff80))) { p->x2 = f->x2 + 0.5f; p->y2 = f->y2 + 0.5f; p->z = 3; }
            break;
        case FX_MAGIC:
            burst(PT_MOTE, x, y, 12 + f->size * 6, 0.05f + f->size * 0.03f, 0.08f, 40, 0xc0a0ff);
            break;
        case FX_PRAYER:
            for (int k = 0; k < 6; k++)
                if ((p = spawn(PT_PRAYER, x + (frand() - 0.5f) * 0.6f, y, 70, 0xfff0b0))) p->vz = 0.06f + frand() * 0.04f;
            break;
        case FX_FAITH: {
            uint32_t gc = fw_god_colour[f->x2 % FW_MAX_GODS];
            for (int k = 0; k < 10 + f->size * 10; k++)
                if ((p = spawn(PT_MOTE, x + (frand() - 0.5f) * 3, y + (frand() - 0.5f) * 3, 60 + frand() * 40, gc)))
                    p->vz = 0.08f + frand() * 0.06f;
            if (f->size >= 4 && (p = spawn(PT_RING, x, y, 30, gc))) p->size = 4;
            break;
        }
        case FX_DREAD:
            if ((p = spawn(PT_RING, x, y, 20, 0xc02020))) p->size = 3;
            break;
        case FX_EVOLVE: {
            uint32_t gc = fw_god_colour[f->y2 % FW_MAX_GODS];
            if ((p = spawn(PT_RING, x, y, 45, gc))) p->size = f->size > 40 ? 40 : f->size;
            burst(PT_MOTE, x, y, 80, 0.4f, 0.2f, 60, gc);
            break;
        }
        }
    }
}

static void step_particles(void)
{
    int n = 0;
    for (int i = 0; i < gNP; i++) {
        Particle *p = &gP[i];
        p->life -= 1;
        if (p->life <= 0)
            continue;
        p->x += p->vx;
        p->y += p->vy;
        p->z += p->vz;
        switch (p->type) {
        case PT_SPARK: case PT_BLOOD: case PT_EMBER: case PT_DROP: case PT_ACID:
            if (p->type != PT_DROP && p->type != PT_ACID)
                p->vz -= 0.03f;
            p->vx *= 0.95f;
            p->vy *= 0.95f;
            if (p->z < 0) {
                if (p->type == PT_DROP || p->type == PT_ACID) {
                    p->type = PT_DUST;      /* a splash */
                    p->life = p->max = 6;
                    p->z = 0;
                    p->vx = p->vy = p->vz = 0;
                } else {
                    p->z = 0;
                    p->vz = -p->vz * 0.3f;
                }
            }
            break;
        case PT_SMOKE: case PT_CLOUD:
            p->vx = p->vx * 0.98f + 0.004f;
            p->vz *= 0.99f;
            break;
        case PT_DUST:
            p->vx *= 0.9f;
            p->vy *= 0.9f;
            break;
        case PT_MOTE: case PT_PRAYER:
            p->vx += (frand() - 0.5f) * 0.01f;
            break;
        case PT_SNOW:
            p->vx = sinf(p->life * 0.1f + p->x2) * 0.03f;
            if (p->z < 0) p->life = 0;
            break;
        }
        gP[n++] = *p;
    }
    gNP = n;
    gShake = gShake > 0 ? gShake * 0.85f - 0.3f : 0;
    if (gShake < 0) gShake = 0;
    if (gShake > 30) gShake = 30;
    gFlash = gFlash > 0 ? gFlash * 0.75f - 0.04f : 0;
    if (gFlash < 0) gFlash = 0;
}

static int decor_at(const FwWorld *w, int tx, int ty);
enum { DE_NONE, DE_CAMPFIRE, DE_WELL, DE_HAY, DE_BUSH, DE_ROCK, DE_TENT, DE_BARREL };

/* drawn over the map (the interface section, at the end) */
static void draw_names(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy, uint32_t frame);
static void draw_toasts(const FwView *v, const Canvas *c);
static void draw_era(const FwWorld *w, const FwView *v, const Canvas *c);

/* --------------------------------------------------------------- the land */

static const uint32_t kTerrain[T_COUNT] = {
    0x1c3f8c, 0x3a74c4, 0xe6d690, 0x5fae47, 0x2f7a32, 0x7aa44e, 0x8a8178, 0xf2f4f8,
    0xe8521c, 0x5a5550, 0x4a4440, 0xc9a94a, 0xc8e4f4, 0x4a6a3a,
};

/* each biome bends the greens and sands its own way */
static uint32_t biome_tint(uint32_t c, int terrain, int biome)
{
    switch (biome) {
    case B_DESERT: return terrain == T_GRASS || terrain == T_FOREST ? mix(c, 0xb8a860, 110) : c;
    case B_TUNDRA: return terrain == T_GRASS || terrain == T_FOREST || terrain == T_HILLS ? mix(c, 0xb8c8c0, 120) : c;
    case B_JUNGLE: return terrain == T_GRASS || terrain == T_FOREST ? mix(c, 0x10802a, 80) : c;
    case B_SAVANNA: return terrain == T_GRASS || terrain == T_FOREST ? mix(c, 0xc0a040, 110) : c;
    case B_CORRUPT: return terrain != T_DEEP && terrain != T_SHALLOW ? mix(c, 0x5a2a6a, 140) : mix(c, 0x40204a, 80);
    }
    return c;
}

/* a cheap hash for per-pixel texture (not for anything the rules see) */
static inline uint32_t fh(int x, int y, uint32_t s)
{
    uint32_t h = (uint32_t)x * 0x9e3779b1u ^ (uint32_t)y * 0x85ebca77u ^ s * 0xc2b2ae3du;
    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    return h ^ (h >> 12);
}

/* random lattices for the noise: sixteen tables of 256x256 */
static uint8_t gLat[16][65536];
static int gLatOk;

static void lattice_init(void)
{
    for (int t = 0; t < 16; t++)
        for (int i = 0; i < 65536; i++)
            gLat[t][i] = (uint8_t)(fh(i & 255, i >> 8, (uint32_t)t * 7919u + 1) >> 7);
    gLatOk = 1;
}

/* smooth value noise: x, y in 1/256 of a cell; 0-255 */
static inline int vnoise(int x, int y, uint32_t seed)
{
    int gx = x >> 8, gy = y >> 8, fx = x & 255, fy = y & 255, top, bot;
    const uint8_t *T = gLat[seed & 15];
    int x0 = gx & 255, x1 = (gx + 1) & 255, y0 = (gy & 255) << 8, y1 = ((gy + 1) & 255) << 8;
    int a = T[y0 | x0], b = T[y0 | x1], c = T[y1 | x0], d = T[y1 | x1];
    fx = fx * fx * (768 - 2 * fx) >> 16;
    fy = fy * fy * (768 - 2 * fy) >> 16;
    top = a + ((b - a) * fx >> 8);
    bot = c + ((d - c) * fx >> 8);
    return top + ((bot - top) * fy >> 8);
}

static inline uint32_t sh_dark(uint32_t c) { return mix(c, 0x000000, 90); }

static inline int is_wet(int terrain) { return terrain == T_DEEP || terrain == T_SHALLOW; }

/* the sky over the world: the time of day, the era's mood, the sun's angle */
typedef struct {
    int day;              /* 0 night, 256 full day */
    int amb[3];           /* light on open ground, 256 as drawn */
    int sdx, sdy;         /* cast shadows: ground offset per pixel of height, in 1/256 */
    int shadow;           /* their darkness, 0-255 */
    uint32_t sky;         /* what the water reflects */
} Sky;
static Sky gSky;

static void compute_sky(const FwWorld *w, const FwView *v)
{
    float t = (float)(w->tick % FW_DAY) / (float)FW_DAY;
    float sn = sinf(6.2831853f * t), cs = cosf(6.2831853f * t);
    float d = 0.55f + 0.8f * sn, dusk, r, g, b, elev;
    static const float era[ERA_COUNT][3] = {
        { 1.00f, 1.00f, 1.00f }, { 1.08f, 0.93f, 0.82f }, { 0.93f, 0.98f, 1.10f }, { 0.96f, 1.03f, 0.84f },
        { 1.04f, 1.03f, 1.02f }, { 0.84f, 0.78f, 1.00f }, { 1.05f, 1.03f, 0.95f }, { 1.06f, 0.88f, 0.88f },
    };
    if (v->no_night) d = 1, sn = 0.8f, cs = 0.35f;
    d = d < 0 ? 0 : d > 1 ? 1 : d;
    dusk = d < 1 ? 4 * d * (1 - d) : 0;
    r = 72 + (260 - 72) * d + dusk * 34;
    g = 84 + (254 - 84) * d - dusk * 26;
    b = 142 + (242 - 142) * d - dusk * 64;
    if (w->era < ERA_COUNT) r *= era[w->era][0], g *= era[w->era][1], b *= era[w->era][2];
    gSky.day = (int)(d * 256);
    gSky.amb[0] = (int)r;
    gSky.amb[1] = (int)g;
    gSky.amb[2] = (int)b;
    elev = sn > 0.2f ? sn : 0.2f;
    gSky.sdx = clampi((int)(-cs / elev * 170), -640, 640);
    gSky.sdy = 64;
    gSky.shadow = d > 0.08f ? (int)(30 + 95 * sqrtf(d)) : 28;
    if (d <= 0.08f) gSky.sdx = 70;   /* the moon */
    gSky.sky = mix(mix(0x101c3a, 0x9ad0f4, gSky.day), 0xf09050, (int)(dusk * 120));
}

/* light on a grid of tiles round the view: hillshade, ambient and lamps,
   sampled smoothly for every pixel */
static int *gLight;
static uint8_t *gHeight;
static int gGX, gGY, gGW, gGH, gGCap;

static inline int H(const FwWorld *w, int x, int y)
{
    x = clampi(x, 0, w->w - 1);
    y = clampi(y, 0, w->h - 1);
    return fw_ctile(w, x, y)->height;
}

static void lamp(int i, int j, int r, int g, int b, int rad, int str)
{
    for (int dy = -rad; dy <= rad; dy++) {
        int y = j + dy;
        if (y < 0 || y >= gGH)
            continue;
        for (int dx = -rad; dx <= rad; dx++) {
            int x = i + dx, d2 = dx * dx + dy * dy, f, *L;
            if (x < 0 || x >= gGW || d2 > rad * rad)
                continue;
            f = str * (rad * rad - d2 + 1) / (rad * rad + 1);
            f = f * f / 255;
            L = &gLight[(y * gGW + x) * 3];
            L[0] += r * f >> 8;
            L[1] += g * f >> 8;
            L[2] += b * f >> 8;
        }
    }
}

static void compute_light(const FwWorld *w, const FwView *v)
{
    int z = v->zoom, night = 256 - gSky.day;
    gGX = v->cam_x - 4;
    gGY = v->cam_y - 4;
    gGW = v->w / z + 10;
    gGH = v->h / z + 12;
    if (gGW * gGH > gGCap) {
        gGCap = gGW * gGH;
        gLight = realloc(gLight, sizeof *gLight * 3 * (size_t)gGCap);
        gHeight = realloc(gHeight, (size_t)gGCap);
    }
    for (int j = 0; j < gGH; j++)
        for (int i = 0; i < gGW; i++) {
            int tx = clampi(gGX + i, 0, w->w - 1), ty = clampi(gGY + j, 0, w->h - 1), k = j * gGW + i, s = 256;
            const FwTile *t = fw_ctile(w, tx, ty);
            int h = t->height;
            gHeight[k] = (uint8_t)h;
            if (!is_wet(t->terrain) && t->terrain != T_LAVA) {
                int hx = H(w, tx + 1, ty) - H(w, tx - 1, ty), hy = H(w, tx, ty + 1) - H(w, tx, ty - 1);
                int avg = (H(w, tx - 1, ty) + H(w, tx + 1, ty) + H(w, tx, ty - 1) + H(w, tx, ty + 1)) / 4;
                s += (hx + hy) * 7;
                if (avg > h) s -= (avg - h) * 4;
                s = clampi(s, 130, 380);
            }
            gLight[k * 3] = gSky.amb[0] * s >> 8;
            gLight[k * 3 + 1] = gSky.amb[1] * s >> 8;
            gLight[k * 3 + 2] = gSky.amb[2] * s >> 8;
        }
    /* lamps: fire and lava always, windows and altars at night */
    for (int j = 0; j < gGH; j++)
        for (int i = 0; i < gGW; i++) {
            int tx = gGX + i, ty = gGY + j;
            const FwTile *t;
            if (!fw_in(w, tx, ty))
                continue;
            t = fw_ctile(w, tx, ty);
            if (t->fire)
                lamp(i, j, 255, 150, 60, 4, 120 + 120 * night / 256);
            else if (t->terrain == T_LAVA && ((tx + ty) & 1))
                lamp(i, j, 255, 110, 30, 3, 70 + 110 * night / 256);
            if (!t->building || night < 24)
                continue;
            switch (t->building) {
            case BL_HOUSE: case BL_HALL: case BL_HUT: case BL_BARRACKS: case BL_LIBRARY: case BL_TOWER:
                if (hash2(tx, ty, 91) % 2 == 0) lamp(i, j, 255, 190, 110, 2, 170 * night / 256);
                break;
            case BL_SHRINE: case BL_TEMPLE: case BL_CATHEDRAL: {
                uint32_t gc = 0xfff0c0;
                if (t->village && w->vil[t->village - 1].patron)
                    gc = fw_god_colour[(w->vil[t->village - 1].patron - 1) % FW_MAX_GODS];
                lamp(i, j, (int)(gc >> 16 & 255), (int)(gc >> 8 & 255), (int)(gc & 255),
                     t->building == BL_CATHEDRAL ? 4 : 3, 170 * night / 256);
                break;
            }
            case BL_SMITHY:
                lamp(i, j, 255, 140, 50, 2, 60 + 100 * night / 256);
                break;
            case BL_TUMOR:
                lamp(i, j, 200, 80, 255, 2, 120 * night / 256);
                break;
            }
        }
    /* campfires, close up */
    if (v->zoom >= 16)
        for (int j = 0; j < gGH; j++)
            for (int i = 0; i < gGW; i++) {
                int tx = gGX + i, ty = gGY + j;
                if (fw_in(w, tx, ty) && fw_ctile(w, tx, ty)->village && decor_at(w, tx, ty) == DE_CAMPFIRE)
                    lamp(i, j, 255, 150, 60, 3, 60 + 160 * night / 256);
            }
    /* creatures that shine */
    for (int n = 0; n < w->ncr; n++) {
        const FwCreature *k = &w->cr[n];
        int i = k->x - gGX, j = k->y - gGY;
        if (!k->kind || i < 0 || j < 0 || i >= gGW || j >= gGH)
            continue;
        if (k->flags & CF_PROPHET) lamp(i, j, 255, 240, 180, 3, 90 + 100 * night / 256);
        else if (k->kind == K_PHOENIX) lamp(i, j, 255, 160, 60, 4, 200);
        else if (k->kind == K_DEMON) lamp(i, j, 255, 60, 30, 2, 110 * night / 256);
        else if (k->kind == K_VISITOR) lamp(i, j, 90, 255, 140, 3, 150 * night / 256);
        else if (k->kind == K_FORSAKEN) lamp(i, j, 190, 70, 255, 4, 90 + 120 * night / 256);
        else if (k->kind == K_WRAITH) lamp(i, j, 120, 200, 255, 2, 120 * night / 256);
        else if (k->kind == K_DRAGON) lamp(i, j, 255, 120, 40, 2, 80 * night / 256);
    }
    /* light past full brightness rolls off instead of burning out */
    for (int k = 0; k < gGW * gGH * 3; k++)
        if (gLight[k] > 300) gLight[k] = 300 + (gLight[k] - 300) * 60 / (gLight[k] - 300 + 60);
}

/* the light at a point, X and Y in 1/256 tiles */
void light_at(int X, int Y, int *out)
{
    int gx = X - 128 - gGX * 256, gy = Y - 128 - gGY * 256;
    int i = gx >> 8, j = gy >> 8, fx = gx & 255, fy = gy & 255;
    const int *a, *b, *c, *d;
    if (i < 0) i = 0, fx = 0;
    if (j < 0) j = 0, fy = 0;
    if (i > gGW - 2) i = gGW - 2, fx = 255;
    if (j > gGH - 2) j = gGH - 2, fy = 255;
    a = &gLight[(j * gGW + i) * 3];
    b = a + 3;
    c = a + gGW * 3;
    d = c + 3;
    for (int k = 0; k < 3; k++) {
        int top = a[k] + ((b[k] - a[k]) * fx >> 8), bot = c[k] + ((d[k] - c[k]) * fx >> 8);
        out[k] = top + ((bot - top) * fy >> 8);
    }
}

static inline int height_at(int X, int Y)
{
    int gx = X - 128 - gGX * 256, gy = Y - 128 - gGY * 256;
    int i = clampi(gx >> 8, 0, gGW - 2), j = clampi(gy >> 8, 0, gGH - 2), fx = gx & 255, fy = gy & 255;
    const uint8_t *a = &gHeight[j * gGW + i];
    int top = a[0] + ((a[1] - a[0]) * fx >> 8), bot = a[gGW] + ((a[gGW + 1] - a[gGW]) * fx >> 8);
    return top + ((bot - top) * fy >> 8);
}

static inline const FwTile *tile_at(const FwWorld *w, int X, int Y)
{
    return fw_ctile(w, clampi(X >> 8, 0, w->w - 1), clampi(Y >> 8, 0, w->h - 1));
}

/* terraces: the land steps up in levels, and each step shows a cliff */
static uint32_t cliff_rock(int biome, int terrain)
{
    if (terrain == T_MOUNTAIN || terrain == T_SNOW) return 0x8a7c9c;      /* lilac stone */
    switch (biome) {
    case B_DESERT: return 0xc87a44;                                      /* sandstone */
    case B_SAVANNA: return 0xa8744a;
    case B_TUNDRA: return 0x8a96a4;
    case B_CORRUPT: return 0x6a4a7a;
    case B_JUNGLE: return 0x6a4a30;
    }
    return 0x8a6440;
}

/* the ground at a point (X, Y in 1/256 tiles, after the coastline's
   wander; px, py the world pixel); *emit when it makes its own light */
static uint32_t ground(const FwWorld *w, const FwTile *t, int X, int Y, int px, int py, int z, uint32_t frame,
                       int *emit)
{
    uint32_t c = kTerrain[t->terrain];
    int blot = vnoise(X / 3, Y / 3, 41) - 128, grain = z >= 6 ? (int)(fh(px, py, 5) & 15) - 8 : 0;
    switch (t->terrain) {
    case T_DEEP: case T_SHALLOW: {
        int hgt = height_at(X, Y), n1, n2, r, foam = 0;
        c = mix(0x0a2050, 0x3a7ac4, clampi((hgt - 20) * 256 / 70, 0, 256));
        if (t->terrain == T_SHALLOW) {
            c = mix(c, 0x3cb8c8, 90 + clampi((hgt - 80) * 12, 0, 90));
            if (z >= 6) {
                int k = vnoise(X * 2, Y * 2, 25);
                if (k > 190) {
                    static const uint32_t coral[4] = { 0xe0708a, 0xe89a4a, 0x8ad0a0, 0xc070c0 };
                    if ((fh(px / 2, py / 2, 27) & 3) != 0) c = mix(c, coral[(k >> 1) & 3], 110);
                }
            }
        }
        n1 = vnoise(X * 3 + (int)frame * 5, Y * 3, 21);
        n2 = vnoise(X * 4 - (int)frame * 3, Y * 4 + (int)frame * 4, 23);
        r = n1 + n2;
        c = shade(c, (r - 255) / 32);
        if (abs(r - 255) < 5) c = add(c, 0x2a4a70, 70);
        c = mix(c, gSky.sky, 46);
        if (z >= 3) {
            static const int off[4][2] = { { 48, 0 }, { -48, 0 }, { 0, 48 }, { 0, -48 } };
            for (int d = 0; d < 4 && !foam; d++) {
                int tt = tile_at(w, X + off[d][0], Y + off[d][1])->terrain;
                foam = !is_wet(tt) && tt != T_ICE && fw_in(w, (X + off[d][0]) >> 8, (Y + off[d][1]) >> 8);
            }
            if (foam) c = mix(c, 0xe0f0fa, 40 + tri((int)frame * 7 + (X + Y) / 3) / 4);
        }
        if (gSky.day > 100 && r > 440 && ((fh(px, py, frame / 4) & 31) == 0)) {
            c = mix(c, 0xfff8e0, 200);
            *emit = 1;
        }
        return c;
    }
    case T_LAVA: {
        int n = vnoise(X * 2 + (int)frame * 2, Y * 2 - (int)frame, 31);
        *emit = 1;
        return n > 140 ? mix(0xff5010, 0xffe060, (n - 140) * 2) : mix(0x2a0c06, 0xb02c0c, n * 256 / 140);
    }
    case T_GRASS:
        if (z >= 6) {
            uint32_t h = fh(px, py, 9);
            if ((h & 31) == 0) c = shade(c, -16);
            else if ((h & 31) == 1) c = shade(c, 14);
            if (z >= 12 && h % 251 == 7) {
                static const uint32_t fl[4] = { 0xf8f0f0, 0xf8d838, 0xf080b0, 0x90a0f8 };
                c = fl[(h >> 8) & 3];
            }
        }
        break;
    case T_FOREST:
        if (z >= 6) c = mix(0x2c5a28, 0x467a34, vnoise(X * 2, Y * 2, 43));
        break;
    case T_FARM:
        c = ((Y * 8 >> 8) & 1) ? 0xc0a044 : 0x8a7032;
        if (z >= 6 && (fh(px, py, 13) & 7) == 0) c = shade(c, 12);
        break;
    case T_SAND:
        c = shade(c, (tri(X * 3 + Y * 5 + vnoise(X, Y, 47)) - 128) / 22);
        break;
    case T_SNOW: case T_ICE:
        if (z >= 4 && fh(px, py, frame / 8) % 97 == 0) c = 0xffffff, *emit = gSky.day > 100;
        if (t->terrain == T_ICE) c = mix(c, 0x9ac8e8, vnoise(X * 2, Y * 2, 53) / 3);
        break;
    case T_SWAMP:
        if (vnoise(X * 2, Y * 2, 51) > 165) c = mix(0x203a48, gSky.sky, 40);
        else if (z >= 6 && fh(px, py, 17) % 13 == 0) c = 0x6a8a3a;
        break;
    case T_MOUNTAIN:
        c = mix(0x9a8eaa, 0x5e5670, vnoise(X * 3, Y * 3, 61));
        break;
    case T_ROCK:
        if (abs(vnoise(X * 3, Y * 3, 63) - 128) < 8) c = 0x2e2a28;
        break;
    case T_ASH:
        if (fh(px, py, frame / 6) % 211 == 0) c = 0xff7020, *emit = 1;
        break;
    }
    c = biome_tint(c, t->terrain, t->biome);
    c = shade(c, blot / 10 + grain / 2);
    if (z >= 4 && (t->flags & (TF_ORE | TF_GOLD | TF_STAR)) && fh(px, py, 71) % 37 == 0)
        c = t->flags & TF_STAR ? 0x9adcff : t->flags & TF_GOLD ? 0xffd700 : 0xb0b8c8;
    if (t->wet) c = mix(c, 0x2a4a80, t->wet / 5);
    if (t->acid) c = mix(c, 0x80d020, t->acid / 4);
    return c;
}

/* ------------------------------------------------ high definition (16+) */

/* From zoom 16 the land is drawn at 16 art pixels a tile, in the style of
   the owner's concept pictures: flat colour fields in a few tones, tufts
   and flowers, sandy paths with lit rims, brown cliffs with dark lips,
   turquoise water in depth bands with ripple dashes and surf. Its colours
   are sampled from those pictures. */

#define HD_OUTLINE 0x281f16

static uint32_t hd_grass(int biome, int tone)   /* tone 0 dark .. 3 light */
{
    static const uint32_t g[B_COUNT][4] = {
        { 0x6e8a43, 0x97ac4b, 0x9db24d, 0xa7b556 },   /* temperate */
        { 0xb8a868, 0xcab878, 0xd4c084, 0xdcc890 },   /* desert scrub */
        { 0x8a9e88, 0xa8b8a8, 0xb4c4b4, 0xc4d0c4 },   /* tundra */
        { 0x416147, 0x5c8a44, 0x6e9a46, 0x82aa4e },   /* jungle */
        { 0x9a8a44, 0xb8a452, 0xc1b464, 0xccbe70 },   /* savanna */
        { 0x5a3a64, 0x6e4a78, 0x7a5684, 0x8a6494 },   /* corrupt */
    };
    return g[biome % B_COUNT][tone & 3];
}

static int hd_is_water(int t) { return t == T_DEEP || t == T_SHALLOW; }

static const FwTile *hd_tile(const FwWorld *w, int ax, int ay)
{
    return fw_ctile(w, clampi(ax >> 4, 0, w->w - 1), clampi(ay >> 4, 0, w->h - 1));
}

/* is (ax, ay) on a path or a river? both run between the centres of the
   tiles that carry them (rivers also into the sea) */
static int hd_link(const FwWorld *w, int ax, int ay, int flag, int width, int *edge)
{
    int tx = ax >> 4, ty = ay >> 4, best = 1 << 20, any = 0;
    int px = (ax & 15) * 16 + 8, py = (ay & 15) * 16 + 8;          /* 1/16 art pixel inside the tile */
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) {
            int nx = tx + dx, ny = ty + dy, d;
            if ((!dx && !dy) || !fw_in(w, nx, ny))
                continue;
            if (flag == TF_RIVER) {
                const FwTile *n = fw_ctile(w, nx, ny);
                if ((dx && dy) || !((n->flags & TF_RIVER) || is_wet(n->terrain)))
                    continue;
            } else if (!(fw_ctile(w, nx, ny)->flags & flag)) {
                continue;
            }
            {
                /* distance from the segment centre -> neighbour centre, in 1/16 px */
                int ex = dx * 256, ey = dy * 256, qx = px - 128, qy = py - 128;
                int len2 = ex * ex + ey * ey, t = clampi((qx * ex + qy * ey) * 256 / len2, 0, 128);
                int cx = ex * t / 256, cy = ey * t / 256;
                d = (qx - cx) * (qx - cx) + (qy - cy) * (qy - cy);
            }
            any = 1;
            if (d < best) best = d;
        }
    if (!any) {
        int qx = px - 128, qy = py - 128;
        best = qx * qx + qy * qy;
    }
    {
        int r = width + (vnoise(ax * 24, ay * 24, 19) - 128) / 6;        /* in 1/16 art px, wobbling */
        if (best <= r * r) { *edge = best > (r - 16) * (r - 16); return 1; }
        if (best <= (r + 14) * (r + 14)) { *edge = 2; return 0; }
    }
    *edge = 0;
    return 0;
}

static int hd_level(int h) { return h < 97 ? 0 : (h - 97) / 22 + 1; }

/* terraces follow the kinds of land, as plateaus: shore, lowland, hills,
   mountains; the boundary wanders so the cliff lines curve */
static const FwWorld *gHdWorld;
static inline int hd_height(int ax, int ay)
{
    const FwWorld *w = gHdWorld;
    int wx = ax + (vnoise(ax * 4, ay * 4, 13) - 128) * 11 / 128 + (vnoise(ax * 16, ay * 16, 16) - 128) * 2 / 128;
    int wy = ay + (vnoise(ax * 4, ay * 4, 15) - 128) * 11 / 128 + (vnoise(ax * 16, ay * 16, 17) - 128) * 2 / 128;
    const FwTile *t = fw_ctile(w, clampi(wx >> 4, 0, w->w - 1), clampi(wy >> 4, 0, w->h - 1));
    switch (t->terrain) {
    case T_DEEP: case T_SHALLOW: case T_ICE: case T_SAND: case T_SWAMP: return 90;
    case T_HILLS: case T_ROCK: return 97 + 22 * 2;
    case T_MOUNTAIN: case T_SNOW: return 97 + 22 * 3;
    }
    return 97 + 1;
}

/* lv: the terrace level at (ax, ay) in a table of levels, whose rows are
   stride apart (lv[-k * stride] is k art pixels up), or NULL to work them out */
static uint32_t hd_ground(const FwWorld *w, int ax, int ay, uint32_t frame, int *emit, const int8_t *lv, int stride)
{
    int X = ax * 16 + 8, Y = ay * 16 + 8;
    int wx = ax + (vnoise(ax * 12, ay * 12, 11) - 128) * 6 / 128;
    int wy = ay + (vnoise(ax * 12, ay * 12, 12) - 128) * 6 / 128;
    const FwTile *t = hd_tile(w, ax, ay), *tw = hd_tile(w, wx, wy);
    uint32_t h = fh(ax, ay, 7), c;
    int patch = vnoise(ax * 10, ay * 10, 41), edge = 0, river = 0;
    if (t->building || (t->flags & TF_ROAD) || t->terrain == T_FARM)
        tw = t;
    *emit = 0;
    switch (tw->terrain) {
    case T_DEEP: case T_SHALLOW: {
        int hgt = height_at(X, Y), band, foam = 9;
        static const uint32_t water[5] = { 0x24608a, 0x2e7c9c, 0x3b96aa, 0x51a8aa, 0x6cbcb4 };
        band = clampi((hgt - 40) / 12, 0, 4);
        if (((ax + ay) & 1) && ((hgt - 40) % 12) > 9) band = clampi(band + 1, 0, 4);   /* dithered edge */
        c = water[band];
        /* the shore: how near is land? */
        {
            int land = 0;
            for (int dy = -1; dy <= 1 && !land; dy++)
                for (int dx = -1; dx <= 1 && !land; dx++) {
                    int tt = hd_tile(w, wx + dx * 8, wy + dy * 8)->terrain;
                    land = !hd_is_water(tt) && tt != T_ICE;
                }
            if (!land) foam = 10;
        }
        for (int d = 1; d <= 6 && foam == 9; d++) {
            static const int dir[8][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { 1, 1 }, { -1, 1 }, { 1, -1 }, { -1, -1 } };
            for (int k = 0; k < 8 && foam == 9; k++) {
                const FwTile *n = hd_tile(w, wx + dir[k][0] * d, wy + dir[k][1] * d);
                if (!hd_is_water(n->terrain) && n->terrain != T_ICE) foam = d;
            }
        }
        if (foam <= 1) c = 0xe8efe8;
        else if (foam == 2) c = (ax + ay + (int)frame / 6) & 1 ? 0xcfdfdc : 0x88c8b6;
        else if (foam <= 4) c = mix(c, 0x6cc4bc, 90);
        else if (foam == 5 + (((int)frame / 20) & 1)) c = 0xbfe0da;          /* a second wave line, coming in */
        /* ripple dashes drifting along */
        if (foam > 3) {
            int cx = (ax + (int)frame / 10) / 9, cy = ay / 5, rh = (int)fh(cx, cy, 23);
            int ox = (rh & 7), oy = (rh >> 3) % 5, len = 2 + ((rh >> 6) & 3);
            int lx = (ax + (int)frame / 10) - cx * 9 - ox, ly = ay - cy * 5 - oy;
            if (ly == 0 && lx >= 0 && lx < len && (rh & 0x300)) c = band >= 2 ? 0x88c8b6 : 0x4a8ab0;
            if (tw->terrain == T_SHALLOW && (rh % 17) == 0 && ly == 1 && lx == 0) c = 0xb8a8c0;   /* a pebble */
        }
        if (gSky.day > 120 && foam > 3 && (fh(ax, ay, frame / 5) % 97) == 0) { c = 0xffffff; *emit = 1; }
        return c;
    }
    case T_LAVA: {
        int n = vnoise(ax * 20 + (int)frame * 3, ay * 20 - (int)frame, 31);
        *emit = 1;
        return n > 170 ? 0xffe060 : n > 130 ? 0xff8020 : n > 90 ? 0xc03010 : 0x3a1008;
    }
    case T_SAND:
        c = patch < 110 ? 0xdcc08c : 0xe4ce8c;
        if (h % 23 == 0) c = 0xc8ae78;
        else if (h % 29 == 0) c = 0xf0e0b0;
        if (t->biome == B_DESERT && ((ay + (int)(vnoise(ax * 8, ay * 8, 47) / 40)) % 7) == 0) c = 0xd4b884;   /* dunes */
        break;
    case T_SNOW: case T_ICE:
        c = patch < 120 ? 0xdde6ea : 0xebeceb;
        if (tw->terrain == T_ICE) c = patch < 120 ? 0xbfdcea : 0xd4e8f2;
        if (h % 31 == 0) c = 0xcfdfdc;
        if (h % 211 == 0 && gSky.day > 100) { c = 0xffffff; *emit = 1; }
        break;
    case T_FARM: {
        int row = (ay & 15) / 3, soil = (ay % 3) == 0;
        c = soil ? 0x8a6a40 : (row & 1) ? 0xd8b24a : 0xc8a440;
        if (!soil && (h & 7) == 0) c = 0xe8c860;
        if (!soil && (h & 15) == 1) c = 0x9aa966;
        if ((ax & 15) == 0 || (ax & 15) == 15) c = 0x7a5a36;
        break;
    }
    case T_MOUNTAIN:
        c = patch < 100 ? 0x776c6b : patch < 170 ? 0x8b8b87 : 0x9a8e96;
        if (h % 13 == 0) c = 0x605c4e;
        break;
    case T_ROCK:
        c = patch < 128 ? 0x605c4e : 0x776c6b;
        if (h % 11 == 0) c = 0x4f4434;
        break;
    case T_ASH:
        c = patch < 128 ? 0x4a4440 : 0x5a5450;
        if (h % 211 == 0) { c = 0xff7020; *emit = 1; }
        break;
    case T_SWAMP:
        c = hd_grass(B_JUNGLE, patch < 120 ? 1 : 2);
        if (vnoise(ax * 14, ay * 14, 51) > 170) c = (h % 9 == 0) ? 0x88c8b6 : 0x4c887c;
        break;
    default: {
        /* grass, hills, forest floor: a few tones in patches */
        int tone = patch < 90 ? 1 : patch < 175 ? 2 : 3;
        if (tw->terrain == T_FOREST) tone = patch < 128 ? 0 : 1;
        if (tw->terrain == T_HILLS && tone > 1) tone--;
        c = hd_grass(tw->biome, tone);
        /* tufts: one in some cells of 6x5, shaped like a small fan */
        {
            int cx = ax / 6, cy = ay / 5, rh = (int)fh(cx, cy, 61);
            if (rh % 3 == 0) {
                int tx0 = cx * 6 + 1 + (rh >> 2) % 4, ty0 = cy * 5 + 2 + (rh >> 5) % 3;
                int dx = ax - tx0, dy = ay - ty0;
                if ((dy == 0 && dx >= -1 && dx <= 1) || (dy == -1 && (dx == -1 || dx == 1)) || (dy == -2 && dx == 0 && (rh & 64)))
                    c = dy < -1 || (dy == -1 && (rh & 128)) ? hd_grass(tw->biome, 3) : hd_grass(tw->biome, 0);
            } else if (rh % 37 == 1 && tw->terrain == T_GRASS) {
                int fx = cx * 6 + 2 + (rh >> 3) % 3, fy = cy * 5 + 1 + (rh >> 7) % 3;
                static const uint32_t fl[4] = { 0xf4ecdc, 0xf4d650, 0xe878a0, 0x96a0f0 };
                if (ax == fx && ay == fy) c = fl[(rh >> 9) & 3];
                else if (ax == fx && ay == fy + 1) c = hd_grass(tw->biome, 0);
            }
        }
        if ((tw->flags & (TF_ORE | TF_GOLD | TF_STAR)) && h % 41 == 0)
            c = tw->flags & TF_STAR ? 0x9adcff : tw->flags & TF_GOLD ? 0xf0c840 : 0xb0b8c8;
    }
    }
    /* paths */
    if ((t->flags & TF_RIVER) && !hd_is_water(t->terrain)) {
        int re = 0;
        if (hd_link(w, ax, ay, TF_RIVER, 84, &re)) {
            int fl = ((ax * 3 + ay * 5 - (int)frame * 2) / 4) % 9;
            river = 1;
            c = re ? 0x3b96aa : fl == 0 ? 0x9ad4dc : fl == 4 ? 0x6cbcb4 : 0x51a8aa;
            *emit = 0;
        } else if (re == 2) {
            c = (h & 3) ? 0xdcc08c : 0xc8ae78;                          /* its sandy banks */
        }
    }
    if (t->flags & TF_ROAD) {
        if (hd_link(w, ax, ay, TF_ROAD, 56, &edge)) {
            c = edge ? 0xc8ac78 : ((h % 13 == 0) ? 0xb78d52 : (h % 7 == 0) ? 0xebddb3 : 0xdcc08c);
            if (river)   /* a bridge of planks */
                c = edge ? HD_OUTLINE : ((ax + ay) % 3 == 0 ? 0x6e4a2c : (ay & 1) ? 0xa87a48 : 0x9a6a3c);
        } else if (edge == 2 && !hd_is_water(tw->terrain)) {
            c = shade(c, -24);
        }
    }
    /* terraces: a cliff where the land just above stands a level higher */
    if (!hd_is_water(tw->terrain) && tw->terrain != T_ICE && !t->building) {
        int l0 = lv ? lv[0] : hd_level(hd_height(ax, ay)), hit = 0, dl = 0;
        for (int k = 1; k <= 12 && !hit; k++) {
            int lu = lv ? lv[-k * stride] : hd_level(hd_height(ax, ay - k));
            if (lu > l0) hit = k, dl = lu - l0;
        }
        if (hit && hit <= 2 + 5 * (dl > 1 ? 2 : 1)) {
            int depth = 2 + 5 * (dl > 1 ? 2 : 1);
            const FwTile *up = hd_tile(w, wx, wy - hit);
            int desert = up->biome == B_DESERT || up->biome == B_SAVANNA, stone = up->terrain == T_MOUNTAIN;
            static const uint32_t earth[5] = { 0x4f4434, 0x70513c, 0x7d5e47, 0x906f53, 0xa88466 };
            static const uint32_t sandst[5] = { 0x6a3e26, 0x9a5a36, 0xb46e44, 0xc8875a, 0xdca070 };
            static const uint32_t rock[5] = { 0x4a4448, 0x605c5e, 0x776c6b, 0x8b8b87, 0x9e9a96 };
            const uint32_t *r = stone ? rock : desert ? sandst : earth;
            if (river) {
                /* a waterfall: falling streaks, foam at its foot */
                int st = (ax * 5 + (ay - (int)frame) / 2 * 3) % 7;
                c = hit >= depth - 1 ? ((h + frame / 3) & 1 ? 0xf4fafa : 0xcfe8ec) : st < 2 ? 0xf0f8f8 : st < 4 ? 0x9ad4dc : 0x6cbcd0;
            } else if (hit == 1) c = HD_OUTLINE;                         /* the dark lip under the grass */
            else if (hit == depth) c = r[0];                             /* its foot, in shadow */
            else {
                int f = (hit - 2) * 4 / (depth - 1);
                c = r[clampi(3 - f, 1, 4)];
                if (((ax * 7 + (int)(fh(ax, 0, 33) % 5)) % 6) == 0) c = r[clampi(2 - f, 0, 4)];   /* cracks */
                if (h % 19 == 0) c = r[4];
            }
            *emit = 0;
        } else if (!hit && lv && (lv[-1] < l0 || lv[1] < l0)) {
            c = HD_OUTLINE;                                              /* the plateau's side edge */
        } else if (!hit) {
            /* the grass lip over a cliff below is lit */
            int ld = lv ? lv[stride] : hd_level(hd_height(ax, ay + 1));
            if (ld < l0 && (tw->terrain == T_GRASS || tw->terrain == T_HILLS || tw->terrain == T_FOREST))
                c = hd_grass(tw->biome, 3);
        }
    }
    if (t->fire) {
        int f = (int)(fh(ax, ay, frame / 2) & 3) + (int)((ay & 15) < 8);
        c = f > 3 ? 0xffe060 : f > 1 ? 0xff9020 : 0xd03010;
        *emit = 1;
    }
    if (t->wet && !hd_is_water(tw->terrain)) c = mix(c, 0x3a5a90, t->wet / 6);
    if (t->acid) c = mix(c, 0x80d020, t->acid / 4);
    return c;
}

/* buildings as ground pictures, for middling zoom (4-5) */
static const char *const kBuild[BL_COUNT][8] = {
    [BL_HUT] = { "........", "...rr...", "..rrrr..", ".rrrrrr.", "..wwww..", "..wdww..", "..wdww..", "........" },
    [BL_HOUSE] = { "...rr...", "..rrrr..", ".rrrrrr.", "rrrrrrrr", ".wwwwww.", ".wdwwgw.", ".wdwwww.", "........" },
    [BL_HALL] = { "...ff...", "..rrrr..", ".rrrrrr.", "rrrrrrrr", "swwswwsw", "swgswgsw", "swdddwsw", "ssssssss" },
    [BL_TOWER] = { ".s.s.s..", ".sssss..", ".sssss..", "..sgs...", "..sss...", "..sss...", "..sds...", ".sssss.." },
    [BL_RUIN] = { "........", "........", ".k...k..", ".kk..k..", ".kkk.kk.", "kk.kkkk.", "........", "........" },
    [BL_TUMOR] = { "........", "...pp...", "..pPPp..", ".pPmPPp.", ".pPPmPp.", "..pPPp..", "...pp...", "........" },
    [BL_SHRINE] = { "...yy...", "..yyyy..", "...ss...", "..swws..", "..swws..", ".ssssss.", "ssssssss", "........" },
    [BL_TEMPLE] = { "...yy...", "..ssss..", ".ssyyss.", "ssssssss", "swswswsw", "swswswsw", "swsddsws", "ssssssss" },
    [BL_CATHEDRAL] = { "y..yy..y", "s..ss..s", "s.ssss.s", "ssyyyyss", "swsyysws", "swswswsw", "swsddsws", "ssssssss" },
    [BL_GRANARY] = { "........", "..rrrr..", ".rrrrrr.", ".bbbbbb.", ".bwbbwb.", ".bbddbb.", ".bbddbb.", "........" },
    [BL_MINE] = { "........", "...kk...", "..kkkk..", ".kbkkbk.", ".kb..bk.", ".kb..bk.", "kkkkkkkk", "........" },
    [BL_LUMBER] = { "........", ".bbb....", "bbbbb...", ".bbb.rr.", "....rrrr", "....wwdw", "bbbbwwdw", "........" },
    [BL_SMITHY] = { ".k......", ".k.rrrr.", ".krrrrrr", ".swwwwws", ".swogwws", ".swwddws", ".ssssss.", "........" },
    [BL_BARRACKS] = { "f.......", "frrrrrrr", "rrrrrrrr", "swwswwsw", "swgswgsw", "swwsddsw", "ssssssss", "........" },
    [BL_MARKET] = { "........", "rwrwrwrw", "rwrwrwrw", ".b....b.", ".bggggb.", ".bggggb.", ".b....b.", "........" },
    [BL_DOCK] = { "........", "........", "...w....", "...ww...", "bbbbbbbb", "b.b.b.b.", "b.b.b.b.", "........" },
    [BL_LIBRARY] = { "...ss...", "..ssss..", ".ssssss.", "ssssssss", "swwswwsw", "sgwsgwsw", "swwsddsw", "ssssssss" },
    [BL_WALL] = { "........", "s.s.s.s.", "ssssssss", "ssssssss", "ssssssss", "ssssssss", "ssssssss", "........" },
};

static uint32_t build_colour(char k, uint32_t roof, uint32_t god, uint32_t frame)
{
    switch (k) {
    case 'r': case 'f': return roof;
    case 'w': return 0xe8dcc0;
    case 'd': return 0x5a3a20;
    case 'g': return (frame / 8) & 1 ? 0xffe080 : 0xf0c860;
    case 's': return 0xa0a0a8;
    case 'k': return 0x3a3430;
    case 'p': return 0x6a2a7a;
    case 'P': return 0x9a3aa8;
    case 'm': return mix(0xd060e0, 0xff90ff, tri((int)frame * 20));
    case 'b': return 0x7a4a24;
    case 'o': return (frame / 4) & 1 ? 0xff9020 : 0xffd040;
    case 'y': return mix(god, 0xffffff, tri((int)frame * 10) / 3);
    }
    return 0;
}

static const uint32_t kRoofs[5] = { 0xa8402c, 0xa8402c, 0x4a8a3a, 0x8a6a3a, 0x5a4a6a };

typedef struct {
    const FwWorld *w;
    const FwView *v;
    uint32_t *px;
    int stride, y0, y1, ox, oy;
    uint32_t frame;
} Band;

static int fdiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

static void draw_band_hd(const Band *b)
{
    const FwWorld *w = b->w;
    const FwView *v = b->v;
    int z = v->zoom;
    /* the terrace levels of the art pixels this band shows, and 12 rows
       above it and one below, worked out once */
    int ax0 = fdiv((b->ox + v->cam_x * z) * 16, z) - 1, ax1 = fdiv((v->w - 1 + b->ox + v->cam_x * z) * 16, z) + 1;
    int ay0 = fdiv((b->y0 + b->oy + v->cam_y * z) * 16, z) - 12, ay1 = fdiv((b->y1 - 1 + b->oy + v->cam_y * z) * 16, z) + 1;
    int stride = ax1 - ax0 + 1;
    int8_t *lv = malloc((size_t)stride * (size_t)(ay1 - ay0 + 1));
    gHdWorld = w;
    if (lv)
        for (int ay = ay0; ay <= ay1; ay++)
            for (int ax = ax0; ax <= ax1; ax++)
                lv[(ay - ay0) * stride + (ax - ax0)] = (int8_t)hd_level(hd_height(ax, ay));
    for (int sy = b->y0; sy < b->y1; sy++) {
        uint32_t *row = b->px + (size_t)(v->y + sy) * (size_t)b->stride + v->x;
        int wy = sy + b->oy + v->cam_y * z, ay = fdiv(wy * 16, z), last_ax = INT32_MIN;
        uint32_t last = 0;
        for (int sx = 0; sx < v->w; sx++) {
            int wx = sx + b->ox + v->cam_x * z, ax = fdiv(wx * 16, z), tx = ax >> 4, ty = ay >> 4;
            uint32_t c;
            if (ax == last_ax) {
                row[sx] = last;
                continue;
            }
            last_ax = ax;
            if (!fw_in(w, fdiv(ax, 16), fdiv(ay, 16))) {
                c = litc(add(0x0a1a3e, 0x1a2a50, tri(sx + sy + (int)b->frame) / 8), gSky.amb);
            } else {
                int emit, L[3];
                const FwTile *t = fw_ctile(w, tx, ty);
                c = hd_ground(w, ax, ay, b->frame, &emit, lv ? &lv[(ay - ay0) * stride + (ax - ax0)] : NULL, stride);
                if (!emit) {
                    light_at(ax * 16 + 8, ay * 16 + 8, L);
                    c = litc(c, L);
                    if (gSky.day > 40) {
                        int n = vnoise((ax * 16 - 700) / 6 + (int)b->frame * 2, (ay * 16 - 900) / 6, 77);
                        if (n > 175) c = shade(c, -(n - 175) * gSky.day / 1400);
                    }
                }
                if (v->overlay == OV_KINGDOMS && t->village && w->vil[t->village - 1].kingdom) {
                    const FwKingdom *K = &w->kin[w->vil[t->village - 1].kingdom - 1];
                    c = mix(c, (uint32_t)(K->r << 16 | K->g << 8 | K->b), 80);
                } else if (v->overlay == OV_FAITH) {
                    c = mix(c, 0x202020, 110);
                    if (t->village && w->vil[t->village - 1].patron)
                        c = mix(c, fw_god_colour[(w->vil[t->village - 1].patron - 1) % FW_MAX_GODS], 60 + w->vil[t->village - 1].faith * 15 / 10);
                } else if (v->overlay == OV_PLAGUE) {
                    c = mix(c, 0x101418, 150);
                }
            }
            row[sx] = last = c;
        }
    }
    free(lv);
}

static void draw_band(const Band *b)
{
    const FwWorld *w = b->w;
    const FwView *v = b->v;
    int z = v->zoom, objects = z >= 6;
    if (z >= 16) {
        draw_band_hd(b);
        return;
    }
    for (int sy = b->y0; sy < b->y1; sy++) {
        uint32_t *row = b->px + (size_t)(v->y + sy) * (size_t)b->stride + v->x;
        int wy = sy + b->oy, ty = v->cam_y + fdiv(wy, z), ly = wy - fdiv(wy, z) * z;
        for (int sx = 0; sx < v->w; sx++) {
            int wx = sx + b->ox, tx = v->cam_x + fdiv(wx, z), lx = wx - fdiv(wx, z) * z;
            int X = tx * 256 + (lx * 256 + 128) / z, Y = ty * 256 + (ly * 256 + 128) / z;
            int Xw = X, Yw = Y, emit = 0, L[3];
            uint32_t c;
            const FwTile *t, *tw;
            if (!fw_in(w, tx, ty)) {
                c = add(0x0a1a3e, 0x1a2a50, tri(sx + sy + (int)b->frame) / 8);
                row[sx] = litc(c, gSky.amb);
                continue;
            }
            t = fw_ctile(w, tx, ty);
            tw = t;
            if (z >= 3) {
                /* coastlines and the edges of forests wander inside their tiles */
                Xw = X + (vnoise(X, Y, 11) - 128) * 90 / 128;
                Yw = Y + (vnoise(X, Y, 12) - 128) * 90 / 128;
                tw = tile_at(w, Xw, Yw);
                if (t->building || (t->flags & TF_ROAD) || t->terrain == T_FARM || tw->terrain == T_FARM)
                    tw = t, Xw = X, Yw = Y;
            }
            c = ground(w, tw, Xw, Yw, tx * z + lx, ty * z + ly, z, b->frame, &emit);
            if (z >= 3 && !emit && !is_wet(tw->terrain) && tw->terrain != T_ICE && !t->building) {
                /* terraces: contour lines of the smooth height field become
                   cliffs facing south, with rock in layers and a shadow below */
                int h0 = height_at(Xw, Yw), l0 = h0 < 97 ? 0 : (h0 - 97) / 13 + 1, d = 120 + 40 * (z >= 8), hit = 0;
                for (int k = 1; k <= 6 && !hit; k++) {
                    int hu = height_at(Xw, Yw - d * k / 6);
                    if (hu >= 97 && (hu - 97) / 13 + 1 > l0) hit = k;
                }
                if (hit) {
                    const FwTile *up = tile_at(w, Xw, Yw - d * hit / 6);
                    uint32_t rock = cliff_rock(up->biome, up->terrain);
                    int f = (hit - 1) * 256 / 6;
                    if (hit == 1) {
                        int e2 = 0;
                        c = shade(ground(w, up, Xw, Yw - 60, tx * z + lx, ty * z + ly, z, b->frame, &e2), 22);
                    } else {
                        c = shade(rock, 16 - f / 7 - (((ty * z + ly) / (z >= 8 ? 3 : 2)) % 3 == 0 ? 12 : 0));
                        if ((fh((tx * z + lx) / 2, 0, 33) & 7) == 0) c = shade(c, -20);
                    }
                } else if (gSky.day > 30) {
                    int hs = height_at(Xw, Yw - d - 40);
                    if (hs >= 97 && (hs - 97) / 13 + 1 > l0) c = shade(c, -26);
                }
            }
            if ((t->flags & TF_RIVER) && z >= 2 && !is_wet(t->terrain)) {
                int re = 0;
                if (hd_link(w, X >> 4, Y >> 4, TF_RIVER, z >= 6 ? 64 : 96, &re))
                    c = mix(0x3a8ab8, 0x6cbcd0, tri((X + Y) / 4 - (int)b->frame * 6) / 3);
            }
            if ((t->flags & TF_ROAD) && z >= 2) {
                int edge = z >= 4 && (lx == 0 || ly == 0 || lx == z - 1 || ly == z - 1);
                c = mix(c, edge ? 0x5a4026 : 0x8a6a40, z < 3 ? 120 : edge ? 140 : 200);
                if (z >= 6 && (fh(tx * z + lx, ty * z + ly, 19) & 7) == 0) c = shade(c, -10);
            }
            if (t->fire) {
                int f = tri((int)(hash2(tx, ty, 3) & 511) + (int)b->frame * 40 + ly * 60 / (z ? z : 1));
                c = mix(0xd02000, 0xffe060, f);
                emit = 1;
            }
            if (t->building && !t->fire && !objects) {
                if (z >= 4) {
                    char k = kBuild[t->building][ly * 8 / z][lx * 8 / z];
                    if (k != '.') {
                        uint32_t roof = 0xa8402c, gc = 0xffd040;
                        if (t->village) {
                            const FwVillage *vl = &w->vil[t->village - 1];
                            roof = kRoofs[vl->race < 5 ? vl->race : 0];
                            if (vl->patron) gc = fw_god_colour[(vl->patron - 1) % FW_MAX_GODS];
                        }
                        c = build_colour(k, roof, gc, b->frame + (uint32_t)(tx * 3));
                        emit = k == 'g' && gSky.day < 160;
                    }
                } else {
                    static const uint32_t dots[BL_COUNT] = { 0, 0xb06a3a, 0xc07a4a, 0xd8c090, 0xa0a0a8, 0x4a4440,
                                                             0x9a3aa8, 0xffd040, 0xffe080, 0xfff0b0, 0xc09050, 0x505050,
                                                             0x8a6a3a, 0x606060, 0x8a3030, 0xd0a040, 0x7a4a24, 0xb0a0c0,
                                                             0x909098 };
                    c = dots[t->building < BL_COUNT ? t->building : 0];
                }
            }
            if (!emit) {
                light_at(X, Y, L);
                c = litc(c, L);
                if (gSky.day > 40) {
                    /* cloud shadows drifting east (cast south-east of their clouds) */
                    int n = vnoise((X - 700) / 6 + (int)b->frame * 2, (Y - 900) / 6, 77);
                    if (n > 175) c = shade(c, -(n - 175) * gSky.day / 1400);
                }
            }
            /* clouds, seen from high above */
            if (z <= 4 && v->overlay == OV_NONE) {
                int n = vnoise(X / 6 + (int)b->frame * 2, Y / 6, 77);
                if (n > 165) {
                    int fl = n + (vnoise(X / 2 + (int)b->frame * 3, Y / 2, 78) - 128) / 3, a;
                    if (fl > 170) {
                        int lit = vnoise((X + 200) / 6 + (int)b->frame * 2, (Y + 200) / 6, 77) < n;
                        uint32_t cc = litc(lit ? 0xf6f8fc : 0xcad2e0, gSky.amb);
                        a = fl > 205 ? 230 : fl > 185 ? 170 : 100;
                        if (z == 4) a /= 2;
                        c = mix(c, cc, a);
                    }
                }
            }
            /* overlays */
            if (v->overlay == OV_KINGDOMS && t->village) {
                const FwVillage *vl = &w->vil[t->village - 1];
                if (vl->kingdom) {
                    const FwKingdom *k = &w->kin[vl->kingdom - 1];
                    uint32_t kc = (uint32_t)(k->r << 16 | k->g << 8 | k->b);
                    int edge = 0;
                    for (int d = 0; d < 4 && !edge; d++) {
                        int nx = tx + (d == 0) - (d == 1), ny = ty + (d == 2) - (d == 3);
                        if (fw_in(w, nx, ny)) {
                            int nv = fw_ctile(w, nx, ny)->village;
                            if (!nv || w->vil[nv - 1].kingdom != vl->kingdom)
                                edge = z < 3 || (d == 0 && lx == z - 1) || (d == 1 && lx == 0) ||
                                       (d == 2 && ly == z - 1) || (d == 3 && ly == 0);
                        }
                    }
                    c = mix(c, kc, edge ? 230 : 80);
                }
            } else if (v->overlay == OV_FAITH) {
                c = mix(c, 0x202020, 110);
                if (t->village) {
                    const FwVillage *vl = &w->vil[t->village - 1];
                    if (vl->patron)
                        c = mix(c, fw_god_colour[(vl->patron - 1) % FW_MAX_GODS], 60 + vl->faith * 15 / 10);
                }
            } else if (v->overlay == OV_PLAGUE) {
                c = mix(c, 0x101418, 150);
            }
            row[sx] = c;
        }
    }
}

static void *band_main(void *arg)
{
    draw_band(arg);
    return NULL;
}

/* where a point (in tiles) falls on the screen */
void to_screen(const FwView *v, float tx, float ty, int ox, int oy, int *sx, int *sy)
{
    *sx = v->x + (int)((tx - (float)v->cam_x) * (float)v->zoom) - ox;
    *sy = v->y + (int)((ty - (float)v->cam_y) * (float)v->zoom) - oy;
}

static uint32_t strain_colour(int s)
{
    static const uint32_t pal[8] = { 0x60ff60, 0xff6060, 0xffd040, 0x60c0ff, 0xff60ff, 0x60ffd0, 0xffa040, 0xc0c0ff };
    return pal[s & 7];
}

/* ---------------------------------------------------- things on the land */

enum { OB_CREATURE, OB_BUILDING, OB_TREE, OB_PEAK, OB_SPRITE, OB_WARD, OB_GROWTH };
typedef struct {
    int y, x;            /* the foot, on the screen */
    int idx;             /* creature index, or tile x | y << 16 */
    uint8_t type, var;
    const FwSprite *spr; /* OB_SPRITE: a picture from the sheets */
} Obj;
static Obj *gObj;
static int gNObj, gObjCap;
static uint32_t *gMask, gSerial;
static int gMaskN;

static void add_obj(int type, int x, int y, int idx, int var)
{
    if (gNObj == gObjCap) {
        gObjCap = gObjCap ? gObjCap * 2 : 4096;
        gObj = realloc(gObj, sizeof *gObj * (size_t)gObjCap);
    }
    gObj[gNObj++] = (Obj){ y, x, idx, (uint8_t)type, (uint8_t)var, NULL };
}

static int obj_cmp(const void *a, const void *b)
{
    const Obj *p = a, *q = b;
    if (p->y != q->y) return p->y - q->y;
    if (p->x != q->x) return p->x - q->x;
    return p->type - q->type;
}

/* a stamp's shadow on the ground, cast by the sun (or the moon) */
static void cast(const Canvas *c, const FwView *v, const Stamp *s, int fx, int fy, int u, int flip, int lift)
{
    uint32_t serial = ++gSerial;
    int sdx = gSky.sdx, sdy = gSky.sdy, str = gSky.shadow;
    int ww = u + (abs(sdx) * u + 255) / 256, hh = (sdy * u + 255) / 256;
    if (str <= 0)
        return;
    if (hh < 1) hh = 1;
    for (int y = s->y0; y <= s->y1; y++)
        for (int x = s->x0; x <= s->x1; x++) {
            int hgt, gx, gy;
            if (s->a[y][x] != 255)
                continue;
            hgt = (s->fy - y) + lift;
            gx = fx + (flip ? s->fx - x : x - s->fx) * u - u / 2 + (hgt * u * sdx >> 8) - (sdx < 0 ? ww - u : 0);
            gy = fy + (hgt * u * sdy >> 8);
            for (int yy = gy; yy < gy + hh; yy++) {
                if (yy < c->y0 || yy >= c->y1)
                    continue;
                for (int xx = gx; xx < gx + ww; xx++) {
                    uint32_t *m;
                    if (xx < c->x0 || xx >= c->x1)
                        continue;
                    m = &gMask[(size_t)(yy - v->y) * (size_t)v->w + (size_t)(xx - v->x)];
                    if (*m == serial)
                        continue;
                    *m = serial;
                    blend(c, xx, yy, 0x0c1020, str);
                }
            }
        }
}

static Stamp gSt;
static Stamp gTreeCache[B_COUNT][8][2], gBurntCache[8], gPeakCache[8][2];
static uint8_t gTreeOk[B_COUNT][8][2], gBurntOk[8], gPeakOk[8][2];

/* small things about towns and the wild, decided by place: campfires,
   wells, haystacks, bushes, rocks and flowers */
static int decor_at(const FwWorld *w, int tx, int ty)
{
    const FwTile *t = fw_ctile(w, tx, ty);
    uint32_t h = hash2(tx, ty, 0xdec);
    if (t->building || (t->flags & TF_ROAD) || t->fire || is_wet(t->terrain) || t->terrain == T_LAVA)
        return DE_NONE;
    if (t->village) {
        const FwVillage *V = &w->vil[t->village - 1];
        if (tx == V->cx + 1 && ty == V->cy + 1) return DE_WELL;
        if (t->terrain == T_FARM) return h % 7 == 0 ? DE_HAY : DE_NONE;
        if (h % 37 == 0) return DE_CAMPFIRE;
        if (h % 23 == 1) return DE_BARREL;
        if (h % 41 == 2) return DE_TENT;
        return DE_NONE;
    }
    if (t->terrain == T_GRASS || t->terrain == T_HILLS) {
        if (h % 17 == 0) return DE_BUSH;
        if (h % 43 == 1 || (t->terrain == T_HILLS && h % 29 == 2)) return DE_ROCK;
    }
    if (t->terrain == T_SAND && h % 37 == 0) return DE_ROCK;
    return DE_NONE;
}

static void add_spr(const FwSprite *sp, int x, int y, int idx)
{
    if (!sp)
        return;
    add_obj(OB_SPRITE, x, y, idx, 0);
    gObj[gNObj - 1].spr = sp;
}

static const char *const kBiomeNames[B_COUNT] = { "temperate", "desert", "tundra", "jungle", "savanna", "corrupt" };

static uint32_t gFrameNow;

/* a sheet sprite into a stamp, its special colours resolved: the
   kingdom's colour, the god's glow, windows by day or night */
static uint32_t scale_col(uint32_t c, int v, int ref)
{
    int r = clampi((int)(c >> 16 & 255) * v / ref, 0, 255), g = clampi((int)(c >> 8 & 255) * v / ref, 0, 255);
    int b = clampi((int)(c & 255) * v / ref, 0, 255);
    return (uint32_t)(r << 16 | g << 8 | b);
}

typedef struct {
    uint32_t team, god, skin, hair, metal;
    int night;
    uint32_t frame;
} SpriteCtx;

static void sprite_stamp_ctx(Stamp *s, const FwSprite *sp, const SpriteCtx *k);

void sprite_stamp(Stamp *s, const FwSprite *sp, uint32_t team, uint32_t god, int night, uint32_t frame)
{
    SpriteCtx k = { team, god, 0xe0b090, 0x5a3a20, 0xa8acb4, night, frame };
    sprite_stamp_ctx(s, sp, &k);
}

static void sprite_stamp_ctx(Stamp *s, const FwSprite *sp, const SpriteCtx *k)
{
    uint32_t team = k->team, god = k->god, frame = k->frame;
    int night = k->night;
    art_clear(s);
    for (int y = 0; y < sp->h; y++)
        for (int x = 0; x < sp->w; x++) {
            uint32_t p = sp->px[(size_t)y * (size_t)sp->stride + x], col = p & 0xffffff;
            int a = (int)(p >> 24), r = (int)(p >> 16 & 255), g = (int)(p >> 8 & 255), b = (int)(p & 255), emit = a == 254;
            int dx = x - sp->fx + s->fx, dy = y - sp->fy + s->fy;
            if (a < 128 || dx < 0 || dy < 0 || dx >= ST_W || dy >= ST_H)
                continue;
            if (r == 255 && b == 255) col = scale_col(team, g, 200);
            else if (r == 5 && b == 5) col = scale_col(k->skin, g, 200);
            else if (r == 4 && b == 4) col = scale_col(k->hair, g, 200);
            else if (r == 3 && b == 3) col = scale_col(k->metal, g, 200);
            else if (r == 1 && b == 1) col = mix(scale_col(god, g, 220), 0xffffff, tri((int)frame * 10) / 5), emit = 1;
            else if (r == 2 && g == 2 && b == 2) {
                if (night > 64) col = mix(0x3a4a5a, mix(0xffd870, 0xffb040, tri((int)frame * 3) / 2), night), emit = 1;
                else col = 0x3a4a5e;
            }
            s->col[dy][dx] = col;
            s->a[dy][dx] = 255;
            s->emit[dy][dx] = (uint8_t)emit;
            if (dx < s->x0) s->x0 = dx;
            if (dy < s->y0) s->y0 = dy;
            if (dx > s->x1) s->x1 = dx;
            if (dy > s->y1) s->y1 = dy;
        }
}

/* sprites without special colours are converted once */
static const Stamp *sprite_cached(const FwSprite *sp)
{
    static const FwSprite *keys[256];
    static Stamp *vals[256];
    unsigned k = (unsigned)(((uintptr_t)sp >> 4) * 2654435761u) & 255;
    for (int n = 0; n < 256; n++, k = (k + 1) & 255) {
        if (keys[k] == sp)
            return vals[k];
        if (!keys[k]) {
            Stamp *st = calloc(1, sizeof *st);
            if (!st)
                return NULL;
            st->x1 = -1;
            sprite_stamp(st, sp, 0xc03030, 0xffd040, 0, 0);
            keys[k] = sp;
            vals[k] = st;
            return st;
        }
    }
    return NULL;
}

/* a person from the sheets: people, outfit by station and craft, a step of the walk */
static int person_sprite(const FwWorld *w, const FwCreature *k, uint32_t frame, int night, Stamp *st)
{
    static const char *const peoples[5] = { "folk", "folk", "sylvan", "stout", "grim" };
    static const char *const jobs[JOB_COUNT] = { "plain", "farmer", "woodcutter", "miner", "builder", "smith", "priest",
                                                 "soldier", "trader", "fisher", "hunter", "scholar" };
    static const char *const weapons[WP_COUNT] = { "spear", "club", "spear", "axe", "sword", "bow", "sword", "hammer" };
    char nm[48], outfit[24];
    const FwSprite *sp;
    SpriteCtx cx;
    int moving = k->tx != k->x || k->ty != k->y, f = moving ? 1 + ((k->step >> 1) & 1) : 0;
    const FwVillage *home = k->village ? &w->vil[k->village - 1] : NULL;
    if (k->age < 6) snprintf(outfit, sizeof outfit, "child");
    else if (k->flags & CF_RULER) snprintf(outfit, sizeof outfit, "ruler");
    else if (k->flags & (CF_CAPTAIN | CF_CHIEF)) snprintf(outfit, sizeof outfit, "captain");
    else if (k->flags & CF_PROPHET) snprintf(outfit, sizeof outfit, "prophet");
    else if (k->flags & CF_OUTLAW) snprintf(outfit, sizeof outfit, "outlaw");
    else if (k->flags & CF_MISSION) snprintf(outfit, sizeof outfit, "priest");
    else if (k->job == JOB_SOLDIER)
        snprintf(outfit, sizeof outfit, "%s_%s", k->armor ? "guard" : "soldier", weapons[FW_WEAPON_TYPE(k->weapon) % WP_COUNT]);
    else snprintf(outfit, sizeof outfit, "%s", jobs[k->job % JOB_COUNT]);
    snprintf(nm, sizeof nm, "person_%s_%s%d", peoples[k->kind % 5], outfit, f);
    if (!(sp = fw_sprite(nm)))
        return 0;
    memset(&cx, 0, sizeof cx);
    cx.team = art_race_cloth[k->kind % 5];
    cx.god = 0xfff0a0;
    if (home && home->kingdom) cx.team = (uint32_t)(w->kin[home->kingdom - 1].r << 16 | w->kin[home->kingdom - 1].g << 8 | w->kin[home->kingdom - 1].b);
    if (home && home->patron) cx.god = fw_god_colour[(home->patron - 1) % FW_MAX_GODS];
    art_person_colours(k, &cx.skin, &cx.hair);
    cx.metal = k->job == JOB_SOLDIER || (k->flags & (CF_CAPTAIN | CF_RULER | CF_OUTLAW | CF_CHIEF))
                   ? art_material(k->armor ? k->armor - 1 : FW_WEAPON_MAT(k->weapon)) : art_material(MAT_IRON);
    if (k->weapon && !k->armor) cx.metal = art_material(FW_WEAPON_MAT(k->weapon));
    cx.night = night;
    cx.frame = frame;
    sprite_stamp_ctx(st, sp, &cx);
    return 1;
}

/* an animal, monster or great one from the sheets */
static int creature_sprite(const FwCreature *k, uint32_t frame, int night, Stamp *st)
{
    static const char *const names[K_COUNT] = {
        [K_SHEEP] = "sheep", [K_DEER] = "deer", [K_WOLF] = "wolf", [K_BEAR] = "bear", [K_RABBIT] = "rabbit",
        [K_FOX] = "fox", [K_BOAR] = "boar", [K_COW] = "cow", [K_CHICKEN] = "chicken", [K_CAMEL] = "camel",
        [K_PENGUIN] = "penguin", [K_MONKEY] = "monkey", [K_CRAB] = "crab", [K_FISH] = "fish", [K_EAGLE] = "eagle",
        [K_FROG] = "frog", [K_SKELETON] = "skeleton", [K_ZOMBIE] = "zombie", [K_DEMON] = "demon", [K_RIME] = "rime",
        [K_TROLL] = "troll", [K_GOLEM] = "golem", [K_WRAITH] = "wraith", [K_SLIME] = "slime", [K_TREANT] = "treant",
        [K_HARPY] = "harpy", [K_SANDWORM] = "sandworm", [K_SERPENT] = "serpent", [K_DRAGON] = "dragon",
        [K_VISITOR] = "visitor", [K_TITAN] = "titan", [K_PHOENIX] = "phoenix", [K_FORSAKEN] = "forsaken",
        [K_CARAVAN] = "caravan",
    };
    char nm[40];
    const FwSprite *sp;
    int moving = k->tx != k->x || k->ty != k->y, f;
    if (k->kind >= K_COUNT || !names[k->kind])
        return 0;
    f = FW_FLIES(k->kind) ? (int)((frame / 6 + k->id) & 1) : moving ? (k->step >> 1) & 1 : 0;
    snprintf(nm, sizeof nm, "creature_%s%d", names[k->kind], f);
    if (!(sp = fw_sprite(nm)))
        return 0;
    sprite_stamp(st, sp, 0xc03030, 0xffd040, night, frame);
    return 1;
}

static const char *building_sprite(int b, int race)
{
    static const char *const names[BL_COUNT] = { NULL, "hut", "house", "hall", "tower", "ruin", "tumor", "shrine", "temple",
                                                 "cathedral", "granary", "mine", "lumber", "smithy", "barracks", "market",
                                                 "dock", "library", "wall" };
    /* the other peoples' own homes */
    static const char *const homes[3][3] = { { "hut_sylvan", "house_sylvan", "hall_sylvan" }, { "hut_stout", "house_stout", "hall_stout" },
                                             { "hut_grim", "house_grim", "hall_grim" } };
    if (b >= BL_HUT && b <= BL_HALL && race >= K_SYLVAN && race <= K_GRIM) return homes[race - K_SYLVAN][b - BL_HUT];
    return b > 0 && b < BL_COUNT ? names[b] : NULL;
}

static void collect_hd(const FwWorld *w, const FwView *v, int ox, int oy)
{
    int z = v->zoom;
    for (int ty = v->cam_y - 1; ty <= v->cam_y + v->h / z + 4; ty++)
        for (int tx = v->cam_x - 2; tx <= v->cam_x + v->w / z + 2; tx++) {
            const FwTile *t;
            uint32_t h;
            int sx, sy, id = tx | ty << 16;
            if (!fw_in(w, tx, ty))
                continue;
            t = fw_ctile(w, tx, ty);
            sx = v->x + (tx - v->cam_x) * z + z / 2 - ox;
            sy = v->y + (ty - v->cam_y) * z + z - 1 - oy;
            h = hash2(tx, ty, 0x7ee);
            if (t->building) {
                add_obj(OB_BUILDING, sx, sy, id, t->building);
                continue;
            }
            switch (t->terrain) {
            case T_FOREST: {
                const char *bn = kBiomeNames[t->biome % B_COUNT];
                char nm[32];
                snprintf(nm, sizeof nm, "tree_%s", bn);
                if (t->biome == B_TEMPERATE && h % 5 == 0) snprintf(nm, sizeof nm, "pine");
                add_spr(fw_spritef(nm, (int)(h % (strcmp(nm, "pine") ? 6 : 4))), sx + ((int)(h % 7) - 3) * z / 16,
                        sy - (int)(h >> 4 & 3) * z / 16, id);
                if (h & 0x100)
                    add_spr(fw_spritef("bush", (int)(h >> 9 & 3)), sx + ((int)(h >> 12 & 7) - 3) * z / 10, sy + z / 3, id ^ 0x111);
                break;
            }
            case T_MOUNTAIN:
                if (((tx + 2 * ty) % 3 == 0 && h % 2 == 0) || h % 5 == 0)
                    add_spr(fw_spritef(t->height > 200 || t->biome == B_TUNDRA || h % 3 == 0 ? "mountain" : "hill_peak",
                                       (int)(h % 3)), sx + ((int)(h % 5) - 2) * z / 16, sy + z / 4, id);
                break;
            case T_ASH:
                if (h % 3 == 0) add_spr(fw_spritef("burnt", (int)(h % 3)), sx, sy, id);
                break;
            case T_SAND:
                if (t->biome == B_DESERT && h % 23 == 0) add_spr(fw_spritef("tree_desert", (int)(h % 6)), sx, sy, id);
                else if (t->biome == B_DESERT && h % 31 == 1) add_spr(fw_sprite("cactus"), sx, sy, id);
                break;
            case T_SWAMP:
                if (h % 3 == 0) add_spr(fw_sprite("reeds"), sx + ((int)(h % 5) - 2) * z / 16, sy, id);
                break;
            case T_GRASS: case T_HILLS:
                if ((t->biome == B_SAVANNA && h % 19 == 0) || (t->biome != B_DESERT && h % 47 == 0))
                    add_spr(fw_spritef(t->biome == B_SAVANNA ? "tree_savanna" : t->biome == B_TUNDRA ? "tree_tundra" :
                                       t->biome == B_JUNGLE ? "tree_jungle" : t->biome == B_CORRUPT ? "tree_corrupt" : "tree_temperate",
                                       (int)(h % 6)), sx, sy, id);
                break;
            }
            switch (decor_at(w, tx, ty)) {
            case DE_CAMPFIRE: add_spr(fw_spritef("campfire", (int)((gFrameNow / 4 + h) & 1)), sx + z / 4, sy - z / 4, id); break;
            case DE_WELL: add_spr(fw_sprite("well"), sx, sy, id); break;
            case DE_HAY: add_spr(fw_sprite("haystack"), sx, sy - z / 3, id); break;
            case DE_BUSH: add_spr(fw_spritef("bush", (int)(h >> 5 & 3)), sx + ((int)(h % 5) - 2) * z / 8, sy - z / 3, id); break;
            case DE_ROCK: add_spr(fw_spritef("rock", (int)(h >> 5 & 3)), sx + ((int)(h % 5) - 2) * z / 8, sy - z / 4, id); break;
            case DE_TENT: add_spr(fw_sprite("tent"), sx, sy, id); break;
            case DE_BARREL: add_spr(fw_sprite("barrel"), sx + z / 4, sy - z / 3, id); break;
            }
        }
}

static void collect(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy)
{
    int z = v->zoom;
    gNObj = 0;
    for (int i = 0; i < w->ncr; i++) {
        const FwCreature *k = &w->cr[i];
        int sx, sy;
        uint32_t h;
        if (!k->kind || k->x < 0)
            continue;
        to_screen(v, k->x + 0.5f, k->y + 0.5f, ox, oy, &sx, &sy);
        if (sx < c->x0 - 80 || sy < c->y0 - 40 || sx > c->x1 + 80 || sy > c->y1 + 200)
            continue;
        /* a little apart from each other, so a crowd is not a column */
        h = hash2((int)k->id, 0, 0x51);
        if (z >= 4 && FW_IS_PERSON(k->kind)) {
            sx += ((int)(h & 255) - 128) * z / 700;
            sy += ((int)(h >> 8 & 255) - 128) * z / 900;
        }
        add_obj(OB_CREATURE, sx, sy + z / 2, i, 0);
    }
    for (int i = 0; i < FW_MAX_WARDS; i++) {
        const FwWard *W = &w->pan.ward[i];
        int sx, sy;
        if (!W->alive)
            continue;
        to_screen(v, W->x + 0.5f, W->y + 1.0f, ox, oy, &sx, &sy);
        if (sx > c->x0 - 60 && sy > c->y0 - 20 && sx < c->x1 + 60 && sy < c->y1 + 100) add_obj(OB_WARD, sx, sy - 1, i, 0);
    }
    if (z >= 6 && fw_sheets_init()) {
        const FwSprite *sp;
        int x16, y16, size, got;
        for (int i = 0; (got = pv_growth(w, i, &x16, &y16, &sp, &size)) >= 0; i++) {
            int sx, sy;
            if (!got || !sp)
                continue;
            to_screen(v, (float)x16 / 16.0f, (float)y16 / 16.0f, ox, oy, &sx, &sy);
            if (sx < c->x0 - 60 || sy < c->y0 - 20 || sx > c->x1 + 60 || sy > c->y1 + 100)
                continue;
            add_obj(OB_GROWTH, sx, sy, (x16 / 16) | (y16 / 16) << 16, size);
            gObj[gNObj - 1].spr = sp;
        }
        for (int i = 0; i < FW_MAX_SEALS; i++) {
            const FwSeal *S = &w->pan.seal[i];
            int sx, sy;
            if (!S->alive)
                continue;
            to_screen(v, S->x + 0.5f, S->y + 1.2f, ox, oy, &sx, &sy);
            if (sx < c->x0 - 60 || sy < c->y0 - 20 || sx > c->x1 + 60 || sy > c->y1 + 100)
                continue;
            add_obj(OB_GROWTH, sx, sy, S->x | S->y << 16, 16);
            gObj[gNObj - 1].spr = fw_sprite(S->spent ? "seal1" : "seal0");
        }
    }
    if (z < 6)
        return;
    if (z >= 16 && fw_sheets_init()) {
        collect_hd(w, v, ox, oy);
        return;
    }
    for (int ty = v->cam_y - 1; ty <= v->cam_y + v->h / z + 5; ty++)
        for (int tx = v->cam_x - 3; tx <= v->cam_x + v->w / z + 3; tx++) {
            const FwTile *t;
            uint32_t h;
            int sx, sy;
            if (!fw_in(w, tx, ty))
                continue;
            t = fw_ctile(w, tx, ty);
            sx = v->x + (tx - v->cam_x) * z + z / 2 - ox;
            sy = v->y + (ty - v->cam_y) * z + z - 1 - oy;
            h = hash2(tx, ty, 0x7ee);
            if (t->building) {
                add_obj(OB_BUILDING, sx, sy, tx | ty << 16, t->building);
                continue;
            }
            switch (t->terrain) {
            case T_FOREST:
                add_obj(OB_TREE, sx + (int)(h % 5) * z / 8 - z / 4, sy - (int)(h >> 4 & 3) * z / 8, tx | ty << 16, 0);
                if (t->biome == B_JUNGLE && (h & 64))
                    add_obj(OB_TREE, sx - z / 3, sy - z / 2, (tx | ty << 16) ^ 0x5a5a, 0);
                break;
            case T_GRASS: case T_HILLS:
                if ((t->biome == B_SAVANNA && h % 31 == 0) || (t->biome != B_DESERT && t->biome != B_SAVANNA && h % 41 == 0))
                    add_obj(OB_TREE, sx + (int)(h % 5) * z / 8 - z / 4, sy, tx | ty << 16, 0);
                break;
            case T_SAND:
                if (t->biome == B_DESERT && h % 61 == 0) add_obj(OB_TREE, sx, sy, tx | ty << 16, 0);
                break;
            case T_ASH:
                if (h % 3 == 0) add_obj(OB_TREE, sx, sy, tx | ty << 16, 1);
                break;
            case T_MOUNTAIN:
                if (h % 2) add_obj(OB_PEAK, sx + (int)(h % 3) - 1, sy + z / 3, tx | ty << 16, 0);
                break;
            }
        }
}

static void draw_objects(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy, uint32_t frame)
{
    int z = v->zoom, ub = z / 6 < 1 ? 1 : z / 6, night = 256 - gSky.day;
    if (gMaskN < v->w * v->h) {
        gMaskN = v->w * v->h;
        gMask = realloc(gMask, sizeof *gMask * (size_t)gMaskN);
        memset(gMask, 0, sizeof *gMask * (size_t)gMaskN);
        gSerial = 0;
    }
    gFrameNow = frame;
    collect(w, v, c, ox, oy);
    qsort(gObj, (size_t)gNObj, sizeof *gObj, obj_cmp);
    for (int n = 0; n < gNObj; n++) {
        const Obj *o = &gObj[n];
        const Stamp *s = &gSt;
        int L[3], tx, ty, u = ub, flip = 0, lift = 0, tint_t = 0, alpha = 255, flash = 0;
        uint32_t tint = 0;
        const FwCreature *k = NULL;
        if (o->type == OB_CREATURE) {
            k = &w->cr[o->idx];
            tx = k->x;
            ty = k->y;
        } else {
            tx = o->idx & 0xffff;
            ty = o->idx >> 16 & 0x7fff;
        }
        if (o->type == OB_GROWTH) {
            light_at(tx * 256 + 128, ty * 256 + 128, L);
            spr_draw(c, o->spr, o->x - o->spr->fx * z * o->var / 256, o->y - o->spr->fy * z * o->var / 256, z * o->var, 256, 0, 0, L, 255);
            continue;
        }
        if (o->type == OB_WARD) {
            light_at(w->pan.ward[o->idx].x * 256 + 128, w->pan.ward[o->idx].y * 256 + 128, L);
            pv_ward(w, v, c, o->idx, o->x, o->y, L, frame);
            continue;
        }
        light_at(tx * 256 + 128, ty * 256 + 128, L);
        switch (o->type) {
        case OB_SPRITE:
            s = sprite_cached(o->spr);
            if (!s)
                continue;
            u = z / 16 < 1 ? 1 : z / 16;
            flip = (int)(hash2(o->idx, 0, 0xf11) & 1) && o->spr->w < 32;
            break;
        case OB_TREE: {
            const FwTile *t = fw_ctile(w, clampi(tx, 0, w->w - 1), clampi(ty, 0, w->h - 1));
            uint32_t h = hash2(o->idx, 0, 0x7e1);
            int var = (int)(h & 7), sway = tri((int)frame * 2 + (int)(h >> 3 & 511)) > 210, bi = t->biome % B_COUNT;
            if (o->var) {
                if (!gBurntOk[var]) art_tree(&gBurntCache[var], bi, (uint32_t)var, 0, 1), gBurntOk[var] = 1;
                s = &gBurntCache[var];
            } else {
                if (!gTreeOk[bi][var][sway]) art_tree(&gTreeCache[bi][var][sway], bi, (uint32_t)var * 977u + (uint32_t)bi, sway, 0), gTreeOk[bi][var][sway] = 1;
                s = &gTreeCache[bi][var][sway];
            }
            flip = (int)(h >> 12 & 1);
            break;
        }
        case OB_PEAK: {
            const FwTile *t = fw_ctile(w, tx, ty);
            uint32_t h = hash2(tx, ty, 0x9ea);
            int var = (int)(h & 7), snow = t->biome == B_TUNDRA || t->height > 215 || (h >> 5) % 4 == 0;
            if (!gPeakOk[var][snow]) art_peak(&gPeakCache[var][snow], (uint32_t)var, snow), gPeakOk[var][snow] = 1;
            s = &gPeakCache[var][snow];
            flip = (int)(h >> 9 & 1);
            break;
        }
        case OB_BUILDING: {
            const FwTile *t = fw_ctile(w, tx, ty);
            uint32_t roof = kRoofs[0], gc = 0xffd040, flag = 0xc03030;
            if (t->village) {
                const FwVillage *vl = &w->vil[t->village - 1];
                roof = kRoofs[vl->race < 5 ? vl->race : 0];
                if (vl->patron) gc = fw_god_colour[(vl->patron - 1) % FW_MAX_GODS];
                if (vl->kingdom) {
                    const FwKingdom *K = &w->kin[vl->kingdom - 1];
                    flag = (uint32_t)(K->r << 16 | K->g << 8 | K->b);
                    roof = mix(roof, flag, 60);
                }
            }
            {
                const char *nm = z >= 16 ? building_sprite(o->var, t->village ? w->vil[t->village - 1].race : 0) : NULL;
                const FwSprite *sp = nm ? fw_sprite(nm) : NULL;
                if (sp) {
                    sprite_stamp(&gSt, sp, flag, gc, night, frame + (uint32_t)(tx * 7 + ty * 3));
                    u = z / 16 < 1 ? 1 : z / 16;
                } else {
                    art_building(&gSt, o->var, roof, gc, flag, frame + (uint32_t)(tx * 7 + ty * 3), night);
                }
            }
            if (t->fire) tint = 0x301008, tint_t = 120;
            break;
        }
        case OB_CREATURE: {
            int sx = o->x, sy = o->y;
            if (v->overlay == OV_PLAGUE) {
                if (k->strain) disc(c, sx, sy - z / 2, z < 3 ? 1 : 2, strain_colour(k->strain), 255, 1);
                continue;
            }
            if (k->kind == K_TORNADO) {
                int hgt = (6 + k->level * 2) * z;
                for (int yy = 0; yy < hgt; yy++) {
                    int wdt = z / 2 + yy * (2 + k->level) * z / (2 * hgt) + 1;
                    int sw = (int)(sinf((float)(yy + (int)frame * 3) * 0.25f) * (float)z * 0.6f);
                    for (int xx = -wdt; xx <= wdt; xx++) {
                        int stripe = tri((xx * 40) + (int)frame * 30 + yy * 12);
                        blend(c, sx + xx + sw, sy - z / 2 - yy, litc(stripe > 128 ? 0xd8d8e0 : 0x8a8a9a, L), 150);
                    }
                }
                continue;
            }
            if (k->kind == K_METEOR || k->kind == K_SUNFALL) {
                int up = k->carry * z * (k->kind == K_SUNFALL ? 3 : 2);
                int mx = sx + up / 2, my = sy - z / 2 - up, r = k->kind == K_SUNFALL ? 2 + z : 1 + z / 2;
                for (int st = 0; st < 14; st++)
                    disc(c, mx + st * z / 2, my - st * z, r - st / 5 > 0 ? r - st / 5 : 1,
                         k->kind == K_SUNFALL ? 0xfff0a0 : 0xff8030, 220 - st * 14, 1);
                disc(c, mx, my, r, 0xffffff, 255, 1);
                if ((frame / 4) & 1)
                    ring(c, sx, sy - z / 2, (k->kind == K_SUNFALL ? 14 : 3 + k->level) * z, 0, 0xff4020, 140);
                continue;
            }
            if (z < 4) {
                int race = FW_IS_PERSON(k->kind) ? k->kind : 0;
                uint32_t col = race ? art_race_cloth[race] : FW_IS_MONSTER(k->kind) ? 0xe02020 :
                               k->kind == K_BOAT ? 0x7a4a24 : 0xe8e8e8;
                int sz = k->kind >= K_DRAGON && k->kind <= K_FORSAKEN ? 2 : 1;
                if (race && k->village && w->vil[k->village - 1].kingdom) {
                    const FwKingdom *K = &w->kin[w->vil[k->village - 1].kingdom - 1];
                    col = (uint32_t)(K->r << 16 | K->g << 8 | K->b);
                }
                fill(c, sx - sz / 2, sy - z / 2 - sz / 2, sz + (z > 2), sz + (z > 2), litc(col, L));
                continue;
            }
            if (FW_IS_PERSON(k->kind) && z >= 16 && person_sprite(w, k, frame, night, &gSt)) {
                u = z / 16;
            } else if (FW_IS_PERSON(k->kind)) {
                ArtLook look = { art_race_cloth[k->kind], sh_dark(art_race_cloth[k->kind]), 0 };
                if (k->village) {
                    const FwVillage *vl = &w->vil[k->village - 1];
                    if (vl->kingdom) {
                        const FwKingdom *K = &w->kin[vl->kingdom - 1];
                        look.cloth = (uint32_t)(K->r << 16 | K->g << 8 | K->b);
                        look.cloth2 = (uint32_t)(K->r2 << 16 | K->g2 << 8 | K->b2);
                    }
                    if (vl->patron) look.god = fw_god_colour[(vl->patron - 1) % FW_MAX_GODS];
                }
                art_person(&gSt, k, &look, frame, z >= 12);
                u = z >= 16 ? z / 16 : z >= 12 ? z / 12 : 1;
            } else if (k->kind == K_BOAT && z >= 16 && fw_spritef("boat", 0)) {
                uint32_t team = 0xc03030;
                if (k->kingdom && k->kingdom <= FW_MAX_KINGDOMS && w->kin[k->kingdom - 1].alive) {
                    const FwKingdom *K = &w->kin[k->kingdom - 1];
                    team = (uint32_t)(K->r << 16 | K->g << 8 | K->b);
                }
                sprite_stamp(&gSt, fw_spritef("boat", (int)(frame / 12 + k->id) & 1), team, 0, night, frame);
                u = z / 16;
                lift = -(tri((int)frame * 20 + (int)k->id * 50) / 128);
            } else if (z >= 16 && creature_sprite(k, frame, night, &gSt)) {
                u = z / 16;
                if (k->kind == K_TITAN || (k->traits & TR_GIANT)) u *= 2;
                if (FW_FLIES(k->kind)) lift = 4 + tri((int)frame * 16 + (int)k->id * 40) / 64;
                if (k->kind == K_WRAITH) alpha = 170;
                if (k->kind == K_FISH || k->kind == K_SERPENT || k->kind == K_SANDWORM) alpha = 210;
            } else {
                art_creature(&gSt, k, frame);
                u = z >= 12 ? z / 12 : 1;
                if (k->kind == K_DRAGON || k->kind == K_TROLL || k->kind == K_TREANT || (k->traits & TR_GIANT)) u *= 2;
                if (k->kind == K_TITAN) u *= 3;
                if (FW_FLIES(k->kind)) lift = 4 + tri((int)frame * 16 + (int)k->id * 40) / 64;
                if (k->kind == K_BOAT) lift = -(tri((int)frame * 20 + (int)k->id * 50) / 128);
                if (k->kind == K_WRAITH) alpha = 170;
                if (k->kind == K_FISH || k->kind == K_SERPENT || k->kind == K_SANDWORM) alpha = 210;
            }
            flip = !k->dir;
            if (k->strain) tint = 0x70c040, tint_t = 90;
            if (k->traits & TR_MAD) tint = FW_IS_ANIMAL(k->kind) ? 0x1c0c28 : 0xb040c0, tint_t = FW_IS_ANIMAL(k->kind) ? 170 : 70;
            if (k->flags & CF_DEAD) tint = 0xb8dcff, tint_t = 170, alpha = 150 + tri((int)frame * 4) / 6;   /* the honoured dead */
            if (k->id == w->pan.giant) u *= 3, tint = 0x5a7a40, tint_t = 60;                          /* moss on its shoulders */
            flash = k->hurt > 3;
            break;
        }
        }
        if (s->x1 < 0)
            continue;
        if (o->type != OB_CREATURE || (k->kind != K_FISH && k->kind != K_SERPENT))
            cast(c, v, s, o->x, o->y, u, flip, lift > 0 ? lift : 0);
        blit(c, s, o->x, o->y - lift * u, u, flip, L, tint, tint_t, flash, alpha);
        if (k && z >= 4) {
            int top = o->y - lift * u - (s->fy - s->y0) * u;
            if (k->flags & CF_PROPHET)
                disc(c, o->x, top + 2 * u, 4 * u + 2, 0xfff0a0, 70 + tri((int)frame * 12) / 4, 1);
            if (k->traits & TR_BLESSED)
                for (int xx = -2 * u; xx <= 2 * u; xx++)
                    glow(c, o->x + xx, top - 2, 0xffe060, 120 + tri((int)frame * 20) / 4);
            if (k->kind == K_VISITOR && (frame / 3) % 3 == 0)
                for (int yy = 0; yy < lift * u; yy++)
                    for (int xx = -yy / 3; xx <= yy / 3; xx++)
                        glow(c, o->x + xx, o->y - lift * u + yy, 0x40ff80, 60);
        }
    }
}

/* banners at capitals, prayers as light, faith numbers */
static void draw_villages(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy, uint32_t frame)
{
    int z = v->zoom;
    /* the gods' beacons: a pillar of their colour, where their faithful gather */
    for (int g = 0; g < FW_MAX_GODS; g++) {
        const FwGod *G = &w->god[g];
        int sx, sy, hgt = 40 + z * 8;
        if (G->beacon_until <= w->tick)
            continue;
        to_screen(v, G->beacon_x + 0.5f, G->beacon_y + 0.5f, ox, oy, &sx, &sy);
        for (int yy = 0; yy < hgt; yy++)
            for (int xx = -3; xx <= 3; xx++)
                glow(c, sx + xx, sy - yy, fw_god_colour[g],
                     (hgt - yy) * (60 + tri((int)frame * 10 + yy * 8) / 6) / hgt * (4 - abs(xx)) / 4);
        ring(c, sx, sy, z + 2 + (int)(frame % 20) / 4, 1, fw_god_colour[g], 120);
    }
    for (int i = 0; i < FW_MAX_VILLAGES; i++) {
        const FwVillage *V = &w->vil[i];
        int sx, sy;
        if (!V->alive)
            continue;
        to_screen(v, V->cx + 0.5f, V->cy + 0.5f, ox, oy, &sx, &sy);
        if (sx < c->x0 - 30 || sy < c->y0 - 30 || sx > c->x1 + 30 || sy > c->y1 + 80)
            continue;
        if (V->capital && V->kingdom) {
            const FwKingdom *K = &w->kin[V->kingdom - 1];
            uint32_t c1 = (uint32_t)(K->r << 16 | K->g << 8 | K->b), c2 = (uint32_t)(K->r2 << 16 | K->g2 << 8 | K->b2);
            int pole = 6 + z * 2, fw = 4 + z, fh = 3 + z / 2;
            fill(c, sx + z / 2, sy - pole, 1, pole, 0x5a3a20);
            for (int yy = 0; yy < fh; yy++)
                for (int xx = 0; xx < fw; xx++) {
                    int wave = (int)(sinf((float)xx * 0.6f + (float)frame * 0.3f) * 1.5f);
                    uint32_t col = c1;
                    switch (K->flag) {
                    case 1: col = yy < fh / 2 ? c1 : c2; break;
                    case 2: col = xx < fw / 2 ? c1 : c2; break;
                    case 3: col = (xx + yy) % 4 < 2 ? c1 : c2; break;
                    case 4: col = yy == fh / 2 || xx == fw / 3 ? c2 : c1; break;
                    case 5: col = abs(xx - fw / 2) + abs(yy - fh / 2) < fh / 2 ? c2 : c1; break;
                    case 6: col = yy % 2 ? c2 : c1; break;
                    case 7: col = xx == yy || xx == fw - 1 - yy ? c2 : c1; break;
                    }
                    put(c, sx + z / 2 + 1 + xx, sy - pole + yy + wave * xx / fw, col);
                }
        }
        if (V->prayer && v->overlay != OV_PLAGUE) {
            /* a column of soft light rising from the praying town */
            int hgt = 20 + z * 4;
            for (int yy = 0; yy < hgt; yy++)
                for (int xx = -2; xx <= 2; xx++)
                    glow(c, sx + xx, sy - yy, 0xfff0b0,
                         (hgt - yy) * (40 + tri((int)frame * 8 + yy * 6) / 8) / hgt * (3 - abs(xx)) / 3);
        }
        if (v->overlay == OV_FAITH && V->patron) {
            char s[8];
            snprintf(s, sizeof s, "%u", V->faith);
            text_c(c, sx - fw_text_width(s) / 2, sy + z + 2, s, fw_god_colour[(V->patron - 1) % FW_MAX_GODS]);
        }
    }
}

static void draw_particles(const FwView *v, const Canvas *c, int ox, int oy)
{
    int z = v->zoom;
    for (int i = 0; i < gNP; i++) {
        const Particle *p = &gP[i];
        int sx, sy, a = (int)(255 * p->life / p->max);
        to_screen(v, p->x, p->y - p->z, ox, oy, &sx, &sy);
        switch (p->type) {
        case PT_SPARK: case PT_EMBER:
            glow(c, sx, sy, p->col, a);
            if (z >= 4) glow(c, sx + 1, sy, p->col, a / 2);
            break;
        case PT_BLOOD:
            blend(c, sx, sy, p->col, a);
            break;
        case PT_SMOKE: case PT_CLOUD: {
            int r = (int)((1.0f - p->life / p->max) * (float)(p->type == PT_CLOUD ? 4 : 2) * (float)z) + 1;
            disc(c, sx, sy, r, p->col, a / 3, 0);
            break;
        }
        case PT_DUST:
            blend(c, sx, sy, p->col, a / 2);
            break;
        case PT_DROP: case PT_ACID:
            line(c, sx, sy, sx - 1, sy - 3 - z / 4, p->col, p->type == PT_DROP ? 110 : 180, 0);
            break;
        case PT_SNOW:
            blend(c, sx, sy, 0xffffff, a > 200 ? 220 : a);
            if (z >= 8) blend(c, sx + 1, sy, 0xffffff, a / 2);
            break;
        case PT_MOTE: case PT_PRAYER:
            glow(c, sx, sy, p->col, a);
            glow(c, sx + 1, sy, p->col, a / 3);
            glow(c, sx, sy + 1, p->col, a / 3);
            break;
        case PT_RING: {
            float t = 1.0f - p->life / p->max;
            ring(c, sx, sy, (int)(t * (float)(p->size + 1) * (float)z * 1.5f) + 1, 1 + z / 4, p->col, a);
            break;
        }
        case PT_BOLT: {
            /* a jagged bolt from the sky; it flickers */
            int x1, y1, tx, ty, bx, by;
            uint32_t seed = (uint32_t)p->size * 2654435761u;
            if (((int)p->life & 1) == 0)
                break;
            to_screen(v, p->x2, p->y2, ox, oy, &tx, &ty);
            x1 = tx;
            y1 = ty;
            for (int s = 1; s <= 10; s++) {
                int nx = tx + (sx - tx) * s / 10 + (s < 10 ? (int)((seed >> (s * 3)) % 9) - 4 : 0);
                int ny = ty + (sy - ty) * s / 10;
                line(c, x1, y1, nx, ny, p->col, 255, 1);
                line(c, x1 + 1, y1, nx + 1, ny, 0x6080ff, 120, 1);
                x1 = nx;
                y1 = ny;
            }
            bx = sx;
            by = sy;
            disc(c, bx, by, 2 + z, 0xc0d0ff, a, 1);
            break;
        }
        case PT_BEAM: {
            int tx, ty, lift = (int)(p->z * (float)z);
            to_screen(v, p->x2, p->y2, ox, oy, &tx, &ty);
            line(c, sx, sy + (int)(p->z * (float)z) - lift, tx, ty, p->col, a, 1);
            line(c, sx + 1, sy, tx + 1, ty, p->col, a / 2, 1);
            break;
        }
        }
    }
}

/* ----------------------------------------------------------------- minimap */

void fw_minimap_rect(const FwView *v, int *x, int *y, int *w, int *h)
{
    *w = v->w / 4 < 200 ? v->w / 4 : 200;
    *h = *w * 5 / 8;
    *x = v->x + v->w - *w - 6;
    *y = v->y + v->h - *h - 6;
}

int fw_minimap_hit(const FwWorld *w, const FwView *v, int px, int py, int *tx, int *ty)
{
    int x, y, mw, mh;
    if (!v->minimap)
        return 0;
    fw_minimap_rect(v, &x, &y, &mw, &mh);
    if (px < x || py < y || px >= x + mw || py >= y + mh)
        return 0;
    *tx = (px - x) * w->w / mw;
    *ty = (py - y) * w->h / mh;
    return 1;
}

static void draw_minimap(const FwWorld *w, const FwView *v, const Canvas *c, uint32_t frame)
{
    int x, y, mw, mh;
    fw_minimap_rect(v, &x, &y, &mw, &mh);
    fill(c, x - 2, y - 2, mw + 4, mh + 4, 0x000000);
    fill(c, x - 1, y - 1, mw + 2, mh + 2, 0xdddddd);
    for (int yy = 0; yy < mh; yy++)
        for (int xx = 0; xx < mw; xx++) {
            int tx = xx * w->w / mw, ty = yy * w->h / mh;
            const FwTile *t = fw_ctile(w, tx, ty);
            uint32_t col = biome_tint(kTerrain[t->terrain], t->terrain, t->biome);
            if (t->terrain == T_DEEP || t->terrain == T_SHALLOW) col = mix(0x10306e, 0x4a8ad6, t->height * 256 / 90);
            if (t->village && w->vil[t->village - 1].kingdom) {
                const FwKingdom *K = &w->kin[w->vil[t->village - 1].kingdom - 1];
                col = mix(col, (uint32_t)(K->r << 16 | K->g << 8 | K->b), 150);
            }
            if (t->fire) col = 0xff6020;
            put(c, x + xx, y + yy, col);
        }
    pv_minimap(w, c, x, y, mw, mh, frame);
    {
        int vx = x + v->cam_x * mw / w->w, vy = y + v->cam_y * mh / w->h;
        int vw = v->w / v->zoom * mw / w->w, vh = v->h / v->zoom * mh / w->h;
        uint32_t col = (frame / 10) & 1 ? 0xffffff : 0xffe040;
        for (int i = 0; i <= vw; i++) { put(c, vx + i, vy, col); put(c, vx + i, vy + vh, col); }
        for (int i = 0; i <= vh; i++) { put(c, vx, vy + i, col); put(c, vx + vw, vy + i, col); }
    }
}

/* ------------------------------------------------------------------ the map */

void fw_render_map(const FwWorld *w, const FwView *v, uint32_t *px, int stride, uint32_t frame)
{
    Canvas c = { px, stride, v->x, v->y, v->x + v->w, v->y + v->h };
    pthread_t th[32];
    Band bands[32];
    int started[32];
    int k = v->threads < 1 ? 1 : v->threads > 32 ? 32 : v->threads;
    int ox = 0, oy = 0;
    if (gShake > 0.5f) {
        ox = (int)((frand() - 0.5f) * gShake);
        oy = (int)((frand() - 0.5f) * gShake);
    }
    if (!gLatOk)
        lattice_init();
    fwr_colours(w);
    compute_sky(w, v);
    compute_light(w, v);
    /* the land, in bands on every core */
    for (int i = 0; i < k; i++) {
        bands[i] = (Band){ w, v, px, stride, v->h * i / k, v->h * (i + 1) / k, ox, oy, frame };
        started[i] = i < k - 1 && pthread_create(&th[i], NULL, band_main, &bands[i]) == 0;
        if (!started[i])
            draw_band(&bands[i]);
    }
    for (int i = 0; i < k - 1; i++)
        if (started[i])
            pthread_join(th[i], NULL);

    /* the land makes its own small effects: sparks over fires, smoke over lava */
    if (gNP < MAX_PARTICLES - 200) {
        int vx0 = v->cam_x, vy0 = v->cam_y, vx1 = vx0 + v->w / v->zoom + 1, vy1 = vy0 + v->h / v->zoom + 1;
        for (int n = 0; n < 60; n++) {
            int tx = vx0 + (int)(frand() * (float)(vx1 - vx0)), ty = vy0 + (int)(frand() * (float)(vy1 - vy0));
            const FwTile *t;
            Particle *p;
            if (!fw_in(w, tx, ty))
                continue;
            t = fw_ctile(w, tx, ty);
            if (t->fire) {
                int smoke = frand() < 0.5f;
                if ((p = spawn(smoke ? PT_SMOKE : PT_EMBER, tx + frand(), ty + frand(), 40, smoke ? 0x3a3434 : 0xffa030)))
                    p->vz = 0.05f + frand() * 0.05f;
            } else if (t->terrain == T_LAVA && frand() < 0.15f) {
                if ((p = spawn(PT_SMOKE, tx + frand(), ty + frand(), 60, 0x5a4a44))) p->vz = 0.03f;
            } else if (t->acid && frand() < 0.1f) {
                if ((p = spawn(PT_MOTE, tx + frand(), ty + frand(), 30, 0x90e040))) p->vz = 0.02f;
            }
            /* weather: snow in the cold, rain where the land is wet */
            if ((w->era == ERA_FROST || t->biome == B_TUNDRA || t->terrain == T_SNOW) && frand() < 0.35f) {
                if ((p = spawn(PT_SNOW, tx + frand(), ty + frand() - 2, 200, 0xffffff))) {
                    p->z = 4 + frand() * 4;
                    p->vz = -0.025f - frand() * 0.015f;
                    p->x2 = frand() * 6;
                }
            } else if (t->wet > 40 && frand() < 0.5f) {
                if ((p = spawn(PT_DROP, tx + frand(), ty + frand(), 40, 0xa8c4f0))) {
                    p->z = 5 + frand() * 3;
                    p->vz = -0.3f;
                    p->vx = -0.03f;
                }
            }
        }
    }

    pv_ground(w, v, &c, ox, oy, frame);
    draw_objects(w, v, &c, ox, oy, frame);
    draw_villages(w, v, &c, ox, oy, frame);
    pv_over_map(w, v, &c, ox, oy, frame);
    draw_names(w, v, &c, ox, oy, frame);
    draw_particles(v, &c, ox, oy);
    step_particles();

    if (gFlash > 0)
        for (int sy = 0; sy < v->h; sy++)
            for (int sx = 0; sx < v->w; sx++)
                glow(&c, v->x + sx, v->y + sy, 0xffffff, (int)(gFlash * 255));
    if (!v->backdrop) {
        if (v->minimap)
            draw_minimap(w, v, &c, frame);
        draw_era(w, v, &c);
        draw_toasts(v, &c);
        pv_hud(w, v, &c, frame);
    }
}

/* ------------------------------------------------------------------ icons */

/* 12x12 icons, drawn at 2x. Letters are colours (see icon_colour). */
static const char *const kIcons[P_COUNT][12] = {
    [P_INSPECT] = { "....kkkk....", "...kwwwwk...", "..kwcccwwk..", "..kwccccwk..", "..kwccccwk..",
                    "..kwwccwwk..", "...kwwwwkk..", "....kkkkkkk.", "........kkk.", ".........kkk",
                    "..........kk", "............" },
    [P_RAISE] = { ".....kk.....", "....kwwk....", "...kwwwwk...", "..kwwwwwwk..", ".kkkkwwkkkk.",
                  "....kwwk....", ".....gg.....", "....gggg....", "...gGggGgg..", "..gggGggGgg.",
                  ".gGggggggGg.", "bbbbbbbbbbbb" },
    [P_LOWER] = { "....kwwk....", "....kwwk....", ".kkkkwwkkkk.", "..kwwwwwwk..", "...kwwwwk...",
                  "....kwwk....", ".....kk.....", "............", "bbbbb..bbbbb", "bbbbbBBbbbbb",
                  "bbbBBBBBBbbb", "bbbbbbbbbbbb" },
    [P_FOREST] = { ".....G......", "....GgG.....", "...GgggG....", "..GgggggG.G.", "...GgggG.GgG",
                   "..GgggggGggG", ".GgggggggGgG", "....bb..GggG", "....bb....b.", "....bb....b.",
                   "..gggggggggg", "............" },
    [P_WATER] = { ".....B......", ".....B......", "....BcB.....", "....BcB.....", "...BccBB....",
                  "...BcccB....", "..BccccBB...", "..BcwcccB...", "..BcwcccB...", "...BcccB....",
                  "....BBB.....", "............" },
    [P_SAND] = { "............", "............", "............", "......dd....", "....dddddd..",
                 "..dddddddddd", ".ddddDdddddd", "dddDddddddDd", "ddddddDddddd", "dDddddddddDd",
                 "dddddddddddd", "............" },
    [P_LAVA] = { "............", "...kkkkk....", "..kSSSSSk...", ".kSSoSSSSk..", ".kSoyoSSSk..",
                 "kSSSoSSSSSk.", "kSSSSSSoSSk.", "korrrrrrrok.", "oyrryyrryro.", "rryyrrrryyrr",
                 "orrrrooorrro", "............" },
    [P_VOLCANO] = { ".....SS.....", "....SrrS....", "...S.oo.S...", "......o.....", ".....kok....",
                    "....kkokk...", "...kkkrkkk..", "..kkkkokkkk.", ".kkkrkkkkkk.", "kkkkkkkrkkkk",
                    "kkkkkkkkkkkk", "............" },
    [P_EARTHQUAKE] = { "bbbbbbbbbbbb", "bbbbbkbbbbbb", "bbbbkkbbbbbb", "bbbbbkkbbbbb", "gggggkkggggg",
                       "ggggkkgggggg", "gggkkggggggg", "ggggkkgggggg", "gggggkkggggg", "ggggkkgggggg",
                       "gggkgggggggg", "............" },
    [P_RAIN] = { "...llllll...", ".llwwwwwwll.", "lwwwwwwwwwwl", "lwwwwwwwwwwl", ".llllllllll.",
                 "............", "..B...B...B.", ".B...B...B..", "............", "...B...B...B",
                 "..B...B...B.", "............" },
    [P_ACID_RAIN] = { "...SSSSSS...", ".SSlllllSSS.", "SlllllllllS.", "SllllllllllS", ".SSSSSSSSSS.",
                      "............", "..a...a...a.", ".a...a...a..", "............", "...a...a...a",
                      "..a...a...a.", "............" },
    [P_FIRE] = { ".....r......", "....rr......", "....ror..r..", "...roor.rr..", "..rooorrrr..",
                 "..rooyorror.", ".roooyyooor.", ".rooyyyyoor.", ".rooywwyoor.", "..rooyyoor..",
                 "...rrrrrr...", "............" },
    [P_LIGHTNING] = { "......yyyy..", ".....yyyy...", "....yyyy....", "...yyyy.....", "..yyyyyyyy..",
                      "......yyy...", ".....yyy....", "....yyy.....", "...yy.......", "..yy........",
                      ".y..........", "............" },
    [P_TORNADO] = { "SSSSSSSSSSSS", ".SsSsSSsSsS.", "..SSsSSsSS..", "...SsSSsS...", "....SSsS....",
                    "....SsSS....", ".....SsS....", "......SS....", ".....SS.....", "......S.....",
                    ".....S......", "............" },
    [P_METEOR] = { "y...........", ".yo.........", "..yoo.......", "...yoor.....", "....yoorr...",
                   ".....yokkk..", "......kSSSk.", ".....kSSoSSk", ".....kSoyoSk", ".....kSSoSSk",
                   "......kSSSk.", ".......kkk.." },
    [P_SUNFALL] = { "y....y....y.", ".y...y...y..", "..y.ooo.y...", "...ooyyoo...", "yyoyywwyyoyy",
                    "..oyywwyyo..", "...ooyyoo...", "..y.ooo.y...", ".y...y...y..", "y....y....y.",
                    "............", "............" },
    [P_PLAGUE] = { "...aaaaaa...", "..aaaaaaaa..", ".aaaaaaaaaa.", ".aakkaakkaa.", ".aakkaakkaa.",
                   ".aaaaaaaaaa.", "..aaakkaaa..", "...aaaaaa...", "...akakaka..", "...aaaaaa...",
                   "............", "............" },
    [P_BLESS] = { "............", "...yyyyyy...", "..y......y..", "...yyyyyy...", "............",
                  "....pppp....", "...pppppp...", "....pppp....", "..wwwwwwww..", ".wwwwwwwwww.",
                  ".wwwwwwwwww.", "............" },
    [P_CURSE] = { "............", "...PPPPP....", "..PkkkkkP...", ".PkkPPPkkP..", ".PkPkkkPkP..",
                  ".PkPkPkPkP..", ".PkPkkPPkP..", ".PkkPPkkkP..", "..PkkkkkP...", "...PPPPP....",
                  "............", "............" },
    [P_MADNESS] = { "............", "..PPPPPPPP..", ".P........P.", ".P.PPPPPP.P.", ".P.P....P.P.",
                    ".P.P.PP.P.P.", ".P.P.P..P.P.", ".P.P.PPPP.P.", ".P.P......P.", ".P.PPPPPPPP.",
                    "............", "............" },
    [P_HEAL] = { "............", "....wwww....", "....wrrw....", "....wrrw....", ".wwwwrrwwww.",
                 ".wrrrrrrrrw.", ".wrrrrrrrrw.", ".wwwwrrwwww.", "....wrrw....", "....wrrw....",
                 "....wwww....", "............" },
    [P_BOUNTY] = { "..y..y..y...", ".yoy.yoyyoy.", "..y.yoy.y...", ".yoy.y.yoy..", "..y..g..y...",
                   "...g.g.g....", "....ggg.....", ".....g......", "....bbb.....", "...bbbbb....",
                   "..bbbbbbb...", "............" },
    [P_MAGNET] = { "............", "..rrr..sss..", ".rrrr..ssss.", ".rr......ss.", ".rr......ss.",
                   ".rr......ss.", ".rr......ss.", "..rr....ss..", "..rrrrrrss..", "...rrrrss...",
                   "............", "............" },
    [P_FLATTEN] = { "..w......w..", "..w......w..", "kwwwk..kwwwk", ".kwk....kwk.", "..k......k..", "............",
                    "gggggggggggg", "GgGgGgGgGgGg", "bbbbbbbbbbbb", "bbbBbbbbBbbb", "bbbbbbbbbbbb", "............" },
    [P_ANOINT] = { ".....yy.....", "....yyyy....", "....yooy....", ".....yy.....", "............", "....pppp....",
                   "...pppppp...", "...pkppkp...", "...pppppp...", "....pppp....", "..rrrrrrrr..", ".rrrrrrrrrr." },
    [P_BEACON] = { ".....yy.....", "....ywwy....", "....ywwy....", "....ywwy....", "....ywwy....", "...yywwyy...",
                   "...ywwwwy...", "..yywwwwyy..", ".....ss.....", "....ssss....", "...ssssss...", "..SSSSSSSS.." },
    [P_INSPIRE] = { "..y.....y...", "...y...y....", "....rr.rr...", "...rrrrrrr..", "...rrrwrrr..", "...rrrrrrr..",
                    "....rrrrr...", ".....rrr....", "......r.....", "..y......y..", ".y........y.", "............" },
    [P_DISCORD] = { "s..........s", ".s........s.", "..s......s..", "...s....s...", "....s..s....", ".....ss.....",
                    ".....ss.....", "....b..b....", "...b....b...", "..kk....kk..", ".kk......kk.", "............" },
    [P_ARMAGEDDON] = { "rorroororror", "orrorrorrorr", "....wwww....", "...wwwwww...", "..wwkwwkww..", "..wkkwwkkw..",
                       "..wwwwwwww..", "...wwkkww...", "....wwww....", "....w.w.....", "oorroorroorr", "rrkkrrkkrrkk" },
    [P_ERASE] = { "............", "......PPPP..", ".....PPPPPP.", "....wPPPPPP.", "...wwwPPPP..",
                  "..wwwwwPP...", ".wwwwwww....", "..wwwww.....", "...www......", "............",
                  "kkkkkkkkkkk.", "............" },
};

static uint32_t icon_colour(char k)
{
    switch (k) {
    case 'k': return 0x101010;
    case 'w': return 0xf8f8f8;
    case 'l': return 0xc8c8d0;
    case 'g': return 0x50b040;
    case 'G': return 0x2a6a2a;
    case 'b': return 0x7a4a24;
    case 'B': return 0x2050c0;
    case 'c': return 0x78c8f0;
    case 'r': return 0xd02818;
    case 'o': return 0xf08c14;
    case 'y': return 0xf8e040;
    case 's': return 0xb0b0b0;
    case 'S': return 0x686870;
    case 'p': return 0xf0c8a0;
    case 'P': return 0x8246be;
    case 'a': return 0x7ad23c;
    case 'd': return 0xe6d690;
    case 'D': return 0xc8b070;
    default: return 0;
    }
}

void fw_draw_icon(uint32_t *px, int stride, int x, int y, int power)
{
    Canvas c = { px, stride, x, y, x + 24, y + 24 };
    int kind = power >= P_FOLK && power <= P_FROG ? K_FOLK + (power - P_FOLK) :
               power >= P_SKELETON && power <= P_PHOENIX ? K_SKELETON + (power - P_SKELETON) : 0;
    if (power < 0 || power >= P_COUNT)
        return;
    if (power >= P_SEED_TEMPERATE && power <= P_SEED_CORRUPT) {
        /* a seed: a disc of the biome's land, with a sprout */
        static const uint32_t bc[6] = { 0x5fae47, 0xe6c870, 0xd8e8f0, 0x1f8a3a, 0xc8b050, 0x7a3a8a };
        disc(&c, x + 12, y + 14, 9, bc[power - P_SEED_TEMPERATE], 255, 0);
        fill(&c, x + 11, y + 4, 2, 9, 0x2a6a2a);
        fill(&c, x + 13, y + 6, 4, 2, 0x50b040);
        fill(&c, x + 7, y + 8, 4, 2, 0x50b040);
        return;
    }
    if (kind) {
        static Stamp st;
        FwCreature cr;
        int u, wd, ht;
        memset(&cr, 0, sizeof cr);
        cr.kind = (uint8_t)kind;
        cr.age = 20;
        cr.dir = 1;
        if (FW_IS_PERSON(kind)) {
            ArtLook look = { art_race_cloth[kind], sh_dark(art_race_cloth[kind]), 0 };
            cr.job = JOB_FARMER;
            art_person(&st, &cr, &look, 0, 1);
        } else {
            art_creature(&st, &cr, 0);
        }
        if (st.x1 < 0)
            return;
        wd = st.x1 - st.x0 + 1;
        ht = st.y1 - st.y0 + 1;
        u = wd * 2 <= 24 && ht * 2 <= 24 ? 2 : 1;
        blit(&c, &st, x + 12 - ((st.x0 + st.x1 + 1) / 2 - st.fx) * u, y + 12 + (ht * u) / 2 - (st.y1 - st.fy) * u, u, 0,
             NULL, 0, 0, 0, 255);
        return;
    }
    /* letter icons, shaded: lit on their upper left edges, dark on the lower
       right, with a soft drop shadow, so they read as small objects */
    for (int pass = 0; pass < 2; pass++)
        for (int yy = 0; yy < 24; yy++)
            for (int xx = 0; xx < 24; xx++) {
                int gx = xx / 2, gy = yy / 2;
                const char *row = kIcons[power][gy];
                uint32_t col = row && (size_t)gx < strlen(row) ? icon_colour(row[gx]) : 0;
                if (!col)
                    continue;
                if (pass == 0) {
                    blend(&c, x + xx + 1, y + yy + 1, 0x000000, 60);
                    continue;
                }
                {
                    const char *up = gy > 0 ? kIcons[power][gy - 1] : NULL;
                    const char *dn = gy < 11 ? kIcons[power][gy + 1] : NULL;
                    int top = !up || (size_t)gx >= strlen(up) || !icon_colour(up[gx]);
                    int left = gx == 0 || !icon_colour(row[gx - 1]);
                    int bot = !dn || (size_t)gx >= strlen(dn) || !icon_colour(dn[gx]);
                    int right = (size_t)(gx + 1) >= strlen(row) || !icon_colour(row[gx + 1]);
                    if ((top && (yy & 1) == 0) || (left && (xx & 1) == 0)) col = shade(col, 40);
                    else if ((bot && (yy & 1)) || (right && (xx & 1))) col = shade(col, -36);
                    else if (yy < 8) col = shade(col, 10);
                    put(&c, x + xx, y + yy, col);
                }
            }
}

/* ---------------------------------------------------------------- toolbar */

const char *const fw_tab_names[TAB_COUNT] = { "Land", "Sky", "Fate", "Peoples", "Wilds", "Monsters", "Hands", "Pantheon" };

int fw_tab_of(int p)
{
    if (p >= PP_FIRST) return TAB_PANTHEON;
    if (p == P_INSPECT || p >= P_MAGNET) return TAB_DIVINE;
    if (p <= P_SEED_CORRUPT) return TAB_LAND;
    if (p == P_PLAGUE || (p >= P_BLESS && p <= P_DISCORD)) return TAB_LIFE;
    if (p <= P_SUNFALL) return TAB_WEATHER;
    if (p == P_WOLF || p == P_BEAR || p == P_FOX || p == P_BOAR || p == P_CRAB || p == P_FISH || p == P_EAGLE ||
        p == P_FROG)
        return TAB_WILDS;
    if (p <= P_FROG) return TAB_CREATURES;
    return TAB_MONSTERS;
}

/* the powers in a tab, in order */
static int tab_powers(int tab, int *out)
{
    int n = 0;
    for (int p = 0; p < P_COUNT; p++)
        if (fw_tab_of(p) == tab)
            out[n++] = p;
    return n;
}

#define TAB_H 14
#define TABS_Y 4
#define GRID_Y (TABS_Y + 4 * (TAB_H + 2) + 4)

static void tab_rect(int t, int *x, int *y, int *w, int *h)
{
    *w = (FW_TOOLBAR_W - 10) / 2;
    *h = TAB_H;
    *x = 4 + (t % 2) * (*w + 2);
    *y = TABS_Y + (t / 2) * (TAB_H + 2);
}

static void button_rect(int i, int *x, int *y)
{
    *x = 3 + (i % 4) * (FW_BUTTON + 2);
    *y = GRID_Y + (i / 4) * (FW_BUTTON + 2);
}

static int brushes_y(void)
{
    return GRID_Y + 4 * (FW_BUTTON + 2) + 4;    /* room for 16 powers */
}

static void brush_rect(int b, int *x, int *y)
{
    *x = 4 + b * (FW_BRUSH + 4) + 2;
    *y = brushes_y();
}

static int faith_y(void)
{
    return brushes_y() + FW_BRUSH + 8;
}

/* Platinum: a 1 px black outline, a white and grey bevel */
void button(const Canvas *c, int x, int y, int w, int h, int down)
{
    for (int yy = 0; yy < h; yy++)
        for (int xx = 0; xx < w; xx++) {
            uint32_t col;
            if (xx == 0 || yy == 0 || xx == w - 1 || yy == h - 1)
                col = 0x000000;
            else if (down)
                col = (xx == 1 || yy == 1) ? 0x666666 : (xx == w - 2 || yy == h - 2) ? 0xbbbbbb : 0x999999;
            else
                col = (xx == 1 || yy == 1) ? 0xffffff : (xx == w - 2 || yy == h - 2) ? 0x888888 : 0xdddddd;
            put(c, x + xx, y + yy, col);
        }
}

void bar(const Canvas *c, int x, int y, int w, int h, int val, int max, uint32_t col)
{
    int f = max > 0 ? clampi(val * (w - 2) / max, 0, w - 2) : 0;
    fill(c, x, y, w, h, 0x000000);
    fill(c, x + 1, y + 1, w - 2, h - 2, 0xeeeeee);
    for (int yy = 1; yy < h - 1; yy++)
        for (int xx = 1; xx <= f; xx++)
            put(c, x + xx, y + yy, shade(col, yy < h / 2 ? 30 : -10));
}

void fw_render_toolbar(const FwWorld *w, const FwView *v, const FwPalette *pal, uint32_t *px, int stride,
                       int height, uint32_t frame)
{
    Canvas c = { px, stride, 0, 0, FW_TOOLBAR_W, height };
    int list[P_COUNT], n, god = v->god % FW_MAX_GODS;
    const FwGod *g = &w->god[god];
    uint32_t gc;
    fwr_colours(w);
    gc = fw_god_colour[god];
    /* the Platinum window background, with its faint stripes */
    for (int y = 0; y < height; y++)
        for (int x = 0; x < FW_TOOLBAR_W; x++)
            put(&c, x, y, x == FW_TOOLBAR_W - 1 ? 0x888888 : (y & 1) ? 0xdddddd : 0xd6d6d6);
    for (int t = 0; t < TAB_COUNT; t++) {
        int x, y, tw, th, dn = t == pal->tab;
        tab_rect(t, &x, &y, &tw, &th);
        button(&c, x, y, tw, th, dn);
        text_c(&c, x + (tw - fw_text_width(fw_tab_names[t])) / 2 + dn, y + 4 + dn, fw_tab_names[t], 0x000000);
    }
    n = pal->tab == TAB_PANTHEON ? pv_tab(w, god, pal->deity, list) : tab_powers(pal->tab, list);
    for (int i = 0; i < n; i++) {
        int bx, by, p = list[i], down = p == pal->power || (p >= PP_DEITY && p - PP_DEITY == pal->deity), rest, total = 1;
        button_rect(i, &bx, &by);
        button(&c, bx, by, FW_BUTTON, FW_BUTTON, down);
        if (p >= PP_FIRST) pv_icon(w, v, px, stride, bx + 4 + down, by + 4 + down, p, frame);
        else fw_draw_icon(px, stride, bx + 4 + down, by + 4 + down, p);
        /* Ascension: a resting power is greyed, with a clock sweeping round */
        if (p >= PP_FIRST) rest = pv_rest(w, god, p, &total);
        else rest = fw_power_ready(w, god, p), total = fw_cooldown[p < P_COUNT ? p : 0] + FW_BRUSH_WINDOW;
        if (rest > 0) {
            float done = 1.0f - (float)rest / (float)(total > 0 ? total : 1);
            for (int yy = 2; yy < FW_BUTTON - 2; yy++)
                for (int xx = 2; xx < FW_BUTTON - 2; xx++) {
                    float a = atan2f((float)(xx - FW_BUTTON / 2), (float)(FW_BUTTON / 2 - yy));
                    if (a < 0) a += 6.2832f;
                    if (a / 6.2832f > done)
                        blend(&c, bx + xx, by + yy, 0x404040, 150);
                }
        }
        if (p == pal->hover && !down)
            fill(&c, bx + 1, by + FW_BUTTON - 2, FW_BUTTON - 2, 1, 0x3060c0);
    }
    for (int b = 0; b < 4; b++) {
        int bx, by, s = 3 + b * 4;
        brush_rect(b, &bx, &by);
        button(&c, bx, by, FW_BRUSH, FW_BRUSH, b == pal->brush);
        disc(&c, bx + FW_BRUSH / 2, by + FW_BRUSH / 2, s / 2, 0x202020, 255, 0);
    }
    /* faith: Grace and Dread, followers, the way to Evolution */
    {
        int y = faith_y(), wdt = FW_TOOLBAR_W - 10, ready = 0;
        char s[48];
        fill(&c, 4, y, wdt, 1, 0x888888);
        fill(&c, 4, y + 1, wdt, 1, 0xffffff);
        y += 5;
        disc(&c, 8, y + 3, 3, gc, 255, 0);
        if (w->pan.god[god].deity)
            snprintf(s, sizeof s, "%s, %s", fw_deities[w->pan.god[god].deity].name, fw_deities[w->pan.god[god].deity].title);
        else
            snprintf(s, sizeof s, "%s", w->mode == FW_COOP ? "The Pantheon" : "Your faith");
        if (fw_text_width(s) > wdt - 12 && w->pan.god[god].deity) snprintf(s, sizeof s, "%s", fw_deities[w->pan.god[god].deity].name);
        text_c(&c, 15, y, s, 0x000000);
        y += 11;
        snprintf(s, sizeof s, "Grace %d", g->grace);
        text_c(&c, 4, y, s, 0x806000);
        y += 9;
        bar(&c, 4, y, wdt, 6, g->grace, 600, 0xf0c030);
        y += 9;
        snprintf(s, sizeof s, "Dread %d", g->dread);
        text_c(&c, 4, y, s, 0x800000);
        y += 9;
        bar(&c, 4, y, wdt, 6, g->dread, 600, 0xd03030);
        y += 10;
        snprintf(s, sizeof s, "%u town%s worship", g->followers, g->followers == 1 ? "" : "s");
        text_c(&c, 4, y, s, 0x000000);
        y += 10;
        if (w->mode == FW_ASCENSION) {
            snprintf(s, sizeof s, "Ascent %u%%", g->ascend * 100 / FW_ASCEND_TICKS);
            text_c(&c, 4, y, s, 0x000000);
            y += 9;
            bar(&c, 4, y, wdt, 6, (int)g->ascend, FW_ASCEND_TICKS, gc);
            y += 10;
        }
        /* an evolution is ready: the button glows */
        for (int f = 0; f < FAM_COUNT && !ready; f++)
            for (int b = 0; b < 2 && !ready; b++)
                ready = g->tier[f] < 3 && fw_can_evolve(w, god, f, g->tier[f] + 1, b) == EVO_OK;
        button(&c, 4, y, wdt, 18, 0);
        if (ready)
            for (int yy = 2; yy < 16; yy++)
                for (int xx = 2; xx < wdt - 2; xx++)
                    glow(&c, 4 + xx, y + yy, gc, 40 + tri((int)frame * 10) / 6);
        text_c(&c, 4 + (wdt - fw_text_width("Evolution...")) / 2, y + 6, "Evolution...", 0x000000);
        y += 26;
        /* the power under the mouse (or chosen), and what it does */
        if (y + 30 < height) {
            int p = pal->hover >= 0 ? pal->hover : pal->power;
            fill(&c, 4, y - 4, wdt, 1, 0x888888);
            fill(&c, 4, y - 3, wdt, 1, 0xffffff);
            text_bold(&c, 4, y, fw_pal_name(w, god, p), 0x000000);
            y += 12;
            well(&c, 3, y, wdt + 2, height - y - 4, 0xf4f0e4);
            for (int ln = 0, yy = y + 4; yy + 9 < height - 4 && ln == 0; ln++) {
                char buf[400];
                if (p >= PP_FIRST)
                    fw_pal_help(w, god, p, buf, sizeof buf);
                else if (fw_power_help[p])
                    snprintf(buf, sizeof buf, "%s", fw_power_help[p]);
                else
                    snprintf(buf, sizeof buf, "Place %s. Click where they should live.", fw_power_names[p]);
                text_wrap(&c, 6, yy, wdt - 4, buf, 0x303030);
            }
        }
    }
}

int fw_toolbar_hit(const FwWorld *w, int god, const FwPalette *pal, int height, int x, int y, int *power, int *brush, int *tab)
{
    int list[P_COUNT], n = pal->tab == TAB_PANTHEON ? pv_tab(w, god, pal->deity, list) : tab_powers(pal->tab, list);
    (void)height;
    for (int t = 0; t < TAB_COUNT; t++) {
        int tx, ty, tw, th;
        tab_rect(t, &tx, &ty, &tw, &th);
        if (x >= tx && y >= ty && x < tx + tw && y < ty + th) {
            *tab = t;
            return 3;
        }
    }
    for (int i = 0; i < n; i++) {
        int bx, by;
        button_rect(i, &bx, &by);
        if (x >= bx && y >= by && x < bx + FW_BUTTON && y < by + FW_BUTTON) {
            *power = list[i];
            return 1;
        }
    }
    for (int b = 0; b < 4; b++) {
        int bx, by;
        brush_rect(b, &bx, &by);
        if (x >= bx && y >= by && x < bx + FW_BRUSH && y < by + FW_BRUSH) {
            *brush = b;
            return 2;
        }
    }
    if (y >= faith_y() && x < FW_TOOLBAR_W)
        return 4;
    return 0;
}

/* ------------------------------------------------------- Evolution window */

#define EVO_TOP 34
#define EVO_ROW 44
#define EVO_LEFT 52
#define EVO_CARD_W 88
#define EVO_CARD_H 20

static void card_rect(int fam, int tier, int branch, int *x, int *y)
{
    *x = EVO_LEFT + (tier - 1) * (2 * EVO_CARD_W + 8) + branch * (EVO_CARD_W + 2);
    *y = EVO_TOP + fam * EVO_ROW + 14;
}

int fw_evolution_hit(int x, int y, int *fam, int *tier, int *branch)
{
    for (int f = 0; f < FAM_COUNT; f++)
        for (int t = 1; t <= 3; t++)
            for (int b = 0; b < 2; b++) {
                int cx, cy;
                card_rect(f, t, b, &cx, &cy);
                if (x >= cx && y >= cy && x < cx + EVO_CARD_W && y < cy + EVO_CARD_H) {
                    *fam = f;
                    *tier = t;
                    *branch = b;
                    return 1;
                }
            }
    return 0;
}

void fw_render_evolution(const FwWorld *w, int god, int hf, int ht, int hb, uint32_t *px, int stride,
                         uint32_t frame)
{
    Canvas c = { px, stride, 0, 0, FW_EVO_W, FW_EVO_H };
    const FwGod *g;
    uint32_t gc;
    char s[96];
    int free_all = w->almighty && w->mode == FW_SANDBOX;
    god %= FW_MAX_GODS;
    g = &w->god[god];
    gc = fw_god_colour[god];
    for (int y = 0; y < FW_EVO_H; y++)
        for (int x = 0; x < FW_EVO_W; x++)
            put(&c, x, y, (y & 1) ? 0xdddddd : 0xd6d6d6);
    snprintf(s, sizeof s, "Grace %d    Dread %d", g->grace, g->dread);
    text_c(&c, 8, 8, s, 0x000000);
    text_c(&c, 8, 18, free_all ? "Almighty: every evolution is free, and can be changed."
                               : "Use a family of powers to master it, then spend faith to evolve it.",
           0x404040);
    for (int t = 1; t <= 3; t++) {
        snprintf(s, sizeof s, "Tier %d", t);
        text_c(&c, EVO_LEFT + (t - 1) * (2 * EVO_CARD_W + 8) + EVO_CARD_W - fw_text_width(s) / 2, EVO_TOP, s, 0x404040);
    }
    for (int f = 0; f < FAM_COUNT; f++) {
        int y = EVO_TOP + f * EVO_ROW + 14;
        uint32_t m = g->mastery[f];
        int next = g->tier[f] < 3 ? fw_mastery_needed[g->tier[f] + 1] : fw_mastery_needed[3];
        text_c(&c, 6, y + 2, fw_family_names[f], 0x000000);
        bar(&c, 6, y + 12, 42, 5, (int)(m > (uint32_t)next ? (uint32_t)next : m), next, gc);
        for (int t = 1; t <= 3; t++)
            for (int b = 0; b < 2; b++) {
                int x, cy, chosen = fw_evolved(w, god, f, t, b), can = fw_can_evolve(w, god, f, t, b);
                uint32_t face = chosen ? mix(gc, 0xffffff, 120) : can == EVO_OK ? 0xf4f4f4 : 0xc4c4c4;
                char kind = fw_evolution_cost_kind[f][t - 1][b], nm[16];
                card_rect(f, t, b, &x, &cy);
                fill(&c, x, cy, EVO_CARD_W, EVO_CARD_H, 0x000000);
                fill(&c, x + 1, cy + 1, EVO_CARD_W - 2, EVO_CARD_H - 2, face);
                if (can == EVO_OK && !chosen)
                    for (int yy = 1; yy < EVO_CARD_H - 1; yy++)
                        for (int xx = 1; xx < EVO_CARD_W - 1; xx++)
                            glow(&c, x + xx, cy + yy, gc, tri((int)frame * 8 + xx * 4) / 10);
                if (f == hf && t == ht && b == hb) {
                    fill(&c, x, cy, EVO_CARD_W, 2, 0x3060c0);
                    fill(&c, x, cy + EVO_CARD_H - 2, EVO_CARD_W, 2, 0x3060c0);
                }
                snprintf(nm, sizeof nm, "%s", fw_evolution_names[f][t - 1][b]);
                text_c(&c, x + 3, cy + 3, nm, chosen || can == EVO_OK ? 0x000000 : 0x606060);
                disc(&c, x + EVO_CARD_W - 6, cy + 14, 2, kind == 'g' ? 0xf0c030 : 0xd03030, 255, 0);
            }
    }
    /* what the card under the mouse does */
    fill(&c, 8, FW_EVO_H - 46, FW_EVO_W - 16, 1, 0x888888);
    if (hf >= 0 && hf < FAM_COUNT && ht >= 1 && ht <= 3 && hb >= 0 && hb <= 1) {
        static const char *const why[] = { "", "Needs more mastery: use these powers more.", "Needs more faith.",
                                           "Choose the tier before it first.", "Chosen." };
        int can = fw_can_evolve(w, god, hf, ht, hb);
        char kind = fw_evolution_cost_kind[hf][ht - 1][hb];
        snprintf(s, sizeof s, "%s (%s %d)", fw_evolution_names[hf][ht - 1][hb], kind == 'g' ? "Grace" : "Dread",
                 free_all ? 0 : fw_evolution_cost[ht]);
        text_c(&c, 8, FW_EVO_H - 40, s, 0x000000);
        text_wrap(&c, 8, FW_EVO_H - 28, FW_EVO_W - 16, fw_evolution_text[hf][ht - 1][hb], 0x202020);
        if (can != EVO_OK && !fw_evolved(w, god, hf, ht, hb))
            text_c(&c, FW_EVO_W - 8 - fw_text_width(why[can]), FW_EVO_H - 40, why[can], 0x800000);
    } else {
        text_wrap(&c, 8, FW_EVO_H - 38, FW_EVO_W - 16,
                  "Peoples lean towards the powers they love: Folk to Life and rain, Sylvans to Storm, Stoutkin to "
                  "Earth, Grimlings to Fire and the Host. Kindness earns Grace; wrath earns Dread.",
                  0x202020);
    }
}

/* ================================================================ stage 5 */

int max_hp(const FwCreature *c);     /* sim.c */

/* the world's history, sampled every 50 ticks, for the History window */
typedef struct {
    uint32_t tick;
    int people, sick, towns, kingdoms, armies, outlaws, creeds;
    int grace[FW_MAX_GODS], dread[FW_MAX_GODS];
} Sample;
#define MAX_HIST 600
static Sample gHist[MAX_HIST];
static int gNHist;

static void caps(char *out, int cap, const char *s)
{
    snprintf(out, (size_t)cap, "%s", s);
    if (out[0] >= 'a' && out[0] <= 'z') out[0] = (char)(out[0] - 32);
}

/* text that stands out: a 1 px dark shadow */
void text_sh(const Canvas *c, int x, int y, const char *s, uint32_t col)
{
    text_c(c, x + 1, y + 1, s, 0x000000);
    text_c(c, x, y, s, col);
}

void text_bold(const Canvas *c, int x, int y, const char *s, uint32_t col)
{
    text_c(c, x, y, s, col);
    text_c(c, x + 1, y, s, col);
}

/* a sunken well, for pictures and lists */
void well(const Canvas *c, int x, int y, int w, int h, uint32_t face)
{
    fill(c, x, y, w, 1, 0x888888);
    fill(c, x, y, 1, h, 0x888888);
    fill(c, x, y + h - 1, w, 1, 0xffffff);
    fill(c, x + w - 1, y, 1, h, 0xffffff);
    fill(c, x + 1, y + 1, w - 2, h - 2, face);
}

/* a title bar with Platinum's grooves */
static __attribute__((unused)) void title_bar(const Canvas *c, int x, int y, int w, const char *title)
{
    int tw = fw_text_width(title);
    fill(c, x, y, w, 15, 0xdedede);
    for (int yy = 3; yy < 12; yy += 2) {
        fill(c, x + 4, y + yy, w - 8, 1, 0xffffff);
        fill(c, x + 4, y + yy + 1, w - 8, 1, 0x9a9a9a);
    }
    fill(c, x + (w - tw) / 2 - 6, y + 2, tw + 12, 11, 0xdedede);
    text_bold(c, x + (w - tw) / 2, y + 4, title, 0x000000);
}

static uint32_t kingdom_colour(const FwKingdom *K) { return (uint32_t)(K->r << 16 | K->g << 8 | K->b); }
static uint32_t kingdom_colour2(const FwKingdom *K) { return (uint32_t)(K->r2 << 16 | K->g2 << 8 | K->b2); }

static void banner(const Canvas *c, int x, int y, int fw, int fh, const FwKingdom *K, uint32_t frame)
{
    uint32_t c1 = kingdom_colour(K), c2 = kingdom_colour2(K);
    for (int yy = 0; yy < fh; yy++)
        for (int xx = 0; xx < fw; xx++) {
            int wave = (int)(sinf((float)xx * 0.4f + (float)frame * 0.2f) * 1.2f);
            uint32_t col = c1;
            switch (K->flag) {
            case 1: col = yy < fh / 2 ? c1 : c2; break;
            case 2: col = xx < fw / 2 ? c1 : c2; break;
            case 3: col = (xx / 3 + yy / 3) % 2 ? c1 : c2; break;
            case 4: col = abs(yy - fh / 2) < 2 || abs(xx - fw / 3) < 2 ? c2 : c1; break;
            case 5: col = abs(xx - fw / 2) + abs(yy - fh / 2) < fh / 2 ? c2 : c1; break;
            case 6: col = (yy / 3) % 2 ? c2 : c1; break;
            case 7: col = abs(xx * fh - yy * fw) < fw * 2 || abs((fw - 1 - xx) * fh - yy * fw) < fw * 2 ? c2 : c1; break;
            }
            put(c, x + xx, y + yy + wave * xx / (fw ? fw : 1), shade(col, xx < 2 ? 20 : 0));
        }
}

/* --------------------------------------------------------- choosing */

int fw_select_at(const FwWorld *w, int tx, int ty, FwSelection *s)
{
    int best = -1, bd = 1 << 30;
    for (int i = 0; i < w->ncr; i++) {
        const FwCreature *k = &w->cr[i];
        int d;
        if (!k->kind || (FW_IS_THING(k->kind) && k->kind != K_BOAT && k->kind != K_CARAVAN))
            continue;
        d = (k->x - tx) * (k->x - tx) + (k->y - ty) * (k->y - ty);
        if (d > 2) continue;
        d = d * 4 + (FW_IS_PERSON(k->kind) ? 0 : 2);
        if (d < bd) bd = d, best = i;
    }
    memset(s, 0, sizeof *s);
    if (best >= 0) {
        s->kind = SEL_CREATURE;
        s->id = w->cr[best].id;
        return 1;
    }
    if (fw_in(w, tx, ty) && fw_ctile(w, tx, ty)->village) {
        s->kind = SEL_TOWN;
        s->index = fw_ctile(w, tx, ty)->village - 1;
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------ the Inspector */

#define INS_BTN_Y (FW_INSPECT_H - 28)

static void ins_button_rect(int i, int *x, int *y)
{
    *x = 10 + i * 94;
    *y = INS_BTN_Y;
}

static int ins_buttons(const FwWorld *w, const FwSelection *s, int *ids)
{
    int n = 0;
    switch (s->kind) {
    case SEL_CREATURE: {
        const FwCreature *k = fw_find(w, s->id);
        if (!k) break;
        ids[n++] = INS_FOLLOW;
        if (k->village) ids[n++] = INS_HOME;
        if (k->village && w->vil[k->village - 1].kingdom) ids[n++] = INS_KINGDOM;
        break;
    }
    case SEL_TOWN:
        ids[n++] = INS_GO;
        if (w->vil[s->index].kingdom) ids[n++] = INS_KINGDOM;
        break;
    case SEL_KINGDOM:
        if (w->kin[s->index].capital) ids[n++] = INS_CAPITAL;
        break;
    }
    return n;
}

int fw_inspect_hit(const FwWorld *w, const FwSelection *s, int x, int y)
{
    int ids[4], n = ins_buttons(w, s, ids);
    for (int i = 0; i < n; i++) {
        int bx, by;
        ins_button_rect(i, &bx, &by);
        if (x >= bx && y >= by && x < bx + 88 && y < by + 20)
            return ids[i];
    }
    return 0;
}

static int row_text(const Canvas *c, int x, int y, const char *label, const char *value, uint32_t col)
{
    text_c(c, x, y, label, 0x505050);
    return text_wrap(c, x + 64, y, FW_INSPECT_W - x - 74, value, col) * 9;
}

static void draw_portrait(const Canvas *c, int x, int y, const FwWorld *w, const FwCreature *k, const ArtLook *look,
                          uint32_t frame)
{
    static uint32_t pic[32 * 32];
    well(c, x - 2, y - 2, 100, 100, 0x202020);
    if (FW_IS_PERSON(k->kind)) {
        art_portrait(pic, k, look, frame);
        for (int yy = 0; yy < 96; yy++)
            for (int xx = 0; xx < 96; xx++)
                put(c, x + xx, y + yy, pic[(yy / 3) * 32 + xx / 3]);
    } else {
        /* a creature: on its own ground, under its own sky */
        static Stamp st;
        const FwTile *t = fw_ctile(w, clampi(k->x, 0, w->w - 1), clampi(k->y, 0, w->h - 1));
        uint32_t g = biome_tint(kTerrain[t->terrain], t->terrain, t->biome);
        int u, wd, ht;
        FwCreature still = *k;
        for (int yy = 0; yy < 96; yy++)
            for (int xx = 0; xx < 96; xx++)
                put(c, x + xx, y + yy, yy < 62 ? mix(0x6aa8e0, 0xd8ecfa, yy * 4) : shade(g, ((xx * 7 + yy * 3) % 11 == 0) ? -12 : 0));
        still.dir = 1;
        art_creature(&st, &still, frame);
        if (st.x1 < 0) return;
        wd = st.x1 - st.x0 + 1;
        ht = st.y1 - st.y0 + 1;
        u = clampi(80 / (wd > ht ? wd : ht), 1, 7);
        blit(c, &st, x + 48 - ((st.x0 + st.x1 + 1) / 2 - st.fx) * u, y + 78, u, 0, NULL, 0, 0, 0, 255);
    }
}

void fw_render_inspect(const FwWorld *w, const FwSelection *s, int following, uint32_t *px, int stride, uint32_t frame)
{
    Canvas c = { px, stride, 0, 0, FW_INSPECT_W, FW_INSPECT_H };
    char line[160], v[160];
    int y, ids[4], n;
    for (int yy = 0; yy < FW_INSPECT_H; yy++)
        for (int xx = 0; xx < FW_INSPECT_W; xx++)
            put(&c, xx, yy, (yy & 1) ? 0xe2e2e2 : 0xdcdcdc);
    if (s->kind == SEL_CREATURE) {
        const FwCreature *k = fw_find(w, s->id);
        ArtLook look = { 0x909090, 0x404040, 0 };
        const FwVillage *home;
        if (!k) {
            text_bold(&c, 12, 14, "Gone.", 0x000000);
            text_wrap(&c, 12, 30, FW_INSPECT_W - 24, "This one is no longer in the world. Its story, if it had one, is in the Chronicle.", 0x303030);
            return;
        }
        home = k->village ? &w->vil[k->village - 1] : NULL;
        if (FW_IS_PERSON(k->kind)) {
            look.cloth = art_race_cloth[k->kind];
            look.cloth2 = sh_dark(look.cloth);
        }
        if (home && home->kingdom) {
            look.cloth = kingdom_colour(&w->kin[home->kingdom - 1]);
            look.cloth2 = kingdom_colour2(&w->kin[home->kingdom - 1]);
        }
        if (k->creed && w->creed[k->creed - 1].alive && w->creed[k->creed - 1].god)
            look.god = fw_god_colour[(w->creed[k->creed - 1].god - 1) % FW_MAX_GODS];
        draw_portrait(&c, 12, 12, w, k, &look, frame);
        fw_creature_name(w, k, line, sizeof line);
        text_bold(&c, 118, 14, line, 0x000000);
        if (FW_IS_PERSON(k->kind))
            snprintf(v, sizeof v, "%s, %u years", fw_kind_names[k->kind], k->age);
        else
            caps(v, sizeof v, fw_kind_names[k->kind]), snprintf(v + strlen(v), sizeof v - strlen(v), ", %u years", k->age);
        text_c(&c, 118, 28, v, 0x303030);
        /* its station */
        v[0] = 0;
        if (k->flags & CF_RULER && home && home->kingdom) snprintf(v, sizeof v, "Ruler of %s", w->kin[home->kingdom - 1].name);
        else if ((k->flags & (CF_CAPTAIN | CF_CHIEF)) && k->army) snprintf(v, sizeof v, "%s of %s", k->flags & CF_CHIEF ? "Chief" : "Captain", w->army[k->army - 1].name);
        else if (k->flags & CF_PROPHET) snprintf(v, sizeof v, "Prophet of %s", look.god && k->creed ? fw_god_name(w->creed[k->creed - 1].god - 1) : "a god");
        else if (k->flags & CF_OUTLAW) snprintf(v, sizeof v, "Outlaw");
        else if (k->flags & CF_MISSION) snprintf(v, sizeof v, "Missionary");
        else if (FW_IS_PERSON(k->kind) && k->age < 6) snprintf(v, sizeof v, "Child");
        else if (k->job) caps(v, sizeof v, fw_job_names[k->job]);
        if (k->flags & CF_HERO) snprintf(v + strlen(v), sizeof v - strlen(v), "%sa hero", v[0] ? ", " : "A hero, ");
        if (v[0]) text_c(&c, 118, 40, v, 0x000080);
        snprintf(v, sizeof v, "Level %u, %u kills", k->level, k->kills);
        text_c(&c, 118, 52, v, 0x303030);
        if (home) {
            snprintf(v, sizeof v, "Home: %s", home->name);
            text_c(&c, 118, 64, v, 0x303030);
            if (home->kingdom) {
                const FwKingdom *K = &w->kin[home->kingdom - 1];
                banner(&c, 118, 78, 14, 10, K, frame);
                text_c(&c, 136, 79, K->name, 0x303030);
            }
        }
        /* health, mood, hunger */
        y = 116;
        text_c(&c, 12, y, "Health", 0x303030);
        bar(&c, 64, y, 120, 8, k->hp, max_hp(k), 0xd03030);
        snprintf(v, sizeof v, "%u/%d", k->hp, max_hp(k));
        text_c(&c, 190, y, v, 0x303030);
        y += 12;
        if (FW_IS_PERSON(k->kind)) {
            text_c(&c, 12, y, "Mood", 0x303030);
            bar(&c, 64, y, 120, 8, k->mood, 100, k->mood > 60 ? 0x40b040 : k->mood > 30 ? 0xd0b030 : 0x8060c0);
            text_c(&c, 190, y, k->mood > 75 ? "content" : k->mood > 50 ? "well" : k->mood > 25 ? "troubled" : "in despair", 0x303030);
            y += 12;
        }
        text_c(&c, 12, y, "Fed", 0x303030);
        bar(&c, 64, y, 120, 8, k->food, 200, 0xc08a30);
        y += 16;
        /* gear and goods */
        if (k->weapon) {
            snprintf(line, sizeof line, "%s %s", fw_material_names[FW_WEAPON_MAT(k->weapon) % MAT_COUNT],
                     fw_weapon_names[FW_WEAPON_TYPE(k->weapon) % WP_COUNT]);
            y += row_text(&c, 12, y, "Weapon", line, 0x000000);
        }
        if (k->armor) y += row_text(&c, 12, y, "Armour", fw_material_names[(k->armor - 1) % MAT_COUNT], 0x000000);
        if (k->item && w->item[k->item - 1].alive) {
            const FwItem *I = &w->item[k->item - 1];
            snprintf(line, sizeof line, "%s, %u kills", I->name, I->kills);
            y += row_text(&c, 12, y, "Carries", line, 0x806000);
        }
        if (k->army && w->army[k->army - 1].alive) y += row_text(&c, 12, y, "Army", w->army[k->army - 1].name, 0x800000);
        if (k->clan && w->clan[k->clan - 1].alive) {
            snprintf(line, sizeof line, "%s (%u living, glory %d)", w->clan[k->clan - 1].name, w->clan[k->clan - 1].members,
                     w->clan[k->clan - 1].prestige);
            y += row_text(&c, 12, y, "Family", line, 0x000000);
        }
        if (k->culture && w->cul[k->culture - 1].alive) y += row_text(&c, 12, y, "Culture", w->cul[k->culture - 1].name, 0x000000);
        if (k->creed && w->creed[k->creed - 1].alive) {
            const FwCreed *C = &w->creed[k->creed - 1];
            snprintf(line, sizeof line, "%s%s%s", C->name, C->god ? ", of " : "", C->god ? fw_god_name(C->god - 1) : "");
            y += row_text(&c, 12, y, "Faith", line, C->god ? fw_god_colour[(C->god - 1) % FW_MAX_GODS] == 0xf0f0f0 ? 0x606060 : shade(fw_god_colour[(C->god - 1) % FW_MAX_GODS], -60) : 0);
        }
        if (k->strain && w->strain[k->strain - 1].alive) y += row_text(&c, 12, y, "Sick with", w->strain[k->strain - 1].name, 0x407010);
        if (k->traits) {
            line[0] = 0;
            for (int i = 0; i < TR_COUNT; i++)
                if (k->traits & (1u << i)) {
                    if (line[0]) strncat(line, ", ", sizeof line - strlen(line) - 1);
                    strncat(line, fw_trait_names[i], sizeof line - strlen(line) - 1);
                }
            y += row_text(&c, 12, y, "Nature", line, 0x000000);
        }
    } else if (s->kind == SEL_TOWN && s->index >= 0 && s->index < FW_MAX_VILLAGES) {
        const FwVillage *V = &w->vil[s->index];
        static Stamp st;
        static const uint32_t rc[RES_COUNT] = { 0xd0a030, 0x8a5a2a, 0x9a9a9a, 0x7a8aa0, 0xf0c040, 0xa04030, 0x6080a0 };
        static const int rmax[RES_COUNT] = { 1600, 400, 400, 300, 300, 100, 100 };
        int bx = 12, by;
        if (!V->alive) {
            text_bold(&c, 12, 14, "Ruins.", 0x000000);
            text_wrap(&c, 12, 30, FW_INSPECT_W - 24, "The town that stood here is gone.", 0x303030);
            return;
        }
        if (V->kingdom) banner(&c, 12, 12, 22, 15, &w->kin[V->kingdom - 1], frame);
        text_bold(&c, 42, 13, V->name, 0x000000);
        snprintf(v, sizeof v, "%u %s in %u homes%s", V->pop, fw_race_plural[V->race < 5 ? V->race : 0], V->houses,
                 V->capital ? ", a capital" : "");
        text_c(&c, 42, 25, v, 0x303030);
        /* its buildings, drawn */
        well(&c, 10, 38, FW_INSPECT_W - 20, 54, 0x88b060);
        by = 86;
        for (int b = BL_HUT; b < BL_COUNT; b++) {
            uint32_t roof = kRoofs[V->race < 5 ? V->race : 0], gc = V->patron ? fw_god_colour[(V->patron - 1) % FW_MAX_GODS] : 0xffd040;
            uint32_t flag = V->kingdom ? kingdom_colour(&w->kin[V->kingdom - 1]) : 0xc03030;
            if (b == BL_RUIN || b == BL_TUMOR || !(V->buildings & (1u << b)))
                continue;
            art_building(&st, b, roof, gc, flag, frame, 0);
            if (bx + (st.x1 - st.x0) + 2 > FW_INSPECT_W - 14) break;
            blit(&c, &st, bx + (st.fx - st.x0) + 2, by, 1 + (st.y1 - st.y0 < 13), 0, NULL, 0, 0, 0, 255);
            bx += (st.x1 - st.x0 + 3) * (1 + (st.y1 - st.y0 < 13));
        }
        y = 100;
        for (int r = 0; r < RES_COUNT; r++) {
            char nm[24];
            caps(nm, sizeof nm, fw_resource_names[r]);
            text_c(&c, 12, y, nm, 0x303030);
            bar(&c, 70, y, 150, 8, V->res[r], rmax[r], rc[r]);
            snprintf(v, sizeof v, "%d", V->res[r]);
            text_c(&c, 226, y, v, 0x303030);
            y += 11;
        }
        y += 4;
        text_c(&c, 12, y, "Unrest", 0x303030);
        bar(&c, 70, y, 150, 8, V->unrest, 100, 0xc04040);
        y += 11;
        if (V->patron) {
            text_c(&c, 12, y, "Faith", 0x303030);
            bar(&c, 70, y, 150, 8, V->faith, 100, fw_god_colour[(V->patron - 1) % FW_MAX_GODS]);
            text_c(&c, 226, y, fw_god_name(V->patron - 1), 0x303030);
            y += 13;
        }
        if (V->culture && w->cul[V->culture - 1].alive) y += row_text(&c, 12, y, "Culture", w->cul[V->culture - 1].name, 0);
        if (V->language && w->lang[V->language - 1].alive) y += row_text(&c, 12, y, "Tongue", w->lang[V->language - 1].name, 0);
        if (V->creed && w->creed[V->creed - 1].alive) y += row_text(&c, 12, y, "Creed", w->creed[V->creed - 1].name, 0);
        if (V->temple) {
            char nm[40];
            caps(nm, sizeof nm, fw_building_names[V->temple]);
            y += row_text(&c, 12, y, "Worship", nm, 0);
        }
        if (V->kingdom) y += row_text(&c, 12, y, "Kingdom", w->kin[V->kingdom - 1].name, 0);
        if (V->prayer) y += row_text(&c, 12, y, "Prays for", fw_prayer_names[V->prayer], 0x806000);
    } else if (s->kind == SEL_KINGDOM && s->index >= 0 && s->index < FW_MAX_KINGDOMS) {
        const FwKingdom *K = &w->kin[s->index];
        int wars = 0;
        if (!K->alive) {
            text_bold(&c, 12, 14, "Fallen.", 0x000000);
            text_wrap(&c, 12, 30, FW_INSPECT_W - 24, "This kingdom is no more.", 0x303030);
            return;
        }
        well(&c, 10, 10, 64, 46, 0x303030);
        banner(&c, 16, 14, 52, 36, K, frame);
        text_bold(&c, 84, 14, K->name, 0x000000);
        snprintf(v, sizeof v, "The %s, %u people in %u towns", fw_race_plural[K->race < 5 ? K->race : 0], K->pop, K->villages);
        text_wrap(&c, 84, 28, FW_INSPECT_W - 96, v, 0x303030);
        y = 66;
        if (K->king) {
            const FwCreature *r = fw_find(w, K->king);
            if (r) {
                fw_creature_name(w, r, line, sizeof line);
                y += row_text(&c, 12, y, "Ruler", line, 0x000080);
            }
        }
        if (K->clan && w->clan[K->clan - 1].alive) y += row_text(&c, 12, y, "Dynasty", w->clan[K->clan - 1].name, 0);
        if (K->capital) y += row_text(&c, 12, y, "Capital", w->vil[K->capital - 1].name, 0);
        if (K->alliance && w->pact[K->alliance - 1].alive) y += row_text(&c, 12, y, "Alliance", w->pact[K->alliance - 1].name, 0x106010);
        if (K->culture && w->cul[K->culture - 1].alive) y += row_text(&c, 12, y, "Culture", w->cul[K->culture - 1].name, 0);
        if (K->creed && w->creed[K->creed - 1].alive) y += row_text(&c, 12, y, "Creed", w->creed[K->creed - 1].name, 0);
        line[0] = 0;
        for (int j = 0; j < FW_MAX_KINGDOMS; j++)
            if (w->kin[j].alive && w->rel[s->index][j] == 1) {
                if (wars++) strncat(line, ", ", sizeof line - strlen(line) - 1);
                strncat(line, w->kin[j].name, sizeof line - strlen(line) - 1);
            }
        y += row_text(&c, 12, y, "At war", wars ? line : "with no one", wars ? 0xa01010 : 0x106010);
        line[0] = 0;
        {
            int na = 0;
            for (int a = 0; a < FW_MAX_ARMIES; a++)
                if (w->army[a].alive && w->army[a].kingdom == s->index + 1) {
                    if (na++) strncat(line, ", ", sizeof line - strlen(line) - 1);
                    strncat(line, w->army[a].name, sizeof line - strlen(line) - 1);
                }
            if (na) y += row_text(&c, 12, y, "Armies", line, 0x800000);
        }
    } else {
        text_wrap(&c, 12, 14, FW_INSPECT_W - 24,
                  "Choose the Inspect power (the magnifying glass, or press I) and click a person, a creature or a town.",
                  0x303030);
    }
    n = ins_buttons(w, s, ids);
    for (int i = 0; i < n; i++) {
        static const char *const names[] = { "", "Follow", "Home", "Kingdom", "Go There", "Capital" };
        const char *nm = ids[i] == INS_FOLLOW && following ? "Stop" : names[ids[i]];
        int bx, by;
        ins_button_rect(i, &bx, &by);
        button(&c, bx, by, 88, 20, ids[i] == INS_FOLLOW && following);
        text_c(&c, bx + (88 - fw_text_width(nm)) / 2, by + 7, nm, 0x000000);
    }
}

/* ------------------------------------------------- what the world tells */

typedef struct {
    char text[140];
    uint32_t col;
    int16_t x, y;
    double until;
} Toast;
#define MAX_TOASTS 4
static Toast gToast[MAX_TOASTS];
static int gNToast;
static const FwWorld *gEvWorld;
static uint32_t gEvSeen, gEvTick;

static double wall(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static int worth_telling(const FwEvent *e)
{
    switch (e->type) {
    case EV_KINGDOM: case EV_WAR: case EV_FALL: case EV_REBEL: case EV_CONQUER: case EV_ASCEND: case EV_SCHISM:
    case EV_DYNASTY: case EV_PROPHET: case EV_PROPHET_DIED: case EV_PACT: case EV_PLOT: case EV_SIEGE:
    case EV_FORSAKEN: case EV_FORSAKEN_END: case EV_ERA: case EV_ITEM: case EV_HOLY_WAR: case EV_CREED:
    case EV_PLAGUE: case EV_TEMPLE:
    case EV_GOD: case EV_RIFT: case EV_RIFT_SEALED: case EV_RIFT_SHUT: case EV_WARD_LOST: case EV_TASK: case EV_WORLD:
    case EV_WORLD_WON: case EV_GODS_PACT: case EV_GODS_BREAK: case EV_GODS_GIFT: case EV_LAST_ACT: case EV_MATCH_END:
    case EV_NIGHTFALL: case EV_NIGHT_END: case EV_TRIAL:
    case EV_OMEN: case EV_TAKEN: case EV_SEAL: case EV_REMEMBER: case EV_SAINT: case EV_JOINT: case EV_GIANT_LIES:
        return 1;
    }
    return 0;
}

static uint32_t tell_colour(int type)
{
    switch (type) {
    case EV_WAR: case EV_REBEL: case EV_CONQUER: case EV_FALL: case EV_SIEGE: case EV_HOLY_WAR: case EV_PLOT: return 0xd03030;
    case EV_PACT: case EV_PEACE: return 0x30a040;
    case EV_PLAGUE: return 0x70b030;
    case EV_FORSAKEN: case EV_FORSAKEN_END: case EV_RIFT: case EV_NIGHTFALL: case EV_OMEN:
    case EV_TAKEN: return 0xa040e0;
    case EV_WARD_LOST: case EV_GODS_BREAK: return 0xd03030;
    case EV_GODS_PACT: case EV_GODS_GIFT: case EV_RIFT_SEALED: return 0x30a040;
    case EV_ERA: return 0x60a0e0;
    }
    return 0xe0b030;
}

void fw_render_events(const FwWorld *w)
{
    FwStats st;
    if (w != gEvWorld || w->nchron < gEvSeen || w->tick < gEvTick) {
        gEvWorld = w;
        gEvSeen = w->nchron;
        gNToast = 0;
        gNHist = 0;
    }
    gEvTick = w->tick;
    if (w->nchron - gEvSeen > FW_CHRONICLE) gEvSeen = w->nchron - FW_CHRONICLE;
    while (gEvSeen < w->nchron) {
        const FwEvent *e = &w->chron[gEvSeen % FW_CHRONICLE];
        Toast *t;
        gEvSeen++;
        if (!worth_telling(e))
            continue;
        if (gNToast == MAX_TOASTS) {
            memmove(gToast, gToast + 1, sizeof gToast[0] * (MAX_TOASTS - 1));
            gNToast--;
        }
        t = &gToast[gNToast++];
        fw_event_text(w, e, t->text, sizeof t->text);
        t->col = tell_colour(e->type);
        t->x = e->x;
        t->y = e->y;
        t->until = wall() + 7.0;
    }
    /* the record for History */
    if (w->tick % 50 == 0 && (gNHist == 0 || gHist[(gNHist - 1) % MAX_HIST].tick != w->tick)) {
        Sample *h = &gHist[gNHist % MAX_HIST];
        fw_stats(w, &st);
        h->tick = w->tick;
        h->people = st.people;
        h->sick = st.sick;
        h->towns = st.villages;
        h->kingdoms = st.kingdoms;
        h->armies = st.armies;
        h->outlaws = st.outlaws;
        h->creeds = st.creeds;
        for (int g = 0; g < FW_MAX_GODS; g++) {
            h->grace[g] = w->god[g].grace;
            h->dread[g] = w->god[g].dread;
        }
        gNHist++;
    }
}

void fw_render_say(const char *who, const char *text, uint32_t colour, int x, int y)
{
    Toast *t;
    if (gNToast == MAX_TOASTS) {
        memmove(gToast, gToast + 1, sizeof gToast[0] * (MAX_TOASTS - 1));
        gNToast--;
    }
    t = &gToast[gNToast++];
    snprintf(t->text, sizeof t->text, "%s%s%s", who, who[0] ? ": " : "", text);
    t->col = colour;
    t->x = (int16_t)(x < 0 ? 0 : x);
    t->y = (int16_t)(x < 0 ? 0 : y);
    t->until = wall() + 10.0;
    if (x >= 0) {
        /* the mark: rings of their colour, for a while */
        for (int k = 0; k < 6; k++) {
            Particle *p = spawn(PT_RING, (float)x + 0.5f, (float)y + 0.5f, 40.0f + (float)k * 40.0f, colour);
            if (p) p->size = 3;
        }
    }
}

static void toast_rect(const FwView *v, int i, int *x, int *y, int *wd, int *ht)
{
    int tw = fw_text_width(gToast[i].text);
    *wd = clampi(tw + 40, 120, v->w - 40);
    *ht = 24;
    *x = v->x + v->w - *wd - 12;
    *y = v->y + v->h - 16 - (gNToast - i) * (*ht + 6) - (v->minimap ? 150 : 0);
}

/* the newest news, as Platinum alerts in the corner; clicked, the map goes there */
static void draw_toasts(const FwView *v, const Canvas *c)
{
    double now = wall();
    int n = 0;
    for (int i = 0; i < gNToast; i++)
        if (gToast[i].until > now) gToast[n++] = gToast[i];
    gNToast = n;
    for (int i = 0; i < gNToast; i++) {
        int x, y, wd, ht, a = gToast[i].until - now < 1.0 ? (int)((gToast[i].until - now) * 255) : 255;
        char s[140];
        toast_rect(v, i, &x, &y, &wd, &ht);
        for (int yy = 0; yy < ht; yy++)
            for (int xx = 0; xx < wd; xx++) {
                uint32_t col = 0xe4e4e4;
                if (xx == 0 || yy == 0 || xx == wd - 1 || yy == ht - 1) col = 0x000000;
                else if (xx == 1 || yy == 1) col = 0xffffff;
                else if (xx == wd - 2 || yy == ht - 2) col = 0x8a8a8a;
                blend(c, x + xx, y + yy, col, a * 235 / 255);
            }
        /* the warning triangle, in the event's colour */
        for (int yy = 0; yy < 12; yy++)
            for (int xx = -yy / 2; xx <= yy / 2; xx++)
                blend(c, x + 16 + xx, y + 6 + yy, yy == 11 || abs(xx) == yy / 2 ? 0x000000 : gToast[i].col, a);
        blend(c, x + 16, y + 10, 0x000000, a);
        blend(c, x + 16, y + 11, 0x000000, a);
        blend(c, x + 16, y + 12, 0x000000, a);
        blend(c, x + 16, y + 15, 0x000000, a);
        snprintf(s, sizeof s, "%s", gToast[i].text);
        if (a > 128) text_c(c, x + 28, y + 9, s, 0x000000);
    }
}

int fw_toast_hit(const FwView *v, int px, int py, int *tx, int *ty)
{
    for (int i = 0; i < gNToast; i++) {
        int x, y, wd, ht;
        toast_rect(v, i, &x, &y, &wd, &ht);
        if (px >= x && py >= y && px < x + wd && py < y + ht) {
            *tx = gToast[i].x;
            *ty = gToast[i].y;
            gToast[i].until = 0;
            return 1;
        }
    }
    return 0;
}

/* names over towns (parchment) and over the people who matter */
static void draw_names(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy, uint32_t frame)
{
    int z = v->zoom;
    if (v->no_names || v->overlay == OV_PLAGUE)
        return;
    if (z >= 3)
        for (int i = 0; i < FW_MAX_VILLAGES; i++) {
            const FwVillage *V = &w->vil[i];
            int sx, sy, tw, x0, y0;
            if (!V->alive || (z < 8 && V->pop < 30 && !V->capital) || (z < 5 && !V->capital))
                continue;
            to_screen(v, V->cx + 0.5f, V->cy + 0.5f, ox, oy, &sx, &sy);
            sy += z + 6;
            tw = fw_text_width(V->name);
            x0 = sx - tw / 2 - 4;
            y0 = sy;
            if (x0 < c->x0 - 80 || x0 > c->x1 || y0 < c->y0 - 20 || y0 > c->y1)
                continue;
            for (int yy = 0; yy < 12; yy++)
                for (int xx = 0; xx < tw + 8; xx++) {
                    uint32_t col = 0xead8ae;
                    if (xx == 0 || yy == 0 || xx == tw + 7 || yy == 11) col = 0x5a4224;
                    else if (yy == 1) col = 0xf8ecc8;
                    else if (yy == 10) col = 0xc8b088;
                    blend(c, x0 + xx, y0 + yy, col, 225);
                }
            if (V->kingdom) {
                fill(c, x0 + 2, y0 + 3, 2, 6, kingdom_colour(&w->kin[V->kingdom - 1]));
            }
            text_c(c, x0 + 5, y0 + 3, V->name, V->capital ? 0x6a1010 : 0x2a1c0c);
            if (V->capital) text_c(c, x0 + 6, y0 + 3, V->name, 0x6a1010);
        }
    /* people of note, close up */
    for (int i = 0; i < w->ncr; i++) {
        const FwCreature *k = &w->cr[i];
        char nm[64];
        int sx, sy, sel = v->selected && k->id == v->selected;
        uint32_t col = 0xffffff;
        if (!k->kind || (!sel && (z < 12 || (!(k->flags & (CF_RULER | CF_CAPTAIN | CF_HERO | CF_PROPHET | CF_CHIEF)) &&
                                             k->kind != K_FORSAKEN && !FW_IS_GREAT(k->kind)))))
            continue;
        to_screen(v, k->x + 0.5f, k->y + 0.5f, ox, oy, &sx, &sy);
        if (sx < c->x0 - 60 || sx > c->x1 + 60 || sy < c->y0 || sy > c->y1 + 40)
            continue;
        if (sel) {
            int r = z / 2 + 6 + tri((int)frame * 12) / 64;
            ring(c, sx, sy + z / 3, r, 1, 0xfff080, 200);
        }
        fw_creature_name(w, k, nm, sizeof nm);
        if (k->flags & CF_RULER) col = 0xffd848;
        else if (k->flags & CF_PROPHET) col = 0xfff0b0;
        else if (k->kind == K_FORSAKEN) col = 0xd080ff;
        else if (k->flags & (CF_CAPTAIN | CF_CHIEF)) col = 0xff9080;
        text_sh(c, sx - fw_text_width(nm) / 2, sy - (z >= 12 ? 2 * z + 8 : 22), nm, col);
    }
}

/* the year and the age, over the map */
static void draw_era(const FwWorld *w, const FwView *v, const Canvas *c)
{
    char s[80];
    int tw;
    snprintf(s, sizeof s, "Year %u, %s", w->tick / 100, w->era < ERA_COUNT ? fw_era_names[w->era] : "");
    if (s[strlen(s) - 1] && strstr(s, "the ")) { char *p = strstr(s, "the "); *p = 'T'; }
    tw = fw_text_width(s);
    text_sh(c, v->x + (v->w - tw) / 2, v->y + 6, s, 0xf4f0e0);
}

/* ------------------------------------------------------------ History */

static void graph(const Canvas *c, int x, int y, int w, int h, const char *title, int nser, const int *vals, int stride,
                  int count, const uint32_t *cols, const char *const *names)
{
    char s[64];
    int lx = x + 8;
    well(c, x, y + 12, w, h - 12, 0xf8f8f4);
    text_bold(c, x, y, title, 0x000000);
    for (int sidx = 0; sidx < nser; sidx++) {
        int mx = 1, last = count ? vals[(count - 1) * stride + sidx] : 0, px0 = -1, py0 = -1;
        for (int i = 0; i < count; i++)
            if (vals[i * stride + sidx] > mx) mx = vals[i * stride + sidx];
        for (int i = 0; i < count; i++) {
            int gx = x + 2 + (count > 1 ? i * (w - 4) / (count - 1) : 0);
            int gy = y + h - 3 - vals[i * stride + sidx] * (h - 18) / mx;
            if (sidx == 0)
                for (int yy = gy; yy < y + h - 2; yy++) blend(c, gx, yy, cols[0], 50);
            if (px0 >= 0) line(c, px0, py0, gx, gy, cols[sidx], 255, 0);
            px0 = gx;
            py0 = gy;
        }
        snprintf(s, sizeof s, "%s %d (peak %d)", names[sidx], last, mx);
        fill(c, lx, y + 16, 6, 6, cols[sidx]);
        text_c(c, lx + 9, y + 15, s, 0x303030);
        lx += fw_text_width(s) + 22;
    }
}

void fw_render_history(const FwWorld *w, int god, uint32_t *px, int stride)
{
    Canvas c = { px, stride, 0, 0, FW_HIST_W, FW_HIST_H };
    static int vals[MAX_HIST * 3];
    int count = gNHist < MAX_HIST ? gNHist : MAX_HIST, first = gNHist - count, ph = (FW_HIST_H - 30) / 3;
    char s[80];
    (void)w;
    for (int yy = 0; yy < FW_HIST_H; yy++)
        for (int xx = 0; xx < FW_HIST_W; xx++)
            put(&c, xx, yy, (yy & 1) ? 0xe2e2e2 : 0xdcdcdc);
    if (count < 2) {
        text_wrap(&c, 12, 14, FW_HIST_W - 24, "The world's history is written as it happens: let it run a little.", 0x303030);
        return;
    }
    snprintf(s, sizeof s, "Years %u to %u", gHist[first % MAX_HIST].tick / 100, gHist[(gNHist - 1) % MAX_HIST].tick / 100);
    text_c(&c, FW_HIST_W - 12 - fw_text_width(s), 6, s, 0x505050);
    {
        static const uint32_t cols[2] = { 0x3a9a3a, 0x9a8a20 };
        static const char *const nm[2] = { "People", "Sick" };
        for (int i = 0; i < count; i++) {
            const Sample *h = &gHist[(first + i) % MAX_HIST];
            vals[i * 2] = h->people;
            vals[i * 2 + 1] = h->sick;
        }
        graph(&c, 10, 6, FW_HIST_W - 20, ph, "The peoples", 2, vals, 2, count, cols, nm);
    }
    {
        static const uint32_t cols[3] = { 0x8a5a2a, 0x3060c0, 0xc03030 };
        static const char *const nm[3] = { "Towns", "Kingdoms", "Armies" };
        for (int i = 0; i < count; i++) {
            const Sample *h = &gHist[(first + i) % MAX_HIST];
            vals[i * 3] = h->towns;
            vals[i * 3 + 1] = h->kingdoms;
            vals[i * 3 + 2] = h->armies;
        }
        graph(&c, 10, 10 + ph, FW_HIST_W - 20, ph, "Realms", 3, vals, 3, count, cols, nm);
    }
    {
        static const uint32_t cols[2] = { 0xd0a020, 0xc02828 };
        static const char *const nm[2] = { "Grace", "Dread" };
        for (int i = 0; i < count; i++) {
            const Sample *h = &gHist[(first + i) % MAX_HIST];
            vals[i * 2] = h->grace[god % FW_MAX_GODS];
            vals[i * 2 + 1] = h->dread[god % FW_MAX_GODS];
        }
        graph(&c, 10, 14 + 2 * ph, FW_HIST_W - 20, ph, "Your faith", 2, vals, 2, count, cols, nm);
    }
}

/* ---------------------------------------------------------- World Laws */

#define LAW_ROW 24
#define LAW_TOP 30

int fw_laws_hit(int x, int y)
{
    (void)x;
    if (y < LAW_TOP || y >= LAW_TOP + (LAW_COUNT + 1) * LAW_ROW)
        return 0;
    return (y - LAW_TOP) / LAW_ROW + 1;
}

void fw_render_laws(const FwWorld *w, int hover, uint32_t *px, int stride, uint32_t frame)
{
    Canvas c = { px, stride, 0, 0, FW_LAWS_W, FW_LAWS_H };
    int fixed = w->mode >= FW_ASCENSION, y;
    char s[120];
    (void)frame;
    for (int yy = 0; yy < FW_LAWS_H; yy++)
        for (int xx = 0; xx < FW_LAWS_W; xx++)
            put(&c, xx, yy, (yy & 1) ? 0xe2e2e2 : 0xdcdcdc);
    text_wrap(&c, 12, 8, FW_LAWS_W - 24, fixed ? "In a match the laws are fixed, so no god can change the contest." :
              "What the world may do on its own. Your powers are never limited by these.", 0x303030);
    for (int l = 0; l < LAW_COUNT; l++) {
        int ry = LAW_TOP + l * LAW_ROW, on = fw_law(w, l);
        if (hover == l + 1 && !fixed) fill(&c, 4, ry, FW_LAWS_W - 8, LAW_ROW - 2, 0xc8d4ec);
        button(&c, 12, ry + 4, 13, 13, 0);
        if (on) {
            for (int i = 0; i < 4; i++) { put(&c, 15 + i, ry + 9 + i, 0x000000); put(&c, 15 + i, ry + 10 + i, 0x000000); }
            for (int i = 0; i < 6; i++) { put(&c, 18 + i, ry + 12 - i, 0x000000); put(&c, 18 + i, ry + 13 - i, 0x000000); }
        }
        text_bold(&c, 32, ry + 3, fw_law_names[l], fixed ? 0x707070 : 0x000000);
        text_c(&c, 32, ry + 13, fw_law_help[l], 0x505050);
    }
    {
        int ry = LAW_TOP + LAW_COUNT * LAW_ROW;
        if (hover == LAW_COUNT + 1 && !fixed) fill(&c, 4, ry, FW_LAWS_W - 8, LAW_ROW - 2, 0xc8d4ec);
        disc(&c, 18, ry + 10, 6, w->pan.rifts || w->mode == FW_NIGHT ? 0x9040d0 : 0xa0a0a0, 255, 0);
        snprintf(s, sizeof s, "Rifts: %s", w->mode == FW_NIGHT ? "every night, and worse" : fw_rift_settings[w->pan.rifts % RS_COUNT]);
        text_bold(&c, 32, ry + 3, s, fixed ? 0x707070 : 0x000000);
        text_c(&c, 32, ry + 13, "Cracks in the firmament, after dark. Click for more or fewer.", 0x505050);
    }
    y = LAW_TOP + (LAW_COUNT + 1) * LAW_ROW + 8;
    fill(&c, 8, y, FW_LAWS_W - 16, 1, 0x888888);
    fill(&c, 8, y + 1, FW_LAWS_W - 16, 1, 0xffffff);
    y += 8;
    snprintf(s, sizeof s, "Now: %s", w->era < ERA_COUNT ? fw_era_names[w->era] : "");
    text_bold(&c, 12, y, s, 0x000060);
    snprintf(s, sizeof s, "since year %u", w->era_since / 100);
    text_c(&c, FW_LAWS_W - 12 - fw_text_width(s), y, s, 0x505050);
    text_wrap(&c, 12, y + 13, FW_LAWS_W - 24, w->era < ERA_COUNT ? fw_era_text[w->era] : "", 0x303030);
}
