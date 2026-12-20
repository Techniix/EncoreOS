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
#include "render.h"
#include "art.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const uint32_t fw_god_colour[FW_MAX_GODS] = {
    0xf0c030, 0x3c8cf0, 0xe0303c, 0x40c050, 0xa050e0, 0xf0f0f0, 0xf08c28, 0x708090,
};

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

static void fill(const Canvas *c, int x, int y, int w, int h, uint32_t col)
{
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++)
            put(c, xx, yy, col);
}

static void line(const Canvas *c, int x0, int y0, int x1, int y1, uint32_t col, int t, int lit)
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

static void disc(const Canvas *c, int cx, int cy, int r, uint32_t col, int t, int lit)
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

static void ring(const Canvas *c, int cx, int cy, int r, int width, uint32_t col, int t)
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

static void text_c(const Canvas *c, int x, int y, const char *s, uint32_t col)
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
static int text_wrap(const Canvas *c, int x, int y, int w, const char *s, uint32_t col)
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

/* light, per channel: 256 is as drawn */
static inline uint32_t litc(uint32_t c, const int *L)
{
    int r = (int)(c >> 16 & 255) * L[0] >> 8, g = (int)(c >> 8 & 255) * L[1] >> 8, b = (int)(c & 255) * L[2] >> 8;
    return (uint32_t)((r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b));
}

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

/* --------------------------------------------------------------- the land */

static const uint32_t kTerrain[T_COUNT] = {
    0x1c3f8c, 0x3a74c4, 0xe6d690, 0x5fae47, 0x2f7a32, 0x8a9a5a, 0x8a8178, 0xf2f4f8,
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
static inline void light_at(int X, int Y, int *out)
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
        if (t->terrain == T_SHALLOW) c = mix(c, 0x40a8c0, 70);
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
        c = mix(0x8a8178, 0x5e5a56, vnoise(X * 3, Y * 3, 61));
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

static void draw_band(const Band *b)
{
    const FwWorld *w = b->w;
    const FwView *v = b->v;
    int z = v->zoom, objects = z >= 6;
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
            if (z < 6 && t->terrain == T_FOREST && z >= 3) {
                /* at middling zoom, trees are crowns in the tile */
                uint32_t h = hash2(tx, ty, 0xabc);
                int cx = z / 2 + (int)(h % 3) - 1, cy = z / 2, d2 = (lx - cx) * (lx - cx) + (ly - cy) * (ly - cy);
                c = d2 <= z * z / 5 ? (ly < cy ? 0x3a8a3a : 0x225a24) : 0x4a9a3a;
                c = biome_tint(c, T_FOREST, t->biome);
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
                    /* cloud shadows drifting east */
                    int n = vnoise(X / 6 + (int)b->frame * 2, Y / 6, 77);
                    if (n > 165) c = shade(c, -(n - 165) * gSky.day / 1024);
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
static void to_screen(const FwView *v, float tx, float ty, int ox, int oy, int *sx, int *sy)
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

enum { OB_CREATURE, OB_BUILDING, OB_TREE, OB_PEAK };
typedef struct {
    int y, x;            /* the foot, on the screen */
    int idx;             /* creature index, or tile x | y << 16 */
    uint8_t type, var;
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
    gObj[gNObj++] = (Obj){ y, x, idx, (uint8_t)type, (uint8_t)var };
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
    if (z < 6)
        return;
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
                if (h % 3) add_obj(OB_PEAK, sx + (int)(h % 3) - 1, sy + z / 3, tx | ty << 16, 0);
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
        light_at(tx * 256 + 128, ty * 256 + 128, L);
        switch (o->type) {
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
            art_building(&gSt, o->var, roof, gc, flag, frame + (uint32_t)(tx * 7 + ty * 3), night);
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
            if (FW_IS_PERSON(k->kind)) {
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
                u = z >= 12 ? z / 12 : 1;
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
            if (k->traits & TR_MAD) tint = 0xb040c0, tint_t = 70;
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

    draw_objects(w, v, &c, ox, oy, frame);
    draw_villages(w, v, &c, ox, oy, frame);
    draw_particles(v, &c, ox, oy);
    step_particles();

    if (gFlash > 0)
        for (int sy = 0; sy < v->h; sy++)
            for (int sx = 0; sx < v->w; sx++)
                glow(&c, v->x + sx, v->y + sy, 0xffffff, (int)(gFlash * 255));
    if (v->minimap)
        draw_minimap(w, v, &c, frame);
    if (w->winner) {
        const char *s = "A GOD HAS ASCENDED";
        text_c(&c, v->x + v->w / 2 - fw_text_width(s) / 2, v->y + 12, s, fw_god_colour[(w->winner - 1) % FW_MAX_GODS]);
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
    for (int yy = 0; yy < 24; yy++)
        for (int xx = 0; xx < 24; xx++) {
            const char *row = kIcons[power][yy / 2];
            uint32_t col = row && (size_t)(xx / 2) < strlen(row) ? icon_colour(row[xx / 2]) : 0;
            if (col)
                put(&c, x + xx, y + yy, col);
        }
}

/* ---------------------------------------------------------------- toolbar */

const char *const fw_tab_names[TAB_COUNT] = { "Land", "Sky", "Fate", "Peoples", "Wilds", "Monsters", "Hands" };

int fw_tab_of(int p)
{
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
static void button(const Canvas *c, int x, int y, int w, int h, int down)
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

static void bar(const Canvas *c, int x, int y, int w, int h, int val, int max, uint32_t col)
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
    uint32_t gc = fw_god_colour[god];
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
    n = tab_powers(pal->tab, list);
    for (int i = 0; i < n; i++) {
        int bx, by, p = list[i], down = p == pal->power, rest;
        button_rect(i, &bx, &by);
        button(&c, bx, by, FW_BUTTON, FW_BUTTON, down);
        fw_draw_icon(px, stride, bx + 4 + down, by + 4 + down, p);
        /* Ascension: a resting power is greyed, with a clock sweeping round */
        if ((rest = fw_power_ready(w, god, p)) > 0) {
            int total = fw_cooldown[p] + FW_BRUSH_WINDOW;
            float done = 1.0f - (float)rest / (float)total;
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
        text_c(&c, 15, y, w->mode == FW_COOP ? "The Pantheon" : "Your faith", 0x000000);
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
    }
}

int fw_toolbar_hit(const FwPalette *pal, int height, int x, int y, int *power, int *brush, int *tab)
{
    int list[P_COUNT], n = tab_powers(pal->tab, list);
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
