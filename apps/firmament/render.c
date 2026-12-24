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
    {0x00,0xA0,0x60,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},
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
    {0x38,0x44,0x44,0x48,0x7F},{0x38,0x54,0x54,0x54,0x18},{0x08,0x7E,0x09,0x01,0x02},{0x18,0xA4,0xA4,0xA4,0x7C},
    {0x7F,0x08,0x04,0x04,0x78},{0x00,0x44,0x7D,0x40,0x00},{0x40,0x80,0x84,0x7D,0x00},{0x00,0x7F,0x10,0x28,0x44},
    {0x00,0x41,0x7F,0x40,0x00},{0x7C,0x04,0x18,0x04,0x78},{0x7C,0x08,0x04,0x04,0x78},{0x38,0x44,0x44,0x44,0x38},
    {0xFC,0x24,0x24,0x24,0x18},{0x18,0x24,0x24,0x24,0xFC},{0x7C,0x08,0x04,0x04,0x08},{0x48,0x54,0x54,0x54,0x20},
    {0x04,0x3F,0x44,0x40,0x20},{0x3C,0x40,0x40,0x20,0x7C},{0x1C,0x20,0x40,0x20,0x1C},{0x3C,0x40,0x30,0x40,0x3C},
    {0x44,0x28,0x10,0x28,0x44},{0x1C,0xA0,0xA0,0xA0,0x7C},{0x44,0x64,0x54,0x4C,0x44},{0x00,0x08,0x36,0x41,0x00},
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
            for (int cy = 0; cy < 8; cy++)                   /* a row below the line for g, p, q, y */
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
/* in the Age of Frost snow lies on the land and on whatever stands on it: how
   much there is (0 to 256, it comes and goes slowly), and how much on the
   thing that is being drawn */
static int gSnow;
static int gTellGod;                        /* whose towns' prayers are news */
static _Thread_local int gGrey;             /* an overlay is on: what stands on the map steps back */
static struct { uint32_t id; int up; } gTop[4096];          /* how high above its foot each creature was drawn */
static _Thread_local int gSnowy;            /* several threads draw at once */

static uint32_t greyed(uint32_t c)
{
    int g = (int)((c >> 16 & 255) * 77 + (c >> 8 & 255) * 150 + (c & 255) * 29) >> 8;
    return mix(c, rgb(g, g, g), 150);
}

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
            if (gSnowy && y > s->y0 && !s->emit[y][x] && s->a[y - 1][x]) {
                /* on what faces the sky, below its outline */
                int deep = y < 2 || !s->a[y - 2][x] ? 1 : y < 3 || !s->a[y - 3][x] ? 2 : y < 4 || !s->a[y - 4][x] ? 3 : 0;
                if (deep == 1 || (deep == 2 && gSnowy > 90) || (deep == 3 && gSnowy > 180 && ((x * 7 + y * 3) & 3))) col = mix(col, deep == 3 ? 0xc8d6ea : 0xf2f7fc, 60 + gSnowy * 3 / 4);
            }
            if (tint_t) col = mix(col, tint, tint_t);
            if (gGrey) col = greyed(col);
            if (flash) col = mix(col, 0xffe8dc, 120);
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

static void strike(uint32_t who, uint32_t whom, int x);
static void fallen(int x, int y, int kind, int job, int village);

enum { PT_PILLAR, PT_SPARK, PT_SMOKE, PT_BLOOD, PT_DUST, PT_DROP, PT_ACID, PT_MOTE, PT_EMBER, PT_RING, PT_BOLT, PT_BEAM,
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
            if (f->size >= 5)                    /* a wave: rings that go out one after the other */
                for (int k = 0; k < 3; k++)
                    if ((p = spawn(PT_RING, x, y, 26 + (float)k * 9, k == 1 ? 0xffffff : 0x70d0f0))) p->size = f->size;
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
        case FX_BLOW:
            strike((uint16_t)f->x2, (uint16_t)f->y2, f->x);
            break;
        case FX_FALL:
            fallen(f->x, f->y, f->size, f->x2, f->y2);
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
            if ((p = spawn(PT_PILLAR, x, y, 46, 0xffe9a0))) p->size = f->size;
            burst(PT_MOTE, x, y, 14 + f->size * 12, 0.05f + f->size * 0.05f, 0.07f, 60, 0xfff0a0);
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

static int gPainted = 1;           /* the land of terraces (land_tile) */
static int decor_at(const FwWorld *w, int tx, int ty);
enum { DE_NONE, DE_CAMPFIRE, DE_WELL, DE_HAY, DE_BUSH, DE_ROCK, DE_TENT, DE_BARREL };

/* drawn over the map (the interface section, at the end) */
/* where the towns' plates are, for the mouse */
#define MAX_PLATES 256
static int gPlate[MAX_PLATES][4], gNPlate;
int fw_plate_hit(int px, int py)
{
    for (int i = gNPlate - 1; i >= 0; i--)
        if (px >= gPlate[i][0] && py >= gPlate[i][1] && px < gPlate[i][0] + gPlate[i][2] && py < gPlate[i][1] + 15) return gPlate[i][3];
    return 0;
}

static void draw_names(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy, uint32_t frame);
static void draw_toasts(const FwView *v, const Canvas *c);
static void draw_era(const FwWorld *w, const FwView *v, const Canvas *c);

/* --------------------------------------------------------------- the land */

static const uint32_t kTerrain[T_COUNT] = {
    0x1c3f8c, 0x3a74c4, 0xe6d690, 0x5fae47, 0x2f7a32, 0x7aa44e, 0x8a8178, 0xf2f4f8,
    0xe8521c, 0x5a5550, 0x4a4440, 0xc9a94a, 0xc8e4f4, 0x4a6a3a,
};

/* each biome bends the greens and sands its own way */
static inline int is_wet(int terrain);
static uint32_t biome_tint(uint32_t c, int terrain, int biome)
{
    int green = terrain == T_GRASS || terrain == T_FOREST;
    switch (biome) {
    case B_BOREAL: return green ? mix(c, 0x40604c, 130) : c;
    case B_AUTUMN: return terrain == T_FOREST ? mix(c, 0xb85a26, 170) : green ? mix(c, 0xb09040, 150) : c;
    case B_BLOSSOM: return terrain == T_FOREST ? mix(c, 0xe89ab8, 170) : green ? mix(c, 0xa8d070, 110) : c;
    case B_BADLANDS: return is_wet(terrain) ? c : mix(c, 0xb85c36, 170);
    case B_FUNGAL: return is_wet(terrain) ? c : mix(c, 0x6e6a8e, 150);
    case B_CRYSTAL: return is_wet(terrain) ? c : mix(c, 0xa898b8, 170);
    case B_CORAL: return terrain == T_SHALLOW ? mix(c, 0x50e0d0, 110) : terrain == T_SAND ? mix(c, 0xf8dcc8, 130) : c;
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
            /* light multiplies the ground: yellow on grass would be lime, so
               what is warm keeps back its green */
            L[1] += (r > b + 60 ? g * 4 / 5 : g) * f >> 8;
            L[2] += (r > b + 60 ? b / 3 : b) * f >> 8;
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
                /* the painted land shows its height by its faces: only a breath of this is left */
                if (gPainted) s = 256 + (s - 256) / 5;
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
                lamp(i, j, 255, 150, 60, 4, 60 + 160 * night / 256);
            else if (t->terrain == T_LAVA && ((tx + ty) & 1))
                lamp(i, j, 255, 110, 30, 3, 70 + 110 * night / 256);
            if (!t->building || night < 24)
                continue;
            switch (t->building) {
            case BL_KEEP: case BL_ARENA:
                lamp(i, j, 255, 190, 110, 4, 190 * night / 256);
                break;
            case BL_LIGHTHOUSE:
                lamp(i, j - 1, 255, 236, 170, 8, (150 + tri((int)w->tick * 6) / 3) * night / 256);
                break;
            case BL_HOUSE: case BL_MANOR: case BL_HALL: case BL_HUT: case BL_BARRACKS: case BL_LIBRARY: case BL_TOWER:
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
    if (v->zoom >= 8)
        for (int j = 0; j < gGH; j++)
            for (int i = 0; i < gGW; i++) {
                int tx = gGX + i, ty = gGY + j;
                if (fw_in(w, tx, ty) && fw_ctile(w, tx, ty)->village && decor_at(w, tx, ty) == DE_CAMPFIRE)
                    lamp(i, j, 255, 150, 60, 3, 60 + 160 * night / 256);
            }
    /* rifts that stand open light everything about them, violet */
    for (int n = 0; n < FW_MAX_RIFTS; n++) {
        const FwRift *R = &w->pan.rift[n];
        if (R->alive && R->state == RA_OPEN) lamp(R->x - gGX, R->y - gGY, 190, 90, 255, 8, 110 + 110 * night / 256 + tri((int)w->tick * 9) / 12);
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
    if (t->acid) c = mix(c, 0x80d020, (t->acid & 0xf8) / 4);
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
        { 0x76964a, 0x92b24e, 0x9cbc52, 0xb2cc5e },   /* temperate */
        { 0xb8a868, 0xcab878, 0xd4c084, 0xdcc890 },   /* desert scrub */
        { 0x8a9e88, 0xa8b8a8, 0xb4c4b4, 0xc4d0c4 },   /* tundra */
        { 0x4a7a48, 0x629a4a, 0x70a84e, 0x8abc58 },   /* jungle */
        { 0xa29448, 0xbeae56, 0xc8bc64, 0xd8cc78 },   /* savanna */
        { 0x5a3a64, 0x6e4a78, 0x7a5684, 0x8a6494 },   /* corrupt */
        { 0x5a7e54, 0x72985e, 0x7ca466, 0x92b676 },   /* pine country */
        { 0x98863e, 0xb49c46, 0xc0a84c, 0xd2ba5a },   /* amber woods */
        { 0x7ea852, 0x98c05c, 0xa4cc66, 0xbadc7c },   /* blossom vale */
        { 0x9c5232, 0xb8683e, 0xc27648, 0xce8a58 },   /* badlands */
        { 0x565674, 0x6a6686, 0x767092, 0x8680a2 },   /* mushroom deeps */
        { 0x8c7f94, 0xaa9db0, 0xb9adbc, 0xd3c8d2 },   /* crystal heights */
        { 0x76a65a, 0x96bc66, 0xa2c470, 0xb2ce80 },   /* coral shore */
    };
    return g[biome % B_COUNT][tone & 3];
}

/* the grass where countries meet: the colours of the four tiles round the
   point, weighed by nearness along a wandering line */
static const FwTile *hd_tile(const FwWorld *w, int ax, int ay);
static uint32_t hd_meadow(const FwWorld *w, int wx, int wy, int tone)
{
    int bx = wx - 8, by = wy - 8, fx = bx & 15, fy = by & 15;
    int b00 = hd_tile(w, bx, by)->biome, b10 = hd_tile(w, bx + 16, by)->biome, b01 = hd_tile(w, bx, by + 16)->biome,
        b11 = hd_tile(w, bx + 16, by + 16)->biome;
    if (b00 == b10 && b00 == b01 && b00 == b11)
        return hd_grass(b00, tone);
    /* steeper than a straight line, softer than a step */
    fx = clampi((fx - 8) * 20 + 128, 0, 256), fy = clampi((fy - 8) * 20 + 128, 0, 256);
    return mix(mix(hd_grass(b00, tone), hd_grass(b10, tone), fx), mix(hd_grass(b01, tone), hd_grass(b11, tone), fx), fy);
}

static int hd_is_water(int t) { return t == T_DEEP || t == T_SHALLOW; }

static const FwTile *hd_tile(const FwWorld *w, int ax, int ay)
{
    return fw_ctile(w, clampi(ax >> 4, 0, w->w - 1), clampi(ay >> 4, 0, w->h - 1));
}

/* is (ax, ay) on a path or a river? both run between the centres of the
   tiles that carry them (rivers also into the sea) */
/* the point of a tile a river runs through, off its middle by its own hash,
   so that a river bends from tile to tile instead of turning corners */
static void hd_bend(const FwWorld *w, int tx, int ty, int flag, int *bx, int *by)
{
    uint32_t h;
    *bx = *by = 128;
    if (flag != TF_RIVER || !fw_in(w, tx, ty) || is_wet(fw_ctile(w, tx, ty)->terrain))
        return;
    h = fh(tx, ty, 0x51e);
    *bx += (int)(h & 127) - 64;
    *by += (int)(h >> 8 & 127) - 64;
}

static int hd_link(const FwWorld *w, int ax, int ay, int flag, int width, int *edge)
{
    int tx = ax >> 4, ty = ay >> 4, best = 1 << 20, any = 0;
    int px = (ax & 15) * 16 + 8, py = (ay & 15) * 16 + 8;          /* 1/16 art pixel inside the tile */
    int river = flag == TF_RIVER, reach = river ? 1 : 0;
    if (river) {
        /* the bank itself wanders a little */
        px += (vnoise(ax * 14, ay * 14, 91) - 128) / 3, py += (vnoise(ax * 14, ay * 14, 92) - 128) / 3;
    }
    /* rivers may bend out of their own tile, so their neighbours' stretches count too */
    for (int oy = -reach; oy <= reach; oy++)
        for (int ox = -reach; ox <= reach; ox++) {
            int cx0, cy0, qx, qy;
            if (!fw_in(w, tx + ox, ty + oy) || (river && !(fw_ctile(w, tx + ox, ty + oy)->flags & TF_RIVER)))
                continue;
            hd_bend(w, tx + ox, ty + oy, flag, &cx0, &cy0);
            cx0 += ox * 256, cy0 += oy * 256;
            qx = px - cx0, qy = py - cy0;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    int nx = tx + ox + dx, ny = ty + oy + dy, d, ex, ey, len2, t, sx, sy;
                    if ((!dx && !dy) || !fw_in(w, nx, ny))
                        continue;
                    if (river) {
                        const FwTile *n = fw_ctile(w, nx, ny);
                        if ((dx && dy) || !((n->flags & TF_RIVER) || is_wet(n->terrain)))
                            continue;
                    } else if (!(fw_ctile(w, nx, ny)->flags & flag)) {
                        continue;
                    } else if (dx && dy && ((fw_ctile(w, nx, ty + oy)->flags | fw_ctile(w, tx + ox, ny)->flags) & flag)) {
                        continue;                    /* round the corner, not across it */
                    }
                    hd_bend(w, nx, ny, flag, &ex, &ey);
                    ex += (ox + dx) * 256 - cx0, ey += (oy + dy) * 256 - cy0;
                    len2 = ex * ex + ey * ey;
                    if (!len2) continue;
                    t = clampi((int)((int64_t)(qx * ex + qy * ey) * 256 / len2), 0, river ? 256 : 128);
                    sx = ex * t / 256, sy = ey * t / 256;
                    d = (qx - sx) * (qx - sx) + (qy - sy) * (qy - sy);
                    any = 1;
                    if (d < best) best = d;
                }
        }
    if (!any && (!river || (fw_ctile(w, tx, ty)->flags & TF_RIVER))) {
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

static int hd_river_near(const FwWorld *w, int tx, int ty)
{
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (fw_in(w, tx + dx, ty + dy) && (fw_ctile(w, tx + dx, ty + dy)->flags & TF_RIVER)) return 1;
    return 0;
}

static int hd_wet_near(const FwWorld *w, int tx, int ty)
{
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (fw_in(w, tx + dx, ty + dy) && hd_is_water(fw_ctile(w, tx + dx, ty + dy)->terrain)) return 1;
    return 0;
}

/* lv: the terrace level at (ax, ay) in a table of levels, whose rows are
   stride apart (lv[-k * stride] is k art pixels up), or NULL to work them out */
static uint32_t hd_ground(const FwWorld *w, int ax, int ay, uint32_t frame, int *emit, const int8_t *lv, int stride)
{
    int X = ax * 16 + 8, Y = ay * 16 + 8;
    int wx = ax + (vnoise(ax * 12, ay * 12, 11) - 128) * 6 / 128;
    int wy = ay + (vnoise(ax * 12, ay * 12, 12) - 128) * 6 / 128;
    /* on dry land the kinds of ground reach much further into each other,
       and thin out into tufts and patches at the edge */
    int gx = wx + (vnoise(ax * 26, ay * 26, 14) - 128) * 9 / 128, gy = wy + (vnoise(ax * 26, ay * 26, 18) - 128) * 9 / 128;
    const FwTile *t = hd_tile(w, ax, ay), *tw = hd_tile(w, wx, wy);
    uint32_t h = fh(ax, ay, 7), c;
    int patch = vnoise(ax * 10, ay * 10, 41), edge = 0, river = 0;
    if (!hd_is_water(tw->terrain) && tw->terrain != T_LAVA) {
        uint32_t q = fh(ax / 2, ay / 2, 71);
        const FwTile *tg = hd_tile(w, gx + (int)(q & 7) - 3, gy + (int)(q >> 3 & 7) - 3);
        if (!hd_is_water(tg->terrain) && tg->terrain != T_LAVA && tg->terrain != T_FARM) tw = tg;
    }
    if (t->terrain == T_FARM) tw = t;
    if ((t->building || (t->flags & TF_ROAD)) && hd_is_water(tw->terrain) && !hd_is_water(t->terrain)) tw = t;
    *emit = 0;
    if ((tw->terrain == T_GRASS || tw->terrain == T_FOREST || tw->terrain == T_HILLS) && hd_wet_near(w, ax >> 4, ay >> 4)) {
        /* a rim of sand along the water, with a crisp edge over it */
        static _Thread_local FwTile sand[2];
        int at = 9;
        for (int d = 1; d <= 5 && at == 9; d++)
            if (hd_is_water(hd_tile(w, wx + d, wy)->terrain) || hd_is_water(hd_tile(w, wx - d, wy)->terrain) || hd_is_water(hd_tile(w, wx, wy + d)->terrain) ||
                hd_is_water(hd_tile(w, wx, wy - d)->terrain)) at = d;
        if (at <= 4) {
            sand[0].terrain = T_SAND, sand[0].biome = B_TEMPERATE;
            tw = &sand[0];
            if (hd_is_water(hd_tile(w, wx, wy + 1)->terrain)) return 0xa88a58;       /* its foot, wet */
        } else if (at == 5) return hd_grass(tw->biome, 0);
    }
    if (hd_is_water(tw->terrain) || tw->terrain == T_ICE) {
        /* a frozen sea: floes with rounded, broken edges, not squares */
        int qx = wx - 8, qy = wy - 8, fx = qx & 15, fy = qy & 15, k;
        k = (hd_tile(w, qx, qy)->terrain == T_ICE) * (16 - fx) * (16 - fy) + (hd_tile(w, qx + 16, qy)->terrain == T_ICE) * fx * (16 - fy) +
            (hd_tile(w, qx, qy + 16)->terrain == T_ICE) * (16 - fx) * fy + (hd_tile(w, qx + 16, qy + 16)->terrain == T_ICE) * fx * fy;
        if (k) {
            k += (vnoise(ax * 34, ay * 34, 57) - 128) * 3 / 4;
            if (k > 116) {
                c = patch < 120 ? 0xbfdcea : 0xd4e8f2;
                if (k < 134) c = 0xf0f8fc;                                   /* the lit rim */
                else if (abs(vnoise(ax * 9, ay * 9, 58) - 128) < 3) c = 0x9cc4d8;   /* a crack */
                else if (h % 31 == 0) c = 0xe8f4fa;
                return c;
            }
            if (k > 100) return 0x2c6c92;                                    /* the dark water under its edge */
        }
    }
    switch (tw->terrain) {
    case T_ICE: case T_DEEP: case T_SHALLOW: {
        int hgt = height_at(X, Y), band, foam = 9;
        static const uint32_t water[5] = { 0x24608a, 0x2e7c9c, 0x3b96aa, 0x51a8aa, 0x6cbcb4 };
        static const uint32_t warm[5] = { 0x24608a, 0x2e86a4, 0x34a8b8, 0x44c4c0, 0x74dccc };
        band = clampi((hgt - 40) / 12, 0, 4);
        {
            /* warm water where the reefs are, shading into the cold */
            int qx = wx - 8, qy = wy - 8, ax4 = qx & 15, ay4 = qy & 15;
            int k = (hd_tile(w, qx, qy)->biome == B_CORAL) * (16 - ax4) * (16 - ay4) + (hd_tile(w, qx + 16, qy)->biome == B_CORAL) * ax4 * (16 - ay4) +
                    (hd_tile(w, qx, qy + 16)->biome == B_CORAL) * (16 - ax4) * ay4 + (hd_tile(w, qx + 16, qy + 16)->biome == B_CORAL) * ax4 * ay4;
            c = k ? mix(water[band], warm[band], k * 200 / 256) : water[band];
        }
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
        if (tw->biome == B_BADLANDS) c = patch < 110 ? 0xc8784a : 0xd48a58;
        else if (tw->biome == B_CORAL) c = h % 61 == 0 ? 0xf08898 : patch < 110 ? 0xf0d8c0 : 0xf6e4cc;
        else if (tw->biome == B_CRYSTAL) c = patch < 110 ? 0xc0ccd8 : 0xd0dce4;
        if (h % 23 == 0) c = shade(c, -20);
        else if (h % 29 == 0) c = shade(c, 14);
        if (t->biome == B_DESERT && ((ay + (int)(vnoise(ax * 8, ay * 8, 47) / 40)) % 7) == 0) c = 0xd4b884;   /* dunes */
        break;
    case T_SNOW:
        c = patch < 120 ? 0xdde6ea : 0xebeceb;
        if (h % 31 == 0) c = 0xcfdfdc;
        if (h % 211 == 0 && gSky.day > 100) { c = 0xffffff; *emit = 1; }
        break;
    case T_FARM: {
        int row = (ay & 15) / 3, soil = (ay % 3) == 0;
        c = soil ? 0x8a6a40 : (row & 1) ? 0xd8b24a : 0xc8a440;
        if (!soil && (h & 7) == 0) c = 0xe8c860;
        if (!soil && (h & 15) == 1) c = 0x9aa966;
        /* the crop: young, tall, or stubble, by the field's own time */
        {
            uint32_t fkey = hash2(ax >> 6, ay >> 6, 0xfa2);
            if (!soil && fkey % 4 == 0) c = (row & 1) ? 0x8aa84a : 0x7a9a42;
            else if (!soil && fkey % 4 == 1 && (h & 3) == 0) c = 0xe89a4a;
        }
        {
            /* a balk only where the field ends */
            int l = hd_tile(w, ax - 16, ay)->terrain == T_FARM, rr = hd_tile(w, ax + 16, ay)->terrain == T_FARM;
            int u = hd_tile(w, ax, ay - 16)->terrain == T_FARM, d = hd_tile(w, ax, ay + 16)->terrain == T_FARM;
            if ((!l && (ax & 15) < 1 + (int)(h & 1)) || (!rr && (ax & 15) > 14 - (int)(h & 1)) || (!u && (ay & 15) < 1) || (!d && (ay & 15) > 14)) c = 0x7a5a36;
        }
        break;
    }
    case T_MOUNTAIN:
        c = patch < 100 ? 0x776c6b : patch < 170 ? 0x8b8b87 : 0x9a8e96;
        if (tw->biome == B_BADLANDS) c = ((ay + (patch >> 5)) / 3) % 3 == 0 ? 0xa04e30 : patch < 128 ? 0xb8623c : 0xc87a50;
        else if (tw->biome == B_CRYSTAL) { c = patch < 100 ? 0x6a84a4 : patch < 170 ? 0x7e9ab8 : 0x98b4cc; if (h % 173 == 0) c = 0xe0f8ff, *emit = 1; }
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
        c = hd_grass(tw->biome == B_FUNGAL || tw->biome == B_BOREAL ? tw->biome : B_JUNGLE, patch < 120 ? 1 : 2);
        if (vnoise(ax * 14, ay * 14, 51) > 170) c = (h % 9 == 0) ? 0x88c8b6 : 0x4c887c;
        break;
    default: {
        /* grass, hills, forest floor: a few tones in patches */
        int tone = patch < 90 ? 1 : patch < 175 ? 2 : 3;
        if (tw->terrain == T_FOREST) tone = patch < 128 ? 0 : 1;
        if (tw->terrain == T_HILLS && tone > 1) tone--;
        c = hd_meadow(w, gx, gy, tone);
        /* what lies on the ground of each country */
        switch (tw->biome) {
        case B_AUTUMN: if (h % (tw->terrain == T_FOREST ? 9u : 31u) == 0) c = (h >> 9) % 3 == 0 ? 0xc8502c : (h >> 9) % 3 == 1 ? 0xe09030 : 0xa8602c; break;
        case B_BLOSSOM: if (h % (tw->terrain == T_FOREST ? 11u : 41u) == 0) c = (h >> 9) & 1 ? 0xf8c8dc : 0xf0a0c0; break;
        case B_FUNGAL: if (h % 97 == 0) c = 0x70e0c8, *emit = 1; else if (h % 13 == 0) c = shade(c, -14); break;
        case B_CRYSTAL: {
            /* pale stone, warmer than water, with cracks running through it */
            int crack = abs(vnoise(ax * 13, ay * 17, 57) - 128), facet = vnoise(ax * 30, ay * 40, 58);
            c = mix(c, facet > 150 ? 0xb8a8c4 : facet > 100 ? 0xa898b6 : 0x9a8aaa, 190);
            if (crack < 5) c = shade(c, -26);
            else if (crack < 9) c = shade(c, 10);
            if (h % 311 == 0) c = 0xf0e4ff, *emit = 1;
            break;
        }
        case B_BADLANDS: if (((ay + (patch >> 4)) / 4) % 5 == 0) c = shade(c, -16); break;
        case B_BOREAL: if (h % 17 == 0) c = 0x8a9a6a; break;
        }
        /* tufts: one in some cells of 6x5, shaped like a small fan */
        {
            int cx = ax / 6, cy = ay / 5, rh = (int)fh(cx, cy, 61);
            if (rh % 3 == 0) {
                int tx0 = cx * 6 + 1 + (rh >> 2) % 4, ty0 = cy * 5 + 2 + (rh >> 5) % 3;
                int dx = ax - tx0, dy = ay - ty0;
                if ((dy == 0 && dx >= -1 && dx <= 1) || (dy == -1 && (dx == -1 || dx == 1)) || (dy == -2 && dx == 0 && (rh & 64)))
                    c = dy < -1 || (dy == -1 && (rh & 128)) ? hd_meadow(w, gx, gy, 3) : hd_meadow(w, gx, gy, 0);
            } else if (rh % 37 == 1 && tw->terrain == T_GRASS) {
                int fx = cx * 6 + 2 + (rh >> 3) % 3, fy = cy * 5 + 1 + (rh >> 7) % 3;
                static const uint32_t fl[4] = { 0xf4ecdc, 0xf4d650, 0xe878a0, 0x96a0f0 };
                if (ax == fx && ay == fy) c = fl[(rh >> 9) & 3];
                else if (ax == fx && ay == fy + 1) c = hd_meadow(w, gx, gy, 0);
            }
        }
        if ((tw->flags & (TF_ORE | TF_GOLD | TF_STAR)) && h % 41 == 0)
            c = tw->flags & TF_STAR ? 0x9adcff : tw->flags & TF_GOLD ? 0xf0c840 : 0xb0b8c8;
    }
    }
    /* paths */
    if (gPainted) return c;                       /* the painted land adds the rest itself (land_tile) */
    if (!hd_is_water(t->terrain) && hd_river_near(w, ax >> 4, ay >> 4)) {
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
        /* a square is paved right across, not only from middle to middle */
        int qx = (ax & 15) < 8 ? -1 : 1, qy = (ay & 15) < 8 ? -1 : 1, paved = 1;
#define ROAD(X, Y) (fw_in(w, X, Y) && (fw_ctile(w, X, Y)->flags & TF_ROAD))
        paved = ROAD((ax >> 4) + qx, ay >> 4) && ROAD(ax >> 4, (ay >> 4) + qy) && ROAD((ax >> 4) + qx, (ay >> 4) + qy);
#undef ROAD
        if (paved ? (edge = 0, 1) : hd_link(w, ax, ay, TF_ROAD, 56, &edge)) {
            c = edge ? 0xc8ac78 : ((h % 13 == 0) ? 0xb78d52 : (h % 7 == 0) ? 0xebddb3 : 0xdcc08c);
            if (river)   /* a bridge of planks */
                c = edge ? HD_OUTLINE : ((ax + ay) % 3 == 0 ? 0x6e4a2c : (ay & 1) ? 0xa87a48 : 0x9a6a3c);
        } else if (edge == 2 && !hd_is_water(tw->terrain)) {
            c = shade(c, -24);
        }
    }
    /* terraces: a cliff where the land just above stands a level higher */
    if (!hd_is_water(tw->terrain) && tw->terrain != T_ICE && !t->building && !(t->flags & TF_ROAD)) {   /* a road is its own ramp */
        int l0 = lv ? lv[0] : hd_level(hd_height(ax, ay)), hit = 0, dl = 0;
        for (int k = 1; k <= 18 && !hit; k++) {
            int lu = lv ? lv[-k * stride] : hd_level(hd_height(ax, ay - k));
            if (lu > l0) hit = k, dl = lu - l0;
        }
        if (hit && hit <= 2 + 8 * (dl > 1 ? 2 : 1)) {
            int depth = 2 + 8 * (dl > 1 ? 2 : 1);
            const FwTile *up = hd_tile(w, wx, wy - hit);
            int desert = up->biome == B_DESERT || up->biome == B_SAVANNA || up->biome == B_BADLANDS, stone = up->terrain == T_MOUNTAIN;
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
            c = mix(c, 0x2c2418, 110);                                   /* the plateau's side edge */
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
    if (t->wet && !hd_is_water(tw->terrain)) c = mix(c, 0x3a5a90, (t->wet & 0xf0) / 6);
    if (t->acid) c = mix(c, 0x80d020, (t->acid & 0xf8) / 4);
    return c;
}

static const uint32_t kRoofs[FW_RACES] = { 0xa8402c, 0xa8402c, 0x4a8a3a, 0x8a6a3a, 0x5a4a6a, 0x9a6a44, 0x7a8a4a, 0xe8f0f8, 0xe87a86 };

typedef struct {
    const FwWorld *w;
    const FwView *v;
    uint32_t *px;
    int stride, y0, y1, ox, oy;
    uint32_t frame;
} Band;

static int fdiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

/*
 * The ground of a tile as art pixels, kept until something it is drawn
 * from changes: the tiles two round it, and for moving water and lava the
 * time, fifteen times a second. The light is put on when it is shown.
 */
/* what moves in a tile, pixel by pixel, over what stands still */
enum { MV_STILL, MV_SEA, MV_RIVER, MV_FALL, MV_FIRE };
typedef struct {
    uint64_t key, turn;            /* what it was painted from; when its water was */
    uint32_t col[256];             /* bit 24: it gives its own light */
    uint8_t mv[256], p[256], q[256];
    uint8_t moving, whole;         /* it was painted, not only coloured in */
    int16_t x, y;                  /* whose picture it is */
} GroundTile;     /* the top byte: gives off light */
#define FAR_OBJECTS 3       /* from this zoom up things have pictures of their own */
#define GT_W 256
#define GT_H 160
static GroundTile *gGround;       /* by place */
static int gHdOn, gHdSlow;      /* gHdSlow: seen from afar the water may move in fewer steps */

/* ------------------------------------------------------ the painted land */

/*
 * The land as terraces. The height every tile has is smoothed into a field
 * over art pixels and cut into levels; where the ground to the north is a
 * level higher its face is seen, a wall of earth under a lip of grass, and
 * a river that crosses it falls. Shores, rivers and paths are smooth curves
 * through the tiles that carry them. Everything here belongs to the
 * picture; the rules know only tiles.
 */
#define FACE 20                    /* art pixels a level is high */
#define UP 44                      /* rows looked at above a tile: two levels and the lip */
#define FW1 20                     /* columns: two more either side */
#define FH1 (UP + 16 + 4)

typedef struct {
    float x0, y0, x1, y1;
} Seg;

typedef struct {
    int tx, ty;                    /* the tile; fields begin 2 px left of it and UP px above */
    float h[FH1][FW1], sea[FH1][FW1];
    int8_t lv[FH1][FW1];
    Seg river[96], road[96];
    int nriver, nroad, wet;
    int ice, fire;                 /* any near */
} Land;

static float bspline(float u, int k) { return k < 0 ? 0.5f * (0.5f - u) * (0.5f - u) : k == 0 ? 0.75f - u * u : 0.5f * (0.5f + u) * (0.5f + u); }

/* below the mountains one step is twice as high as the others: the grand cliffs */
static int land_level(float h) { return h < 116 ? 1 : 2 + (int)((h - 116) / 17) + (h >= 150); }

/* the curves through the tiles that carry a flag: from the middle of the
   border it comes in by, bending at the tile's own point, to where it goes out */
static int curves(const FwWorld *w, int tx, int ty, int flag, Seg *out, int cap)
{
    int n = 0, river = flag == TF_RIVER;
    static const int8_t kx[8] = { 1, 0, -1, 0, 1, -1, -1, 1 }, ky[8] = { 0, 1, 0, -1, 1, 1, -1, -1 };
#define HAS(X, Y) (fw_in(w, X, Y) && ((fw_ctile(w, X, Y)->flags & flag) || (river && is_wet(fw_ctile(w, X, Y)->terrain))))
    for (int oy = -2; oy <= 2; oy++)
        for (int ox = -2; ox <= 2; ox++) {
            int x = tx + ox, y = ty + oy, m = 0;
            float px[8], py[8], cx, cy;
            uint32_t h;
            if (!fw_in(w, x, y) || !(fw_ctile(w, x, y)->flags & flag))
                continue;
            h = fh(x, y, river ? 0x51e : 0x51f);
            cx = (float)x * 16 + 8 + (float)((int)(h & 15) - 7) * (river ? 0.55f : 0.42f);
            cy = (float)y * 16 + 8 + (float)((int)(h >> 4 & 15) - 7) * (river ? 0.55f : 0.42f);
            for (int d = 0; d < 8; d++) {
                int nx = x + kx[d], ny = y + ky[d];
                uint32_t g;
                float ex, ey;
                if (!HAS(nx, ny) || (d > 3 && (river || HAS(nx, y) || HAS(x, ny))))
                    continue;
                g = fh(nx, ny, river ? 0x51e : 0x51f);
                ex = (float)nx * 16 + 8, ey = (float)ny * 16 + 8;
                if (fw_ctile(w, nx, ny)->flags & flag) ex += (float)((int)(g & 15) - 7) * (river ? 0.55f : 0.42f), ey += (float)((int)(g >> 4 & 15) - 7) * (river ? 0.55f : 0.42f);
                px[m] = (cx + ex) / 2, py[m] = (cy + ey) / 2, m++;
            }
            if (m == 2) {
                /* a bend, in five short pieces */
                float lx = px[0], ly = py[0];
                for (int k = 1; k <= 5 && n < cap; k++) {
                    float t = (float)k / 5, q = 1 - t, qx = q * q * px[0] + 2 * q * t * cx + t * t * px[1], qy = q * q * py[0] + 2 * q * t * cy + t * t * py[1];
                    out[n++] = (Seg){ lx, ly, qx, qy };
                    lx = qx, ly = qy;
                }
            } else {
                for (int k = 0; k < m && n < cap; k++) out[n++] = (Seg){ cx, cy, px[k], py[k] };
                if (!m && n < cap) out[n++] = (Seg){ cx, cy, cx + 0.1f, cy };
            }
        }
#undef HAS
    return n;
}

static float seg_dist(const Seg *s, int n, float x, float y)
{
    float best = 1e9f;
    for (int i = 0; i < n; i++) {
        float ex = s[i].x1 - s[i].x0, ey = s[i].y1 - s[i].y0, qx = x - s[i].x0, qy = y - s[i].y0, l = ex * ex + ey * ey;
        float t = l > 0 ? (qx * ex + qy * ey) / l : 0, d;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        qx -= ex * t, qy -= ey * t, d = qx * qx + qy * qy;
        if (d < best) best = d;
    }
    return sqrtf(best);
}

/* the height of the land with small bumps taken out (a step two tiles wide is
   a board in a lawn, not a terrace): five tiles by five, weighed towards the
   middle. Kept for the whole world, a part of it gone over again each frame */
static uint8_t *gSoft;
static int gSoftN;
static const FwWorld *gSoftW;
static uint64_t gSoftSeed;

static int soft_height(const FwWorld *w, int x, int y) { return gSoft ? gSoft[y * w->w + x] : fw_ctile(w, x, y)->height; }

static void soften(const FwWorld *w, int x0, int y0, int x1, int y1)
{
    static const int k5[5] = { 1, 3, 4, 3, 1 };
    for (int y = y0 < 0 ? 0 : y0; y < y1 && y < w->h; y++)
        for (int x = x0 < 0 ? 0 : x0; x < x1 && x < w->w; x++) {
            int sum = 72;
            for (int j = -2; j <= 2; j++) {
                const FwTile *row = fw_ctile(w, 0, clampi(y + j, 0, w->h - 1));
                int r = 0;
                for (int i = -2; i <= 2; i++) r += k5[i + 2] * row[clampi(x + i, 0, w->w - 1)].height;
                sum += k5[j + 2] * r;
            }
            gSoft[y * w->w + x] = (uint8_t)(sum / 144);
        }
}

static void soften_view(const FwWorld *w, const FwView *v, uint32_t frame)
{
    int n = w->w * w->h, all = gSoftW != w || gSoftSeed != w->seed || gSoftN != n;
    if (gSoftN != n) free(gSoft), gSoft = malloc((size_t)n), gSoftN = gSoft ? n : 0;
    if (!gSoft) return;
    gSoftW = w, gSoftSeed = w->seed;
    if (all) soften(w, 0, 0, w->w, w->h);
    else {
        /* what is in view, a sixteenth of its rows a frame */
        int y0 = v->cam_y - 8, rows = v->h / v->zoom + 18, part = rows / 16 + 1, at = y0 + (int)(frame % 16) * part;
        soften(w, v->cam_x - 6, at, v->cam_x + v->w / v->zoom + 8, at + part);
    }
}

static void land_make(const FwWorld *w, int tx, int ty, Land *L)
{
    int ax0 = tx * 16 - 2, ay0 = ty * 16 - UP, lo = 255, hi = 0, wets = 0, dry = 0;
    L->tx = tx, L->ty = ty, L->wet = 0, L->ice = 0, L->fire = 0;
    for (int dy = -4; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++) {
            const FwTile *t = fw_ctile(w, clampi(tx + dx, 0, w->w - 1), clampi(ty + dy, 0, w->h - 1));
            int sh = soft_height(w, clampi(tx + dx, 0, w->w - 1), clampi(ty + dy, 0, w->h - 1));
            if (sh < lo) lo = sh;
            if (sh > hi) hi = sh;
            if (t->terrain == T_DEEP || t->terrain == T_SHALLOW || t->terrain == T_ICE) wets++; else dry++;
            if (t->terrain == T_ICE) L->ice = 1;
            if (t->fire && dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1) L->fire = 1;
        }
    L->nriver = curves(w, tx, ty, TF_RIVER, L->river, 96);
    L->nroad = curves(w, tx, ty, TF_ROAD, L->road, 96);
    if (!wets && land_level((float)lo - 9) == land_level((float)hi + 9)) {
        /* level ground far from the sea: nothing to work out */
        memset(L->sea, 0, sizeof L->sea);
        memset(L->lv, land_level((float)lo), sizeof L->lv);
        return;
    }
    if (!dry) ay0 += UP - 1;                   /* open sea: only its own rows */
    if (!dry) memset(L->lv, 1, sizeof L->lv);
    for (int j = dry ? 0 : UP - 1; j < FH1; j++)
        for (int i = 0; i < FW1; i++) {
            int ax = ax0 + i, ay = ay0 + j - (dry ? 0 : UP - 1), cx, cy;
            /* the lines wander a little of their own accord */
            float x = ((float)ax + 0.5f + (float)(vnoise(ax * 9, ay * 9, 61) - 128) * 0.05f) / 16, y = ((float)ay + 0.5f + (float)(vnoise(ax * 9, ay * 9, 62) - 128) * 0.05f) / 16;
            float ux, uy, h = 0, sea = 0;
            cx = (int)floorf(x), cy = (int)floorf(y), ux = x - (float)cx - 0.5f, uy = y - (float)cy - 0.5f;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    const FwTile *t = fw_ctile(w, clampi(cx + dx, 0, w->w - 1), clampi(cy + dy, 0, w->h - 1));
                    float k = bspline(ux, dx) * bspline(uy, dy);
                    int wet = t->terrain == T_DEEP || t->terrain == T_SHALLOW || t->terrain == T_ICE;
                    h += k * (float)soft_height(w, clampi(cx + dx, 0, w->w - 1), clampi(cy + dy, 0, w->h - 1));
                    if (wet) sea += k;
                }
            h += (float)(vnoise(ax * 5, ay * 5, 63) - 128) * 0.07f;
            /* shores bend where the tiles would run straight */
            if (sea > 0 && sea < 1) sea += 4 * sea * (1 - sea) * ((float)(vnoise(ax * 3, ay * 3, 64) - 128) * 0.0016f + (float)(vnoise(ax * 8, ay * 8, 65) - 128) * 0.0007f);
            L->h[j][i] = h, L->sea[j][i] = sea;
            if (sea > 0) L->wet = 1;
            L->lv[j][i] = (int8_t)(sea > 0.42f ? 1 : land_level(h));
        }
}

/* what kind of ground a point is on: of the nine tiles round it the kind
   that weighs most, so that where two meet the line is a curve */
static const FwTile *ground_kind(const FwWorld *w, int ax, int ay)
{
    float x = ((float)ax + 0.5f + (float)(vnoise(ax * 11, ay * 11, 14) - 128) * 0.045f) / 16, y = ((float)ay + 0.5f + (float)(vnoise(ax * 11, ay * 11, 18) - 128) * 0.045f) / 16;
    int cx = (int)floorf(x), cy = (int)floorf(y), n = 0, best = 0;
    float ux = x - (float)cx - 0.5f, uy = y - (float)cy - 0.5f, sum[9];
    const FwTile *who[9];
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) {
            const FwTile *t = fw_ctile(w, clampi(cx + dx, 0, w->w - 1), clampi(cy + dy, 0, w->h - 1));
            float k = bspline(ux, dx) * bspline(uy, dy);
            int i, kind = t->terrain == T_FOREST || t->terrain == T_HILLS || t->terrain == T_FARM ? T_GRASS : t->terrain;
            if (hd_is_water(t->terrain) || t->terrain == T_ICE || t->terrain == T_LAVA) continue;
            for (i = 0; i < n; i++) {
                int other = who[i]->terrain == T_FOREST || who[i]->terrain == T_HILLS || who[i]->terrain == T_FARM ? T_GRASS : who[i]->terrain;
                if (other == kind && who[i]->biome == t->biome) break;
            }
            if (i == n) who[n] = t, sum[n++] = 0;
            sum[i] += k;
        }
    if (!n) return hd_tile(w, ax, ay);
    for (int i = 1; i < n; i++)
        if (sum[i] > sum[best]) best = i;
    return who[best];
}

static float smooth01(float a, float b, float x)
{
    x = (x - a) / (b - a);
    x = x < 0 ? 0 : x > 1 ? 1 : x;
    return x * x * (3 - 2 * x);
}

static uint32_t mixf(uint32_t a, uint32_t b, float t) { return mix(a, b, t <= 0 ? 0 : t >= 1 ? 256 : (int)(t * 256)); }

/* on a paved square: the four tiles round the point's corner are all road */
static int square_at(const FwWorld *w, int ax, int ay)
{
    int tx = ax >> 4, ty = ay >> 4, qx = (ax & 15) < 8 ? -1 : 1, qy = (ay & 15) < 8 ? -1 : 1;
#define ROAD(X, Y) (fw_in(w, X, Y) && (fw_ctile(w, X, Y)->flags & TF_ROAD))
    return ROAD(tx, ty) && ROAD(tx + qx, ty) && ROAD(tx, ty + qy) && ROAD(tx + qx, ty + qy);
#undef ROAD
}

/* grass: soft light and dark, blades in tufts, a flower here and there */
static uint32_t lawn(const FwWorld *w, int ax, int ay, int gx, int gy, int biome)
{
    int n = vnoise(ax * 5, ay * 5, 41), m = vnoise(ax * 17, ay * 17, 43);
    uint32_t c0 = hd_meadow(w, gx, gy, 1), c1 = hd_meadow(w, gx, gy, 3), c2 = hd_meadow(w, gx, gy, 0), c, h = fh(ax, ay, 7);
    int t = n + (m - 128) / 3;
    c = t < 128 ? mix(c0, c2, (128 - t) * 5 / 4 > 110 ? 110 : (128 - t) * 5 / 4) : mix(c0, c1, (t - 128) * 2 > 200 ? 200 : (t - 128) * 2);
    if ((h & 15) == 0) c = shade(c, 5);
    else if ((h & 15) == 1) c = shade(c, -5);
    if (biome == B_CRYSTAL) {
        /* bare pale stone, cracked, with a glint in it: nothing grows */
        int k1 = abs(vnoise(ax * 11, ay * 15, 57) - 128), k2 = abs(vnoise(ax * 23 + 700, ay * 29, 59) - 128);
        if (k1 < 4 || k2 < 3) return shade(c, -34);
        if (k1 < 7 || k2 < 6) return shade(c, 12);
        if (h % 601 == 0) return 0xffffff;
        return c;
    }
    /* tufts: each cell may hold one, five blades fanning out */
    for (int oy = 0; oy <= 1; oy++) {
        int cx = ax / 11, cy = ay / 9 + oy, bx, by;
        uint32_t q = fh(cx, cy, 91);
        if (q % 5 > 1) continue;
        bx = cx * 11 + 3 + (int)(q >> 4 & 3), by = cy * 9 + 6 + (int)(q >> 6 & 3) - 9 * 0;
        for (int k = -2; k <= 2; k++) {
            int up = by - ay, lean = k * up / 4, len = 5 - abs(k) + (int)(q >> (8 + k) & 1);
            if (up >= 0 && up < len && ax == bx + k + lean) return up > len - 3 ? shade(c1, 14) : k > 0 ? shade(c2, -8) : mix(c2, c0, 90);
        }
    }
    {
        uint32_t f = fh(ax / 9, ay / 9, 17);
        int fx = ax / 9 * 9 + 2 + (int)(f >> 4 & 3), fy = ay / 9 * 9 + 2 + (int)(f >> 8 & 3);
        if (f % 23 == 0 && (biome == B_TEMPERATE || biome == B_BLOSSOM || biome == B_CORAL) && abs(ax - fx) + abs(ay - fy) <= 1) {
            static const uint32_t petal[4] = { 0xf6e27a, 0xf4f4f0, 0xe89ac0, 0xb49ae0 };
            return ax == fx && ay == fy ? 0xf0b040 : petal[f >> 12 & 3];
        }
        if (f % 41 == 1) {
            /* a pebble or two, lit from the left */
            int rx = ax - fx, ry = ay - fy;
            if (rx * rx + ry * ry * 2 <= 5) return ry < 0 && rx <= 0 ? 0xc4c0b8 : rx > 0 || ry > 0 ? 0x86827c : 0xa6a29a;
            if (rx * rx + ry * ry * 2 <= 9 && ry >= 0) return shade(c2, -14);
        }
    }
    return c;
}

/* how much of the water round a point is of one sort (0 to 1), smoothly:
   1 warm water, 2 a reef's, 3 ice */
static float water_share(const FwWorld *w, int ax, int ay, int sort)
{
    float x = ((float)ax + 0.5f + (float)(vnoise(ax * 9, ay * 9, 34) - 128) * 0.06f) / 16, y = ((float)ay + 0.5f + (float)(vnoise(ax * 9, ay * 9, 35) - 128) * 0.06f) / 16;
    int cx = (int)floorf(x), cy = (int)floorf(y);
    float ux = x - (float)cx - 0.5f, uy = y - (float)cy - 0.5f, sum = 0, all = 0;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) {
            const FwTile *t = fw_ctile(w, clampi(cx + dx, 0, w->w - 1), clampi(cy + dy, 0, w->h - 1));
            float k;
            if (t->terrain != T_DEEP && t->terrain != T_SHALLOW && t->terrain != T_ICE) continue;
            k = bspline(ux, dx) * bspline(uy, dy), all += k;
            if (sort == 3 ? t->terrain == T_ICE : t->biome == B_CORAL || (sort == 1 && t->biome == B_JUNGLE)) sum += k;
        }
    return all > 0 ? sum / all : 0;
}

static float fire_share(const FwWorld *w, int ax, int ay)
{
    float x = ((float)ax + 0.5f + (float)(vnoise(ax * 22, ay * 22, 32) - 128) * 0.07f) / 16, y = ((float)ay + 0.5f + (float)(vnoise(ax * 22, ay * 22, 33) - 128) * 0.07f) / 16;
    int cx = (int)floorf(x), cy = (int)floorf(y);
    float ux = x - (float)cx - 0.5f, uy = y - (float)cy - 0.5f, sum = 0;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (fw_in(w, cx + dx, cy + dy) && fw_ctile(w, cx + dx, cy + dy)->fire) sum += bspline(ux, dx) * bspline(uy, dy);
    return sum;
}

/* drifting ice: white floes with a lit rim and a blue face to the south */
static uint32_t floe(const FwWorld *w, int ax, int ay, float s)
{
    uint32_t c = mix(0xd4e8f2, 0xf4fafc, vnoise(ax * 7, ay * 7, 36)), h = fh(ax, ay, 37);
    int crack = abs(vnoise(ax * 6, ay * 6, 38) - 128);
    if (crack < 2) return 0x9cc4dc;
    if (crack < 4) c = shade(c, 8);
    if (h % 61 == 0) c = 0xffffff;
    if (s < 0.60f) return water_share(w, ax, ay + 3, 3) < 0.5f ? (water_share(w, ax, ay + 1, 3) < 0.5f ? 0x5c98ba : 0x84b8d2) : 0xffffff;
    return c;
}

/* the sea: clear and light over the sand, deeper in soft steps */
static uint32_t ocean(const FwWorld *w, float s, float depth, int ax, int ay, uint32_t frame, int *emit)
{
    int near = hd_tile(w, ax, ay)->biome, edge = 0, reef, warmth;
    int n = vnoise(ax * 6 + (int)frame / 3, ay * 9, 71), step;
    static const uint32_t cold[5] = { 0x8ecbb0, 0x64b9b4, 0x46a5ae, 0x338da2, 0x276f90 }, hot[5] = { 0xa8dcc0, 0x74ccc0, 0x4eb8bc, 0x36a0b2, 0x2a80a2 };
    uint32_t pal[5], c, h = fh(ax, ay, 23);
    float d = depth * 1.7f + smooth01(0.42f, 0.95f, s) * 1.3f + (float)(n - 128) / 900;
    int k;
    /* warm water passes into cold over a tile or two */
    for (int dy = -1; dy <= 1 && !edge; dy++)
        for (int dx = -1; dx <= 1 && !edge; dx++) edge = fw_ctile(w, clampi((ax >> 4) + dx, 0, w->w - 1), clampi((ay >> 4) + dy, 0, w->h - 1))->biome != near;
    warmth = edge ? (int)(water_share(w, ax, ay, 1) * 256) : near == B_CORAL || near == B_JUNGLE ? 256 : 0;
    reef = edge ? water_share(w, ax, ay, 2) > 0.5f : near == B_CORAL;
    for (k = 0; k < 5; k++) pal[k] = mix(cold[k], hot[k], warmth);
    if (d < 0) d = 0;
    if (d > 3.99f) d = 3.99f;
    k = (int)d;
    step = (int)((d - (float)k) * 5);                  /* dithered between the steps */
    c = mix(pal[k], pal[k + 1], step * 51 + (((ax ^ ay) & 1) ? 18 : 0));
    /* the sand shows through at the edge */
    if (s < 0.60f) c = mixf(0xd9cfa0, c, smooth01(0.42f, 0.60f, s) * 0.8f + 0.2f);
    /* the line of foam, breathing in and out, and a second one behind it */
    {
        float wave = 0.02f * sinf((float)frame * 0.045f + (float)(ax + ay) * 0.05f) + (float)(vnoise(ax * 20, ay * 20, 73) - 128) / 4200;
        if (s < 0.455f + wave) return 0xf4fbf2;
        if (s > 0.555f + wave * 1.5f && s < 0.578f + wave * 1.5f && (vnoise(ax * 12, ay * 12, 74) > 100)) c = mix(c, 0xf0fbf4, 190);
    }
    /* long soft glints */
    {
        int gx = ax + (int)frame / 9, cx = gx / 22, cy = ay / 7;
        uint32_t q = fh(cx, cy, 29);
        int ox = gx - cx * 22 - (int)(q & 7), oy = ay - cy * 7 - (int)(q >> 4) % 6, len = 5 + (int)(q >> 8 & 7);
        if (q % 3 == 0 && ox >= 0 && ox < len) {
            int bow = ox * (len - ox) / (len + 2);
            if (oy == 2 - bow / 2) c = mix(c, 0xd8f4ee, k < 3 ? 130 : 80);
        }
    }
    if (reef && k < 3) {
        /* the reef under the water, blurred by it */
        uint32_t q = fh(ax / 13, ay / 11, 77);
        int rx = ax - ax / 13 * 13 - 6, ry = ay - ay / 11 * 11 - 6;
        if (q % 3 == 0 && rx * rx + ry * ry * 2 < 26 + (int)(q >> 6 & 15) && ((rx * 3 + ry * 5 + (int)(q >> 3)) & 3)) {
            static const uint32_t cor[4] = { 0xe0808c, 0xe8a860, 0xb888d0, 0x5aa89a };
            c = mix(c, cor[q >> 10 & 3], ry < 0 ? 190 : 130);
        }
    }
    if (gSky.day > 120 && h % 331 == frame / 7 % 331) *emit = 1, c = 0xffffff;
    return c;
}

/* a face of earth, k pixels below its lip, of deep in all */
static uint32_t earthen(int ax, int ay, int k, int deep, int biome, int stone, uint32_t under)
{
    static const uint32_t earth[6] = { 0x3e2d22, 0x5a4230, 0x745339, 0x866443, 0x9c7850, 0xb48c5e };
    static const uint32_t sand[6] = { 0x6a3e26, 0x8a5032, 0xa8623c, 0xc07a4c, 0xd4945e, 0xe4ac74 };
    static const uint32_t rock[6] = { 0x3c3646, 0x544c62, 0x6c627c, 0x847896, 0xa094b0, 0xbcb0ca };
    const uint32_t *r = stone ? rock : biome == B_DESERT || biome == B_BADLANDS || biome == B_SAVANNA ? sand : earth;
    /* rock in rough courses: blocks of every width, no two courses alike, each
       lit from the upper left and dark where it meets the next */
    int y = k + (vnoise(ax * 14, 40, 81) - 128) / 36, course = (y >= 0 ? y : y - 5) / 6, down = y - course * 6, v;
    int x = ax + (vnoise(ax * 9, ay * 12, 82) - 128) / 34 + (int)(fh(course, ax >> 9, 84) % 17), cell = (x >= 0 ? x : x - 18) / 19, o = x - cell * 19, at, wide;
    uint32_t q = fh(cell, course, 83);
    {
        int a = 6 + (int)(q % 5), b = a + 5 + (int)((q >> 4) % 4), part = o < a ? 0 : o < b ? 1 : 2;
        at = part == 0 ? o : part == 1 ? o - a : o - b;
        wide = part == 0 ? a : part == 1 ? b - a : 19 - b;
        q = fh(cell * 3 + part, course, 86);
    }
    v = 3 - k * 2 / (deep + 1) + (int)(q % 5 == 0) - (int)(q % 5 == 4);       /* lighter above, darker to the foot */
    if (down == 0 || at == 0) v += 1;
    if (down == 5 || at >= wide - 1) v -= 2;
    if ((down == 0 || down == 5) && (at == 0 || at >= wide - 1)) v = v > 1 ? 1 : v;      /* rounded */
    if (vnoise(ax * 22, ay * 40, 86) < 56) v -= 1;
    if (k >= deep - 2) v -= 1;
    v = clampi(v, 0, 5);
    if (k <= 3) {
        /* the lip hangs over, in tufts */
        int hang = 2 + (int)(fh(ax / 2, 5, 87) % 3);
        if (k <= hang) return k == hang ? shade(under, -52) : k == 1 ? shade(under, 6) : shade(under, -20);
        return r[0];
    }
    if (k > deep - 4 && fh(ax / 2, ay / 40, 88) % 5 == 0 && k > deep - 1 - (int)(fh(ax, 3, 88) & 3)) return shade(under, -34);   /* grass at its foot */
    return r[v];
}

static uint32_t old_ground(const FwWorld *w, int ax, int ay, uint32_t frame, int *emit);

static uint32_t old_ground(const FwWorld *w, int ax, int ay, uint32_t frame, int *emit)
{
    return hd_ground(w, ax, ay, frame, emit, NULL, 0);
}

static void land_tile(const FwWorld *w, int tx, int ty, GroundTile *g, int step)
{
    const uint32_t frame = 0;
    static __thread Land L;
    land_make(w, tx, ty, &L);
    memset(g->mv, 0, sizeof g->mv);
    g->moving = 0;
#define MOVES(KIND, P, Q) (g->mv[y * 16 + x] = (KIND), g->p[y * 16 + x] = (uint8_t)(P), g->q[y * 16 + x] = (uint8_t)(Q), g->moving = 1)
    for (int y = step >> 1; y < 16; y += step)        /* step 2: every other pixel, for the view from afar */
        for (int x = step >> 1; x < 16; x += step) {
            int ax = tx * 16 + x, ay = ty * 16 + y, i = x + 2, j = y + UP, emit = 0, lv = L.lv[j][i], hit = 0, dl = 0, green, biome, deep;
            int gx = ax + (vnoise(ax * 8, ay * 8, 14) - 128) * 9 / 128, gy = ay + (vnoise(ax * 8, ay * 8, 18) - 128) * 9 / 128;
            const FwTile *t = hd_tile(w, ax, ay), *tg = ground_kind(w, ax, ay);
            float rd = L.nriver ? seg_dist(L.river, L.nriver, (float)ax + 0.5f, (float)ay + 0.5f) : 99, pd;
            float wide = 6.6f + (float)(vnoise(ax * 7, ay * 7, 65) - 128) / 100;
            uint32_t c, h = fh(ax, ay, 7);
            int river = rd < wide;
            if (L.wet && L.sea[j][i] > 0.42f) {
                float d = (97 - L.h[j][i]) / 60, ice;
                c = 0;
                if (t->terrain == T_LAVA) c = old_ground(w, ax, ay, frame, &emit);
                else if (L.ice && (ice = water_share(w, ax, ay, 3)) > 0.5f) c = floe(w, ax, ay, ice);
                else MOVES(MV_SEA, L.sea[j][i] * 255, clampi((int)((d + 1) * 60), 0, 255));
                goto done;
            }
            if (t->terrain == T_FARM || t->terrain == T_LAVA) tg = t;
            biome = tg->biome;
            green = (tg->terrain == T_FARM && t->terrain != T_FARM) || tg->terrain == T_GRASS || tg->terrain == T_FOREST || tg->terrain == T_HILLS || tg->terrain == T_MOUNTAIN || hd_is_water(tg->terrain);
            if (t->terrain == T_FARM) {
                /* ploughed earth with a grassy edge */
                int e = 0;
                if ((ax & 15) < 2 && hd_tile(w, ax - 2, ay)->terrain != T_FARM) e = 1;
                if ((ax & 15) > 13 && hd_tile(w, ax + 2, ay)->terrain != T_FARM) e = 1;
                if ((ay & 15) < 2 && hd_tile(w, ax, ay - 2)->terrain != T_FARM) e = 1;
                if ((ay & 15) > 13 && hd_tile(w, ax, ay + 2)->terrain != T_FARM) e = 2;
                c = e == 2 ? 0x5a3e2a : e ? hd_grass(tg->biome, 0) : ay % 4 == 0 ? 0x5e4029 : ay % 4 == 1 ? 0x8a6240 : h % 7 == 0 ? 0x6a4a30 : 0x785438;
            } else if (green) {
                c = lawn(w, ax, ay, gx, gy, biome);
                if (tg->terrain == T_MOUNTAIN) c = mix(c, 0x8a82a0, 90);
            }
            else c = old_ground(w, ax, ay, frame, &emit);
            /* the beach: a broad soft band of sand along the sea */
            if (L.wet && L.sea[j][i] > 0.14f) {
                float s = L.sea[j][i] + (float)(vnoise(ax * 14, ay * 14, 66) - 128) / 1500;
                if (s > 0.18f) {
                    uint32_t sd = h % 19 == 0 ? 0xc8ae7c : h % 27 == 0 ? 0xf0dfb0 : mix(0xdcc794, 0xe8d6a6, vnoise(ax * 6, ay * 6, 67));
                    c = s > 0.375f ? mixf(sd, 0xb89c6c, smooth01(0.375f, 0.42f, s)) : s < 0.20f ? shade(c, -26) : sd;
                    green = 0;
                }
            }
            /* is there a face above? */
            for (int k = 1; k <= UP - 3 && !hit; k++)
                if (L.lv[j - k][i] > lv) hit = k, dl = L.lv[j - k][i] - lv;
            deep = FACE * (dl > 2 ? 2 : dl);
            pd = L.nroad ? seg_dist(L.road, L.nroad, (float)ax + 0.5f, (float)ay + 0.5f) : 99;
            if (hit && hit <= deep) {
                /* from the top of the face the river falls */
                const FwTile *top = hd_tile(w, ax, ay - hit);
                if (river || (L.nriver && seg_dist(L.river, L.nriver, (float)ax + 0.5f, (float)(ay - hit) + 0.5f) < wide - 0.4f)) {
                    c = 0;
                    MOVES(MV_FALL, hit, deep);
                } else if (pd < 4.6f) {
                    /* a path climbs it by steps */
                    int s = hit % 5;
                    c = s == 0 ? 0x5e4630 : s == 1 ? 0xf0d8a4 : pd > 3.6f ? 0x7a5c3e : 0xcfae78;
                } else {
                    c = earthen(ax, ay, hit, deep, top->biome, top->terrain == T_MOUNTAIN || top->terrain == T_SNOW, lawn(w, ax, ay - hit, ax, ay - hit, top->biome));
                }
                goto done;
            }
            /* water in its bed: a bank of earth on the far side, a lit edge on the near */
            if (river) {
                float up4 = seg_dist(L.river, L.nriver, (float)ax + 0.5f, (float)ay - 3.5f), up1 = seg_dist(L.river, L.nriver, (float)ax + 0.5f, (float)ay - 0.5f);
                if (pd < 4.8f && !(t->flags & TF_RIVER ? 0 : 1)) {
                    /* a bridge: planks across, rails at its edges */
                    c = pd > 3.9f ? 0x5a3e26 : (ax + ay / 3) % 4 == 0 ? 0x7a5636 : (h & 3) ? 0xb08456 : 0xa0764a;
                    goto done;
                }
                if (up1 >= wide) c = 0x5a4230;
                else if (up4 >= wide) c = (ax + (int)(fh(ax / 3, 2, 89) & 1)) % 4 == 0 ? 0x745339 : 0x8a6846;
                else {
                    c = 0;
                    MOVES(MV_RIVER, rd > wide - 1.1f, hit && hit < deep + 11 ? hit - deep : 0);
                }
                goto done;
            }
            if (rd < wide + 1.2f) c = green ? shade(c, -34) : shade(c, -18);
            /* paths, worn into the grass */
            if (pd < 4.3f || (t->flags & TF_ROAD && square_at(w, ax, ay))) {
                float e = pd < 4.3f && !square_at(w, ax, ay) ? pd : 0;
                c = h % 17 == 0 ? 0xc49c62 : h % 11 == 0 ? 0xf0dcac : mix(0xdcbc80, 0xe6cc96, vnoise(ax * 11, ay * 11, 75));
                if (e > 3.3f + (float)(h >> 9 & 3) / 5) c = 0xb48c56;
            } else if (pd < 5.4f && green) {
                c = shade(c, -20);
            }
            /* the shade a face throws on the ground before it, the lit rim above a drop */
            if (hit > deep && hit <= deep + 5) c = shade(c, -(deep + 6 - hit) * 8);
            if (L.lv[j + 1][i] < lv && green) c = shade(c, 16);
            else if (L.lv[j - 1][i] < lv) c = shade(c, -46);                     /* its far edge, against the land behind */
            else if (L.lv[j][i - 1] < lv) c = shade(c, 26);                      /* its sides: the one the light falls on */
            else if (L.lv[j][i + 1] < lv) c = shade(c, -52);                     /* and the other */
            else if (L.lv[j][i - 1] > lv || L.lv[j][i - 2] > lv) c = shade(c, -30);  /* which throws a little shade */
            if (L.fire) {
                /* burning ground: charred at its edge, flames in the middle, its outline that of no tile */
                float s = fire_share(w, ax, ay);
                if (s > 0.46f) MOVES(MV_FIRE, s * 255, 0);
                else if (s > 0.24f) c = mix(c, 0x241a18, (int)((s - 0.24f) * 1100) > 230 ? 230 : (int)((s - 0.24f) * 1100));
            }
            if (t->wet) c = mix(c, 0x3a5a90, (t->wet & 0xf0) / 6);
            if (t->acid) c = mix(c, 0x80d020, (t->acid & 0xf8) / 4);
        done:
            g->col[y * 16 + x] = (c & 0xffffff) | (emit ? 0x01000000 : 0);
        }
}
#undef MOVES

/* the water of a tile (and its fire) as it is in this frame */
static void land_moves(const FwWorld *w, int tx, int ty, uint32_t frame, GroundTile *g)
{
    for (int k = 0; k < 256; k++) {
        int ax = tx * 16 + (k & 15), ay = ty * 16 + (k >> 4), emit = 0;
        uint32_t c;
        switch (g->mv[k]) {
        case MV_SEA:
            c = ocean(w, (float)g->p[k] / 255, (float)g->q[k] / 60 - 1, ax, ay, frame, &emit);
            break;
        case MV_RIVER: {
            /* slow light and dark in it, and short bright ripples carried along */
            int fl = vnoise(ax * 11 + (int)frame, ay * 17 - (int)frame * 2, 70), rp = vnoise(ax * 47, ay * 88 - (int)frame * 7, 79);
            c = mix(0x3a98ad, 0x56b6bf, fl);
            if (g->p[k]) c = 0xc4ecec;
            else if (rp > 206) c = 0xaee4e6;
            else if (rp > 178) c = mix(c, 0x8fd4d8, 130);
            else if (rp < 52) c = shade(c, -12);
            /* foam below a fall */
            if (g->q[k] && vnoise(ax * 34, ay * 34 + (int)frame * 14, 72) > 96 + g->q[k] * 9) c = 0xf2fcfc;
            break;
        }
        case MV_FALL: {
            int st = vnoise(ax * 60, (ay * 9 - (int)frame * 26), 68), hit = g->p[k], deep = g->q[k];
            c = st > 184 ? 0xe4f8f8 : st > 146 ? 0xa0dce2 : st > 100 ? 0x70c4d0 : 0x4eacbe;
            if (hit < 3) c = 0xd4f2f2;
            if (hit > deep - 7 && vnoise(ax * 40, ay * 40 + (int)frame * 18, 69) > 104) c = 0xf6fdfd;
            break;
        }
        case MV_FIRE: {
            /* tongues that climb, narrow at their tips; embers between */
            int up = vnoise(ax * 46, ay * 26 + (int)frame * 22, 76), wide = vnoise(ax * 30 + (int)frame * 3, ay * 12 + (int)frame * 9, 78);
            int f = (up * 2 + wide) / 3 + ((int)g->p[k] - 230) / 3;
            c = f > 176 ? 0xfff2a8 : f > 152 ? 0xffcc48 : f > 130 ? 0xff9424 : f > 110 ? 0xe04e18 : f > 94 ? 0x8a2412 : fh(ax, ay, frame / 9) % 13 == 0 ? 0xd8501c : 0x2a1a16;
            emit = f > 94;
            break;
        }
        default: continue;
        }
        g->col[k] = (c & 0xffffff) | (emit ? 0x01000000 : 0);
    }
}

/* ---- from far away: every tile of the painted land made small, four art
   pixels to a side, once, and again when the tile changes */
typedef struct {
    uint64_t key;
    uint8_t c[16][3], half[4][3], whole[3];
} FarTile;

#define ROUGH 2                                        /* a key: not painted yet, known by a few points; the real ones are odd */
static FarTile *gFar;
static int gParts;                                     /* cores at work on the land */
static int gFarN, gFarOn;
static uint64_t gFarSeed;
static int gFarNext;                        /* how far the painting in idle time has come */
static int64_t gFarUntil;                              /* when the painting of new tiles stops for this frame */

static int64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static uint64_t gGroundSeed;                           /* the world whose land is kept */
static int64_t gGroundUntil;

static void land_tile(const FwWorld *w, int tx, int ty, GroundTile *g, int step);
static void land_moves(const FwWorld *w, int tx, int ty, uint32_t frame, GroundTile *g);

/* all that the picture of a tile's land depends on, in one number */
static uint64_t land_key(const FwWorld *w, int tx, int ty)
{
    uint64_t key = fw_mix(((uint64_t)tx << 32) ^ (uint64_t)ty ^ w->seed);
    const FwTile *t0 = fw_ctile(w, tx, ty);
    for (int dy = -4; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++) {
            const FwTile *t = fw_ctile(w, clampi(tx + dx, 0, w->w - 1), clampi(ty + dy, 0, w->h - 1));
            key = (key ^ ((uint64_t)t->terrain | (uint64_t)soft_height(w, clampi(tx + dx, 0, w->w - 1), clampi(ty + dy, 0, w->h - 1)) << 8 | (uint64_t)t->biome << 16 | (uint64_t)(t->flags & (TF_ROAD | TF_RIVER)) << 24 | (uint64_t)(t->fire != 0 && dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1) << 40)) * 0x9e3779b97f4a7c15ull;
            key ^= key >> 29;
        }
    key ^= fw_mix(((uint64_t)(t0->wet >> 4) << 8 | (uint64_t)(t0->acid >> 3) << 16 | (uint64_t)(t0->fire != 0)) + 0x77);
    return key | 1;
}

int fw_render_patience = 16;                /* thousandths of a second a frame for painting new land */

/* the height at an art pixel, between the middles of the four tiles round it (height_at knows only what is in view) */
static float sea_floor(const FwWorld *w, int ax, int ay)
{
    int x = fdiv(ax - 8, 16), y = fdiv(ay - 8, 16);
    float fx = ((float)(ax - 8 - x * 16) + 0.5f) / 16, fy = ((float)(ay - 8 - y * 16) + 0.5f) / 16, h[2];
    for (int j = 0; j < 2; j++) {
        float a = fw_ctile(w, clampi(x, 0, w->w - 1), clampi(y + j, 0, w->h - 1))->height, b = fw_ctile(w, clampi(x + 1, 0, w->w - 1), clampi(y + j, 0, w->h - 1))->height;
        h[j] = a + (b - a) * fx;
    }
    return h[0] + (h[1] - h[0]) * fy;
}

/* a tile whose turn has not come: as it is from afar, a point in sixteen */
static void rough_tile(const FwWorld *w, int tx, int ty, GroundTile *g)
{
    const FwTile *t = fw_ctile(w, tx, ty);
    const FarTile *f = gFar && gFarSeed == w->seed && gFarN >= w->w * w->h ? &gFar[ty * w->w + tx] : NULL;
    uint32_t c[16];
    for (int k = 0; k < 16; k++) {
        int ax = tx * 16 + (k & 3) * 4 + 2, ay = ty * 16 + (k >> 2) * 4 + 2, emit = 0;
        if (f && f->key > ROUGH) c[k] = (uint32_t)(f->c[k][0] << 16 | f->c[k][1] << 8 | f->c[k][2]);
        else if (t->terrain == T_DEEP || t->terrain == T_SHALLOW) c[k] = ocean(w, 1, (97 - sea_floor(w, ax, ay)) / 60, ax, ay, 0, &emit);
        else c[k] = hd_ground(w, ax, ay, 0, &emit, NULL, 0);
        c[k] &= 0xffffff;
    }
    for (int k = 0; k < 256; k++) g->col[k] = c[(k >> 6) * 4 + (k >> 2 & 3)];
    g->key = 0, g->turn = 0, g->moving = 0, g->whole = 0;
}

static void ground_tile(const FwWorld *w, int tx, int ty, uint32_t frame, int64_t until)
{
    GroundTile *g = &gGround[(ty % GT_H) * GT_W + tx % GT_W];
    uint64_t key = land_key(w, tx, ty), turn;
    if (g->key != key) {
        if (now_ms() < until) {
            g->key = key, g->turn = 0, g->whole = 1;
            land_tile(w, tx, ty, g, 1);
        } else if (!g->key || g->x != tx || g->y != ty || gGroundSeed != w->seed) {
            if (g->whole || g->x != tx || g->y != ty) rough_tile(w, tx, ty, g);
        }                                                   /* else: as it was, for a few frames more */
        g->x = (int16_t)tx, g->y = (int16_t)ty;
    }
    if (!g->moving)
        return;
    turn = (frame + (gHdSlow > 4 ? fh(tx, ty, 5) % (uint32_t)gHdSlow : 0)) / (uint32_t)gHdSlow + 1;
    if (g->turn != turn) {
        g->turn = turn;
        land_moves(w, tx, ty, frame, g);
    }
}

/* every tile in view, some rows of them on each core */
static void ground_rows(const Band *b, int part, int parts)
{
    const FwView *v = b->v;
    int z = v->zoom, rows = v->h / z + 3, cols = v->w / z + 3;
    /* from the middle outwards, so that what is looked at comes first */
    for (int n = part; n < rows; n += parts) {
        int ty = v->cam_y - 1 + (n & 1 ? rows / 2 - 1 - n / 2 : rows / 2 + n / 2);
        for (int i = 0; i < cols; i++) {
            int tx = v->cam_x - 1 + (i & 1 ? cols / 2 - 1 - i / 2 : cols / 2 + i / 2);
            if (fw_in(b->w, tx, ty)) ground_tile(b->w, tx, ty, b->frame, gGroundUntil);
        }
    }
}

static uint32_t kingdom_colour(const FwKingdom *K);

/* whose land: the colour a town's border shows. In a match its god's, or
   else its kingdom's (whose colour its roofs wear in any case) */
static uint32_t border_colour(const FwWorld *w, const FwVillage *V)
{
    if (V->patron && w->mode >= FW_ASCENSION && w->pan.god[(V->patron - 1) % FW_MAX_GODS].joined) return fw_god_colour[(V->patron - 1) % FW_MAX_GODS];
    return V->kingdom ? kingdom_colour(&w->kin[V->kingdom - 1]) : 0xc8c0b0;
}

/* on a town's border: 1 the line, 2 beside it, 0 neither. The line is the
   smoothed edge of the tiles it owns; whose is the town the point is in */
static int on_border(const FwWorld *w, int ax, int ay, float px, int *whose)
{
    float x = ((float)ax + 0.5f) / 16, y = ((float)ay + 0.5f) / 16, ux, uy, own = 0;
    int cx = ax >> 4, cy = ay >> 4, v = fw_ctile(w, cx, cy)->village, same = 1;
    static __thread int lx = -1, ly = -1, lsame, lshore;       /* asked for many points of one tile in a row */
    *whose = v;
    if (cx != lx || cy != ly) {
        for (int dy = -1; dy <= 1 && same; dy++)
            for (int dx = -1; dx <= 1 && same; dx++) same = fw_in(w, cx + dx, cy + dy) && fw_ctile(w, cx + dx, cy + dy)->village == v;
        lx = cx, ly = cy, lsame = same, lshore = 1;
        for (int dy = -1; dy <= 1 && !same; dy++)
            for (int dx = -1; dx <= 1; dx++) {
                const FwTile *t = fw_ctile(w, clampi(cx + dx, 0, w->w - 1), clampi(cy + dy, 0, w->h - 1));
                if (is_wet(t->terrain) == (t->village != 0)) lshore = 0;
            }
    }
    same = lsame;
    /* the sea is border enough: no line along a shore or round every islet */
    if (same || lshore) return 0;
    if (!v)
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++)
                if (fw_in(w, cx + dx, cy + dy) && fw_ctile(w, cx + dx, cy + dy)->village) v = fw_ctile(w, cx + dx, cy + dy)->village;
    ux = x - (float)cx - 0.5f, uy = y - (float)cy - 0.5f;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (fw_in(w, cx + dx, cy + dy) && fw_ctile(w, cx + dx, cy + dy)->village == v) own += bspline(ux, dx) * bspline(uy, dy);
    *whose = own > 0.5f ? v : 0;
    own = (own - 0.5f) * 16;
    return own > 0 && own < px * 1.1f ? 1 : own > 0 && own < px * 2.4f ? 2 : 0;
}

/* snow over what was green: thick in places, thin in others */
static inline uint32_t snowed(uint32_t c, int ax, int ay)
{
    int r = (int)(c >> 16 & 255), g = (int)(c >> 8 & 255), b = (int)(c & 255), lie, n;
    if (g < b + 6 || g < r - (b < g - 50 && b < 110 ? 30 : 14)) return c;      /* grass, green or parched; not paths, sand or earth */
    n = vnoise(ax * 7, ay * 7, 39) + (vnoise(ax * 29, ay * 29, 40) - 128) / 4;
    lie = n > 104 ? 226 : n > 84 ? 150 : n > 64 ? 80 : 36;
    return mix(c, shade(0xe2ebf5, (g - 128) / 3), lie * gSnow >> 8);
}

/* light and cloud shade for four pixels by four */
typedef struct { int l[3], cloud, y; } Lit4;

static void draw_band_hd(const Band *b)
{
    Lit4 soft[1024];
    const FwWorld *w = b->w;
    const FwView *v = b->v;
    int z = v->zoom;
    for (int i = 0; i < 1024; i++) soft[i].y = -1;
    for (int sy = b->y0; sy < b->y1; sy++) {
        uint32_t *row = b->px + (size_t)(v->y + sy) * (size_t)b->stride + v->x;
        int wy = sy + b->oy + v->cam_y * z, ay = fdiv(wy * 16, z), last_ax = INT32_MIN, L[3] = { 256, 256, 256 }, lit = 0, cloud = 0;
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
                int emit;
                const FwTile *t = fw_ctile(w, tx, ty);
                const GroundTile *g = &gGround[(ty % GT_H) * GT_W + tx % GT_W];
                c = g->col[(ay & 15) * 16 + (ax & 15)];
                emit = (int)(c >> 24);
                if (z < 16) {
                    /* several art pixels to one of the screen's: their mean, not one of them */
                    int x1 = (ax & 15) < 15 ? 1 : 0, y1 = (ay & 15) < 15 ? 16 : 0;
                    const uint32_t *q = &g->col[(ay & 15) * 16 + (ax & 15)];
                    uint32_t a0 = q[0] & 0xffffff, a1 = q[x1] & 0xffffff, a2 = q[y1] & 0xffffff, a3 = q[x1 + y1] & 0xffffff;
                    c = (((a0 & 0xff00ff) + (a1 & 0xff00ff) + (a2 & 0xff00ff) + (a3 & 0xff00ff)) >> 2 & 0xff00ff) |
                        (((a0 & 0xff00) + (a1 & 0xff00) + (a2 & 0xff00) + (a3 & 0xff00)) >> 2 & 0xff00);
                }
                c &= 0xffffff;
                if (gSnow && !emit && !is_wet(t->terrain)) c = snowed(c, ax, ay);
                if (!emit) {
                    /* light and the clouds' shade change slowly: once for four pixels */
                    if ((sx & 3) == 0 || !lit) {
                        Lit4 *q = &soft[(sx >> 2) & 1023];
                        if (q->y == sy >> 2) L[0] = q->l[0], L[1] = q->l[1], L[2] = q->l[2], cloud = q->cloud, lit = 1;
                        else {
                        light_at(ax * 16 + 8, ay * 16 + 8, L), lit = 1, cloud = 0;
                        if (gSky.day > 40) {
                            int n = vnoise((ax * 16 - 700) / 6 + (int)b->frame * 2, (ay * 16 - 900) / 6, 77);
                            if (n > 175) cloud = (n - 175) * gSky.day / 3400;
                        }
                        *q = (Lit4){ { L[0], L[1], L[2] }, cloud, sy >> 2 };
                        }
                    }
                    c = litc(c, L);
                    if (cloud) c = shade(c, -cloud);
                }
                if (v->overlay == OV_NONE && !v->no_names) {
                    int who, e = on_border(w, ax, ay, z >= 12 ? 1.0f : 12.0f / (float)z, &who);
                    /* a light wash of the owner's colour, and a stitched line round it */
                    if (v->lit && who && w->vil[who - 1].kingdom == v->lit) {
                        /* the kingdom that is being looked at shines */
                        uint32_t bc = border_colour(w, &w->vil[who - 1]);
                        c = e ? mix(shade(bc, 60), 0xfff4c0, tri((int)b->frame * 8 + (ax + ay) * 6) / 2) : mix(c, bc, 34);
                    } else if (who && e) c = mix(c, border_colour(w, &w->vil[who - 1]), e == 1 && (ax + ay) % 7 < 5 ? 225 : 80);
                    else if (who && !is_wet(t->terrain)) c = mix(c, border_colour(w, &w->vil[who - 1]), 10);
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
}

static const char *const kBiomeNames[B_COUNT] = { "temperate", "desert", "tundra", "jungle", "savanna", "corrupt",
                                                "boreal", "autumn", "blossom", "badlands", "fungal", "crystal", "coral" };

static void far_bake(const FwWorld *w, int tx, int ty, FarTile *f, uint64_t key)
{
    static __thread GroundTile g;
    int half[4][3] = { { 0 } }, whole[3] = { 0 }, open = 1;
    /* open sea is worked out from its depth alone */
    for (int dy = -1; dy <= 1 && open; dy++)
        for (int dx = -1; dx <= 1 && open; dx++) {
            int t = fw_ctile(w, clampi(tx + dx, 0, w->w - 1), clampi(ty + dy, 0, w->h - 1))->terrain;
            open = t == T_DEEP || t == T_SHALLOW;
        }
    if (open) {
        int emit = 0;
        for (int k = 0; k < 16; k++) {
            int ax = tx * 16 + (k & 3) * 4 + 2, ay = ty * 16 + (k >> 2) * 4 + 2;
            uint32_t c = ocean(w, 1, (97 - sea_floor(w, ax, ay)) / 60, ax, ay, 0, &emit);
            for (int y = 1; y < 4; y += 2)
                for (int x = 1; x < 4; x += 2) g.col[((k >> 2) * 4 + y) * 16 + (k & 3) * 4 + x] = c;
        }
    } else {
        land_tile(w, tx, ty, &g, 2);
        if (g.moving) land_moves(w, tx, ty, 0, &g);
    }
    for (int k = 0; k < 16; k++) {
        int sum[3] = { 0 };
        for (int y = 1; y < 4; y += 2)
            for (int x = 1; x < 4; x += 2) {
                uint32_t c = g.col[((k >> 2) * 4 + y) * 16 + (k & 3) * 4 + x];
                sum[0] += c >> 16 & 255, sum[1] += c >> 8 & 255, sum[2] += c & 255;
            }
        for (int i = 0; i < 3; i++) {
            f->c[k][i] = (uint8_t)(sum[i] / 4);
            half[(k >> 3) * 2 + (k >> 1 & 1)][i] += sum[i];
            whole[i] += sum[i];
        }
    }
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 4; k++) f->half[k][i] = (uint8_t)(half[k][i] / 16);
        f->whole[i] = (uint8_t)(whole[i] / 64);
    }
    f->key = key;
}

/* until then it is known only roughly: a few points of it, without shores and steps */
static void far_rough(const FwWorld *w, int tx, int ty, FarTile *f, int z)
{
    const FwTile *t = fw_ctile(w, tx, ty);
    int n = z < 3 ? 2 : 4, sum[3] = { 0 };
    uint8_t p[4][4][3];
    for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++) {
            int ax = tx * 16 + (i * 2 + 1) * 8 / n, ay = ty * 16 + (j * 2 + 1) * 8 / n, emit = 0;
            uint32_t c = t->terrain == T_DEEP || t->terrain == T_SHALLOW ? ocean(w, 1, (97 - sea_floor(w, ax, ay)) / 60, ax, ay, 0, &emit) : hd_ground(w, ax, ay, 0, &emit, NULL, 0);
            for (int q = 0; q < 3; q++) p[j][i][q] = (uint8_t)(c >> (16 - q * 8)), sum[q] += p[j][i][q];
        }
    for (int q = 0; q < 3; q++) {
        for (int k = 0; k < 16; k++) f->c[k][q] = p[(k >> 2) * n / 4][(k & 3) * n / 4][q];
        for (int k = 0; k < 4; k++) f->half[k][q] = p[(k >> 1) * n / 2][(k & 1) * n / 2][q];
        f->whole[q] = (uint8_t)(sum[q] / (n * n));
    }
    f->key = ROUGH;
}

static void *far_main(void *arg)
{
    const Band *b = arg;
    const FwWorld *w = b->w;
    const FwView *v = b->v;
    int z = v->zoom, tw = v->w / z + 2, th = v->h / z + 2, n = 0;
    for (int ty = v->cam_y; ty <= v->cam_y + th; ty++)
        for (int tx = v->cam_x; tx <= v->cam_x + tw; tx++)
            if (fw_in(w, tx, ty) && (int)((hash2(tx >> 3, ty >> 3, 0xfa4) >> 3) % (uint32_t)gParts) == b->y0 && !gFar[ty * w->w + tx].key) far_rough(w, tx, ty, &gFar[ty * w->w + tx], z);
    /* in blocks, in a scattered order, so that nothing is seen to be wiped on */
    for (int pass = 0; pass < 8; pass++)
        for (int by = v->cam_y >> 3; by <= (v->cam_y + th) >> 3; by++)
            for (int bx = v->cam_x >> 3; bx <= (v->cam_x + tw) >> 3; bx++) {
                uint32_t q = hash2(bx, by, 0xfa4);
                if ((int)(q & 7) != pass || (int)((q >> 3) % (uint32_t)gParts) != b->y0) continue;
                for (int ty = by * 8; ty < by * 8 + 8; ty++)
                    for (int tx = bx * 8; tx < bx * 8 + 8; tx++) {
                        FarTile *f;
                        if (!fw_in(w, tx, ty)) continue;
                        f = &gFar[ty * w->w + tx];
                        if (f->key > ROUGH) {
                            uint64_t key;
                            if ((hash2(tx, ty, 9) + b->frame) % 48) continue;
                            key = land_key(w, tx, ty);
                            if (key != f->key) far_bake(w, tx, ty, f, key);
                        } else {
                            if ((++n & 31) == 0 && now_ms() > gFarUntil) return NULL;
                            far_bake(w, tx, ty, f, land_key(w, tx, ty));
                        }
                    }
            }
    return NULL;
}

/* the mean colour of a kind of tree, for woods seen from above the clouds */
static uint32_t far_tree(int biome)
{
    static uint32_t mean[B_COUNT];
    uint32_t *m = &mean[biome % B_COUNT];
    if (!*m) {
        static Stamp st;
        char nm[32];
        long r = 0, g = 0, b = 0, n = 0;
        const FwSprite *sp;
        snprintf(nm, sizeof nm, "tree_%s", kBiomeNames[biome % B_COUNT]);
        if ((sp = fw_spritef(nm, 0))) {
            sprite_stamp(&st, sp, 0xc83c32, 0xffd040, 0, 0);
            for (int y = st.y0; y <= st.y0 + (st.y1 - st.y0) * 2 / 3; y++)
                for (int x = st.x0; x <= st.x1; x++) {
                    uint32_t c = st.col[y][x];
                    if (!st.a[y][x]) continue;
                    r += c >> 16 & 255, g += c >> 8 & 255, b += c & 255, n++;
                }
        }
        *m = n ? 0x1000000 | (uint32_t)(r / n) << 16 | (uint32_t)(g / n) << 8 | (uint32_t)(b / n) : 0x1000000 | 0x3e7a34;
    }
    return *m & 0xffffff;
}

static void draw_band(const Band *b)
{
    Lit4 soft[1024];
    const FwWorld *w = b->w;
    const FwView *v = b->v;
    int z = v->zoom, objects = z >= FAR_OBJECTS;
    if (gHdOn) {
        draw_band_hd(b);
        return;
    }
    for (int i = 0; i < 1024; i++) soft[i].y = -1;
    for (int sy = b->y0; sy < b->y1; sy++) {
        uint32_t *row = b->px + (size_t)(v->y + sy) * (size_t)b->stride + v->x;
        int wy = sy + b->oy, ty = v->cam_y + fdiv(wy, z), ly = wy - fdiv(wy, z) * z, L[3] = { 256, 256, 256 }, lit = 0, cloud = 0;
        for (int sx = 0; sx < v->w; sx++) {
            int wx = sx + b->ox, tx = v->cam_x + fdiv(wx, z), lx = wx - fdiv(wx, z) * z;
            int X = tx * 256 + (lx * 256 + 128) / z, Y = ty * 256 + (ly * 256 + 128) / z;
            int emit = 0;
            uint32_t c;
            const FwTile *t;
            if (!fw_in(w, tx, ty)) {
                c = add(0x0a1a3e, 0x1a2a50, tri(sx + sy + (int)b->frame) / 8);
                row[sx] = litc(c, gSky.amb);
                continue;
            }
            t = fw_ctile(w, tx, ty);
            if (gFarOn && gFar[ty * w->w + tx].key) {
                const FarTile *f = &gFar[ty * w->w + tx];
                const uint8_t *q = z >= 3 ? f->c[(ly * 4 / z) * 4 + lx * 4 / z] : z == 2 ? f->half[ly * 2 + lx] : f->whole;
                c = (uint32_t)(q[0] << 16 | q[1] << 8 | q[2]);
                if (!objects && !t->building) {
                    /* woods and mountains, which have no pictures of their own this far up */
                    uint32_t h = hash2(tx * 2 + (lx * 2 / z), ty * 2 + (ly * 2 / z), 0x7ee);
                    if (t->terrain == T_FOREST && h % 100 < 74) c = shade(far_tree(t->biome), (int)(h >> 8) % 40 - 26);
                    else if (t->terrain == T_MOUNTAIN && t->biome != B_BADLANDS) {
                        int ridge = vnoise(X * 3 + Y, Y * 2, 47) - vnoise(X * 3 + Y + 160, Y * 2 + 60, 47);
                        c = shade(t->height > 215 ? 0xdcc4ec : 0x9474b8, clampi(ridge, -60, 60));
                    }
                }
            } else {
                c = ground(w, t, X, Y, tx * z + lx, ty * z + ly, z, b->frame, &emit);
            }
            if (t->fire && !(gFarOn && gFar[ty * w->w + tx].key && z >= 3)) {
                int f = tri((int)(hash2(tx, ty, 3) & 511) + (int)b->frame * 40 + ly * 60 / (z ? z : 1));
                c = mix(0xd02000, 0xffe060, f);
                emit = 1;
            }
            if (t->building && !t->fire && !objects) {
                    const FwVillage *vl = t->village ? &w->vil[t->village - 1] : NULL;
                    static const uint32_t dots[BL_COUNT] = { 0, 0xb06a3a, 0xc07a4a, 0xd8c090, 0xa0a0a8, 0x4a4440,
                                                             0x9a3aa8, 0xffd040, 0xffe080, 0xfff0b0, 0xc09050, 0x505050,
                                                             0x8a6a3a, 0x606060, 0x8a3030, 0xd0a040, 0x7a4a24, 0xb0a0c0,
                                                             0x909098, [BL_MANOR] = 0xc88050, [BL_KEEP] = 0xe8d8a8, [BL_BURNT] = 0x302828 };
                    c = dots[t->building < BL_COUNT ? t->building : 0];
                    if (vl && vl->kingdom && !FW_IS_RUBBLE(t->building)) c = mix(c, kingdom_colour(&w->kin[vl->kingdom - 1]), ly * 2 < z ? 220 : 60);
            }
            if (gSnow && !emit && !is_wet(t->terrain) && !t->building) c = snowed(c, X >> 4, Y >> 4);
            if (!emit) {
                Lit4 *q = &soft[(sx >> 2) & 1023];
                if (((sx & 3) == 0 || !lit) && q->y == sy >> 2) {
                    L[0] = q->l[0], L[1] = q->l[1], L[2] = q->l[2], cloud = q->cloud, lit = 1;
                } else if ((sx & 3) == 0 || !lit) {
                    light_at(X, Y, L), lit = 1, cloud = 0;
                    if (gSky.day > 40) {
                        /* cloud shadows drifting east (cast south-east of their clouds) */
                        int n = vnoise((X - 700) / 6 + (int)b->frame * 2, (Y - 900) / 6, 77);
                        if (n > 175) cloud = (n - 175) * gSky.day / 3400;
                    }
                    *q = (Lit4){ { L[0], L[1], L[2] }, cloud, sy >> 2 };
                }
                c = litc(c, L);
                if (cloud) c = shade(c, -cloud);
            }
            /* clouds, seen from high above */
            if (z <= 4 && v->overlay == OV_NONE) {
                /* great soft heaps, their sunward side brighter */
                int n = vnoise(X / 13 + (int)b->frame, Y / 11, 77);
                if (n > 128) {
                    int fl = (n * 5 + vnoise(X / 5 + (int)b->frame * 2, Y / 4, 78) * 2 + vnoise(X / 2 + (int)b->frame * 5, Y / 2, 79)) / 8;
                    if (fl > 148) {
                        int lit = vnoise((X + 300) / 13 + (int)b->frame, (Y + 300) / 11, 77) < n;
                        uint32_t cc = litc(lit ? 0xf6f8fc : 0xd2dae8, gSky.amb);
                        c = mix(c, cc, clampi((fl - 148) * 9, 0, 230) * (z == 4 ? 26 : z == 3 ? 38 : 55) / 100);
                    }
                }
            }
            if (t->village && v->overlay == OV_NONE && !v->no_names && z >= 2) {
                int edge = (lx == 0 && fw_in(w, tx - 1, ty) && fw_ctile(w, tx - 1, ty)->village != t->village) ||
                           (lx == z - 1 && fw_in(w, tx + 1, ty) && fw_ctile(w, tx + 1, ty)->village != t->village) ||
                           (ly == 0 && fw_in(w, tx, ty - 1) && fw_ctile(w, tx, ty - 1)->village != t->village) ||
                           (ly == z - 1 && fw_in(w, tx, ty + 1) && fw_ctile(w, tx, ty + 1)->village != t->village);
                if (edge) c = mix(c, border_colour(w, &w->vil[t->village - 1]), 190);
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

static void *ground_main(void *arg)
{
    const Band *b = arg;
    ground_rows(b, b->y0, gParts);
    return NULL;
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

enum { OB_CREATURE, OB_BUILDING, OB_SPRITE, OB_WARD, OB_GROWTH, OB_MASSIF };
typedef struct {
    int y, x;            /* the foot, on the screen */
    int idx;             /* creature index, or tile x | y << 16 */
    uint8_t type, var;
    const FwSprite *spr; /* OB_SPRITE: a picture from the sheets */
} Obj;
static Obj *gObj;
static int gNObj, gObjCap;
static uint32_t *gMask, gMaskFrom;
static _Thread_local uint32_t gSerial;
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
    /* seen from high up, the long shadows of morning are only streaks */
    if (v->zoom < 12) sdx = clampi(sdx, -180, 180);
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

static _Thread_local Stamp gSt;

/* small things about towns and the wild, decided by place: campfires,
   wells, haystacks, bushes, rocks and flowers */
static int iabs2(int v) { return v < 0 ? -v : v; }
int under_building(const FwWorld *w, int x, int y);      /* life.c */
static int decor_at(const FwWorld *w, int tx, int ty)
{
    const FwTile *t = fw_ctile(w, tx, ty);
    uint32_t h = hash2(tx, ty, 0xdec);
    /* the fire on the square, where the town meets */
    if (t->village && !t->building && tx == w->vil[t->village - 1].cx && ty == w->vil[t->village - 1].cy + 2 && !is_wet(t->terrain)) return DE_CAMPFIRE;
    if (t->building || (t->flags & TF_ROAD) || t->fire || is_wet(t->terrain) || t->terrain == T_LAVA)
        return DE_NONE;
    if (t->village) {
        const FwVillage *V = &w->vil[t->village - 1];
        if (iabs2(tx - V->cx) <= 2 && ty >= V->cy && ty <= V->cy + 2) return DE_NONE;
        if (t->terrain == T_FARM) return h % 11 == 0 && !under_building(w, tx, ty) ? DE_HAY : DE_NONE;
        /* barrels by the doors of those who fill or empty them */
        for (int dx = -2; dx <= 2; dx += 4) {
            int b = fw_in(w, tx + dx, ty) ? fw_ctile(w, tx + dx, ty)->building : 0;
            if ((b == BL_TAVERN || b == BL_GRANARY || b == BL_SMITHY || b == BL_MARKET || b == BL_FISHERY || b == BL_BARRACKS) && !under_building(w, tx, ty)) return DE_BARREL;
        }
        if (h % (gPainted ? 43 : 23) == 2 && !under_building(w, tx, ty)) return DE_BUSH;
        return DE_NONE;
    }
    if (t->terrain == T_GRASS || t->terrain == T_HILLS) {
        if (h % (gPainted ? 59 : 17) == 0) return DE_BUSH;
        if (h % (gPainted ? 83 : 43) == 1 || (t->terrain == T_HILLS && h % 29 == 2)) return DE_ROCK;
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


static uint32_t gFrameNow;
static int gZoomNow = 16;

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

/* a stamp made smaller, num/16 of its size: each new pixel the mean of what
   it covers, so the same art serves every zoom */
static void stamp_shrink(Stamp *s, int num)
{
    static _Thread_local Stamp t;
    int x0 = s->x0, y0 = s->y0, x1 = s->x1, y1 = s->y1;
    if (num >= 16 || x1 < 0)
        return;
    /* only what was drawn is worth copying */
    t.fx = s->fx, t.fy = s->fy;
    for (int y = y0; y <= y1; y++) {
        memcpy(t.col[y] + x0, s->col[y] + x0, sizeof t.col[0][0] * (size_t)(x1 - x0 + 1));
        memcpy(t.a[y] + x0, s->a[y] + x0, (size_t)(x1 - x0 + 1));
        memcpy(t.emit[y] + x0, s->emit[y] + x0, (size_t)(x1 - x0 + 1));
        memset(s->a[y] + x0, 0, (size_t)(x1 - x0 + 1));
    }
    s->x0 = ST_W, s->y0 = ST_H, s->x1 = s->y1 = -1;
    for (int y = fdiv((y0 - t.fy) * num, 16) - 1; y <= fdiv((y1 - t.fy) * num, 16) + 1; y++)
        for (int x = fdiv((x0 - t.fx) * num, 16) - 1; x <= fdiv((x1 - t.fx) * num, 16) + 1; x++) {
            int sx0 = fdiv(x * 16, num) + t.fx, sx1 = fdiv((x + 1) * 16 - 1, num) + t.fx;
            int sy0 = fdiv(y * 16, num) + t.fy, sy1 = fdiv((y + 1) * 16 - 1, num) + t.fy;
            int n = 0, all = 0, rr = 0, gg = 0, bb = 0, em = 0, dx = x + s->fx, dy = y + s->fy;
            for (int j = sy0; j <= sy1; j++)
                for (int i = sx0; i <= sx1; i++) {
                    all++;
                    if (i < x0 || j < y0 || i > x1 || j > y1 || !t.a[j][i])
                        continue;
                    n++, rr += (int)(t.col[j][i] >> 16 & 255), gg += (int)(t.col[j][i] >> 8 & 255), bb += (int)(t.col[j][i] & 255), em += t.emit[j][i];
                }
            if (n * 2 < all || dx < 0 || dy < 0 || dx >= ST_W || dy >= ST_H)
                continue;
            s->col[dy][dx] = rgb(rr / n, gg / n, bb / n);
            s->a[dy][dx] = 255;
            s->emit[dy][dx] = em * 2 > n;
            if (dx < s->x0) s->x0 = dx;
            if (dy < s->y0) s->y0 = dy;
            if (dx > s->x1) s->x1 = dx;
            if (dy > s->y1) s->y1 = dy;
        }
}

/* sprites without special colours are converted once */
static const Stamp *sprite_cached(const FwSprite *sp)
{
    static const FwSprite *keys[1024];
    static Stamp *vals[1024];
    static int zoom;
    unsigned k = (unsigned)(((uintptr_t)sp >> 4) * 2654435761u) & 1023;
    int num = gZoomNow < 16 ? gZoomNow : 16;
    if (num != zoom) {
        /* they are kept in the size they are shown */
        for (int n = 0; n < 1024; n++) free(vals[n]), vals[n] = NULL, keys[n] = NULL;
        zoom = num;
    }
    for (int n = 0; n < 1024; n++, k = (k + 1) & 1023) {
        if (keys[k] == sp)
            return vals[k];
        if (!keys[k]) {
            Stamp *st = calloc(1, sizeof *st);
            if (!st)
                return NULL;
            st->x1 = -1;
            sprite_stamp(st, sp, 0xc03030, 0xffd040, 0, 0);
            stamp_shrink(st, num);
            keys[k] = sp;
            vals[k] = st;
            return st;
        }
    }
    return NULL;
}

/* a person from the sheets: people, outfit by station and craft, a step of the walk */
static int person_sprite(const FwWorld *w, const FwCreature *k, int f, uint32_t frame, int night, Stamp *st)
{
    static const char *const peoples[FW_RACES] = { "folk", "folk", "sylvan", "stout", "grim", "orc", "ogre", "sky", "mer" };
    static const char *const jobs[JOB_COUNT] = { "plain", "farmer", "woodcutter", "miner", "builder", "smith", "priest",
                                                 "soldier", "trader", "fisher", "hunter", "scholar" };
    static const char *const weapons[WP_COUNT] = { "spear", "club", "spear", "axe", "sword", "bow", "sword", "hammer" };
    char nm[48], outfit[24];
    const FwSprite *sp;
    SpriteCtx cx;
    const FwVillage *home = k->village && w ? &w->vil[k->village - 1] : NULL;
    if (k->age < 6) snprintf(outfit, sizeof outfit, "child");
    else if (k->flags & CF_RULER) snprintf(outfit, sizeof outfit, "ruler");
    else if (k->flags & (CF_CAPTAIN | CF_CHIEF)) snprintf(outfit, sizeof outfit, "captain");
    else if (k->flags & CF_PROPHET) snprintf(outfit, sizeof outfit, "prophet");
    else if (k->flags & CF_OUTLAW) snprintf(outfit, sizeof outfit, "outlaw");
    else if (k->flags & CF_MISSION) snprintf(outfit, sizeof outfit, "priest");
    else if (k->job == JOB_SOLDIER)
        snprintf(outfit, sizeof outfit, "%s_%s", k->armor ? "guard" : "soldier", weapons[FW_WEAPON_TYPE(k->weapon) % WP_COUNT]);
    else snprintf(outfit, sizeof outfit, "%s", jobs[k->job % JOB_COUNT]);
    snprintf(nm, sizeof nm, "person_%s_%s%d", peoples[k->kind % FW_RACES], outfit, f);
    if (!(sp = fw_sprite(nm))) {
        /* children have no work */
        snprintf(nm, sizeof nm, "person_%s_%s0", peoples[k->kind % FW_RACES], outfit);
        if (!(sp = fw_sprite(nm))) return 0;
    }
    memset(&cx, 0, sizeof cx);
    cx.team = art_race_cloth[k->kind % FW_RACES];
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
static int creature_sprite(const FwCreature *k, int f, uint32_t frame, int night, Stamp *st)
{
    static const char *const names[K_COUNT] = {
        [K_SHEEP] = "sheep", [K_DEER] = "deer", [K_WOLF] = "wolf", [K_BEAR] = "bear", [K_RABBIT] = "rabbit",
        [K_FOX] = "fox", [K_BOAR] = "boar", [K_COW] = "cow", [K_CHICKEN] = "chicken", [K_CAMEL] = "camel",
        [K_PENGUIN] = "penguin", [K_MONKEY] = "monkey", [K_CRAB] = "crab", [K_FISH] = "fish", [K_EAGLE] = "eagle",
        [K_FROG] = "frog", [K_SKELETON] = "skeleton", [K_ZOMBIE] = "zombie", [K_DEMON] = "demon", [K_RIME] = "rime",
        [K_TROLL] = "troll", [K_GOLEM] = "golem", [K_WRAITH] = "wraith", [K_SLIME] = "slime", [K_TREANT] = "treant",
        [K_HARPY] = "harpy", [K_SANDWORM] = "sandworm", [K_SERPENT] = "serpent", [K_DRAGON] = "dragon",
        [K_VISITOR] = "visitor", [K_TITAN] = "titan", [K_PHOENIX] = "phoenix", [K_FORSAKEN] = "forsaken",
        [K_CARAVAN] = "caravan", [K_HORSE] = "horse", [K_GOAT] = "goat", [K_ELK] = "elk", [K_LIZARD] = "lizard",
        [K_TURTLE] = "turtle", [K_SNAIL] = "snail", [K_SQUIRREL] = "squirrel",
    };
    char nm[40];
    const FwSprite *sp;
    if (k->kind >= K_COUNT || !names[k->kind])
        return 0;
    if (FW_FLIES(k->kind)) f = (int)((frame / 6 + k->id) & 1);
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
                                                 "dock", "library", "wall_h0", "mill0", "barn", "well", "tavern", "fishery", "healer",
                                                 "statue1", "scaffold", "wonder", "manor", "keep", "fountain0", "arena", "lighthouse0", "garden0",
                                                 "gate0", "charred0" };
    static const char *const mills[4] = { "mill0", "mill1", "mill2", "mill3" }, *const founts[4] = { "fountain0", "fountain1", "fountain2", "fountain3" };
    if (b == BL_MILL) return mills[gFrameNow / 6 % 4];
    if (b == BL_FOUNTAIN) return founts[gFrameNow / 5 % 4];
    if (b == BL_LIGHTHOUSE && (gFrameNow / 24 & 1)) return "lighthouse1";
    if (b == BL_HUT || b == BL_HOUSE || b == BL_HALL || b == BL_MANOR || b == BL_KEEP) {
        static const char *const who[FW_RACES] = { "folk", "folk", "sylvan", "stout", "grim", "orc", "ogre", "sky", "mer" };
        static _Thread_local char nm[32];
        snprintf(nm, sizeof nm, "%s_%s_0", names[b], who[race > 0 && race < FW_RACES ? race : 0]);
        return nm;
    }
    return b > 0 && b < BL_COUNT ? names[b] : NULL;
}

static int is_walling(const FwWorld *w, int x, int y)
{
    int b = fw_in(w, x, y) ? fw_ctile(w, x, y)->building : 0;
    return b == BL_WALL || b == BL_GATE || b == BL_TOWER;
}

/* a building where it stands: homes come in several designs, walls join up,
   what belongs to a god shows it */
static const FwSprite *building_at(const FwWorld *w, int tx, int ty, int *flip)
{
    const FwTile *t = fw_ctile(w, tx, ty);
    const FwVillage *V = t->village ? &w->vil[t->village - 1] : NULL;
    int race = V ? V->race : 0, wood = race == K_SYLVAN || race == K_GRIM || race == K_ORC || race == K_OGRE || race == K_SKY;
    uint32_t h = hash2(tx, ty, 0x40e);
    const FwSprite *sp;
    char nm[32];
    *flip = 0;
    switch (t->building) {
    case BL_HUT: case BL_HOUSE: case BL_MANOR: {
        int n = t->building == BL_HOUSE ? 3 : 2;
        snprintf(nm, sizeof nm, "%s", building_sprite(t->building, race));
        nm[strlen(nm) - 1] = (char)('0' + h % (uint32_t)n);
        *flip = (int)(h >> 8 & 1);
        if ((sp = fw_sprite(nm))) return sp;
        break;
    }
    case BL_WALL: {
        int l = is_walling(w, tx - 1, ty), rr = is_walling(w, tx + 1, ty), u = is_walling(w, tx, ty - 1), d = is_walling(w, tx, ty + 1);
        return fw_spritef(l && rr && !(u || d) ? "wall_h" : u && d && !(l || rr) ? "wall_v" : (l || rr) && !(u || d) ? "wall_h" : "wall_c", wood);
    }
    case BL_GATE: return fw_spritef("gate", wood);
    case BL_GARDEN: return fw_spritef("garden", (int)(h & 1));
    case BL_BURNT: *flip = (int)(h >> 8 & 1); return fw_spritef("charred", (int)(h % 3));
    case BL_MONUMENT: return fw_spritef("statue", V && V->patron && w->pan.god[(V->patron - 1) % FW_MAX_GODS].joined ? 0 : 1 + (int)(h & 1));
    case BL_DOCK: if (V && V->pop >= 30 && (sp = fw_sprite("pier"))) return sp; break;
    }
    {
        const char *n = building_sprite(t->building, race);
        return n ? fw_sprite(n) : NULL;
    }
}

/* the great mountains: one to each patch of high ground, as large as it can
   carry, wide ones where the range is broad */
static int high_land(const FwWorld *w, int x, int y)
{
    const FwTile *t = fw_in(w, x, y) ? fw_ctile(w, x, y) : NULL;
    return t && t->terrain == T_MOUNTAIN && t->biome != B_BADLANDS;
}

static void collect_massifs(const FwWorld *w, const FwView *v, int ox, int oy)
{
    /* first the great ones, well inside a range and far apart; then lesser
       ones between them; foothills last, along its edge */
    static const struct { int bw, bh, reach, up, from, kinds, often; } layer[3] = {
        { 9, 6, 5, 2, 0, 3, 90 }, { 7, 4, 3, 1, 3, 3, 78 }, { 4, 3, 0, 0, 6, 4, 62 } };
    int z = v->zoom;
    for (int l = 0; l < 3; l++) {
        int BW = layer[l].bw, BH = layer[l].bh;
        for (int by = (v->cam_y - 2) / BH - 1; by <= (v->cam_y + v->h / z + 14) / BH; by++)
            for (int bx = (v->cam_x - 9) / BW - 1; bx <= (v->cam_x + v->w / z + 9) / BW; bx++) {
                uint32_t h = hash2(bx, by, 0x3a55 + (uint32_t)l);
                int x = bx * BW + (int)(h >> 4 & 255) * BW / 256, y = by * BH + (int)(h >> 12 & 255) * BH / 256, r = layer[l].reach, u = layer[l].up, clear = 1;
                const FwSprite *sp;
                if ((int)(h % 100) >= layer[l].often || !high_land(w, x, y)) continue;
                if (r && !(high_land(w, x - r, y) && high_land(w, x + r, y) && high_land(w, x, y - u) && high_land(w, x, y + u))) continue;
                /* roads, rivers and houses at its foot are left free */
                for (int dy = -u - 1; dy <= 1 && clear; dy++)
                    for (int dx = -r - 1; dx <= r + 1 && clear; dx++) {
                        const FwTile *t = fw_in(w, x + dx, y + dy) ? fw_ctile(w, x + dx, y + dy) : NULL;
                        clear = t && !t->building && !(t->flags & (TF_ROAD | TF_RIVER)) && !is_wet(t->terrain);
                    }
                if (!clear || !(sp = fw_spritef("range", layer[l].from + (int)(h >> 20) % layer[l].kinds))) continue;
                add_obj(OB_MASSIF, v->x + x * z + z / 2 - v->cam_x * z - ox + ((int)(h >> 8 & 15) - 7) * z / 16, v->y + y * z + z - v->cam_y * z - oy, x | y << 16, 0);
                gObj[gNObj - 1].spr = sp;
            }
    }
}

static const char *tree_name(int biome)
{
    static char nm[32];
    snprintf(nm, sizeof nm, "tree_%s", kBiomeNames[biome % B_COUNT]);
    return nm;
}

/* the heart of a town: the square and what is round it, kept clear of trees */
static int near_square(const FwWorld *w, int tx, int ty)
{
    int v = fw_ctile(w, tx, ty)->village;
    return v && abs(tx - w->vil[v - 1].cx) <= 4 && abs(ty - w->vil[v - 1].cy) <= 4;
}

static void collect_hd(const FwWorld *w, const FwView *v, int ox, int oy)
{
    int z = v->zoom;
    for (int ty = v->cam_y - 1; ty <= v->cam_y + v->h / z + 4; ty++)
        for (int tx = v->cam_x - 2; tx <= v->cam_x + v->w / z + 2; tx++) {
            const FwTile *t;
            uint32_t h;
            int sx, sy, id = (int)((uint32_t)tx | (uint32_t)ty << 16);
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
            /* a tree kept here and there among the houses */
            if (t->village && h % 13 == 4 && !near_square(w, tx, ty) && t->terrain == T_GRASS && !(t->flags & (TF_ROAD | TF_RIVER)) && !t->fire && !under_building(w, tx, ty)) {
                add_spr(fw_spritef(t->biome == B_TEMPERATE && h % 5 == 0 ? "tree_blossom" : tree_name(t->biome), (int)(h >> 8) % 6), sx + ((int)(h % 7) - 3) * z / 16, sy, id);
                continue;
            }
            if (t->fire && t->terrain != T_LAVA && h % 5 < 3) {
                char nm[12];
                snprintf(nm, sizeof nm, "flame%d", h % 3 == 0);
                add_spr(fw_spritef(nm, (int)((gFrameNow / 4 + h / 7) % 6)), sx + ((int)(h >> 5 & 7) - 3) * z / 14, sy + z / 6, id ^ 0x222);
                if ((h & 0xc00) == 0xc00) add_spr(fw_spritef("flame0", (int)((gFrameNow / 4 + h / 3) % 6)), sx - ((int)(h >> 5 & 7) - 3) * z / 8, sy - z / 3, id ^ 0x333);
            }
            if (gPainted && t->terrain == T_FARM && !t->fire && !under_building(w, tx, ty)) {
                uint32_t f = hash2((tx + 1000) / 5, (ty + 1000) / 4, 0xfa2);
                if (f % 8 != 7) add_spr(fw_spritef(f % 8 < 5 ? "wheat" : "greens", (int)(h & 3)), sx, sy - z / 4, id);
                continue;
            }
            if (gPainted && !t->village && (t->terrain == T_GRASS || t->terrain == T_HILLS) && !(t->flags & (TF_ROAD | TF_RIVER))) {
                if (h % 97 == 3) add_spr(fw_spritef("boulders", (int)(h >> 9 & 3)), sx, sy, id);
                else if (h % 37 == 5) add_spr(fw_spritef("fern", (int)(h >> 9 & 3)), sx, sy, id);
                else if (h % 29 == 7) add_spr(fw_spritef("tallgrass", (int)(h >> 9 & 3)), sx, sy, id);
            }
            switch (t->terrain) {
            case T_FOREST: {
                if (t->village && (under_building(w, tx, ty) || near_square(w, tx, ty))) break;
                if (gPainted && (h >> 16) % 100 > (t->biome == B_FUNGAL ? 28 : 46)) {
                    /* a clearing: undergrowth */
                    if (h % 3 == 0) add_spr(fw_spritef(h & 64 ? "fern" : "tallgrass", (int)(h >> 9 & 3)), sx, sy, id);
                    break;
                }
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
                if (gPainted && t->biome != B_BADLANDS) break;          /* whole mountains, below */
                if (t->biome == B_BADLANDS) {
                    if (h % 4 == 0) add_spr(fw_spritef("tree_badlands", (int)(h >> 8 & 3)), sx + ((int)(h % 5) - 2) * z / 16, sy + z / 4, id);
                } else if (((tx + 2 * ty) % 3 == 0 && h % 2 == 0) || h % 5 == 0)
                    add_spr(fw_spritef(t->height > 200 || t->biome == B_TUNDRA || h % 3 == 0 ? "mountain" : "hill_peak",
                                       (int)(h % 3)), sx + ((int)(h % 5) - 2) * z / 16, sy + z / 4, id);
                break;
            case T_ASH:
                if (h % 3 == 0) add_spr(fw_spritef("burnt", (int)(h % 3)), sx, sy, id);
                break;
            case T_SAND:
                if (t->biome == B_BADLANDS && h % 17 == 0) add_spr(fw_spritef("tree_badlands", (int)(h >> 8) % 6), sx, sy, id);
                else if (t->biome == B_CORAL && h % 21 == 0) add_spr(fw_spritef("tree_coral", (int)(h >> 8) % 6), sx, sy, id);
                else if (t->biome == B_DESERT && h % 23 == 0) add_spr(fw_spritef("tree_desert", (int)(h % 6)), sx, sy, id);
                else if (t->biome == B_DESERT && h % 31 == 1) add_spr(fw_sprite("cactus"), sx, sy, id);
                break;
            case T_SHALLOW:
                if (t->biome == B_CORAL && h % 5 == 0) add_spr(fw_spritef("reef", (int)(h >> 8 & 3)), sx + ((int)(h >> 11 & 7) - 3) * z / 16, sy - z / 4, id);
                break;
            case T_SWAMP:
                if (h % 5 == 1) add_spr(fw_spritef("lily", (int)(h >> 8 & 3)), sx, sy - z / 3, id);
                if (h % 3 == 0) add_spr(fw_sprite("reeds"), sx + ((int)(h % 5) - 2) * z / 16, sy, id);
                break;
            case T_GRASS: case T_HILLS:
            {
                static const uint8_t often[B_COUNT] = { 47, 0, 61, 29, 19, 53, 31, 27, 23, 17, 21, 15, 23 };
                char nm[32];
                if (!often[t->biome % B_COUNT] || (t->village && (under_building(w, tx, ty) || near_square(w, tx, ty))))
                    break;
                if (h % often[t->biome % B_COUNT] == 0) {
                    snprintf(nm, sizeof nm, "tree_%s", kBiomeNames[t->biome % B_COUNT]);
                    add_spr(fw_spritef(nm, (int)(h >> 8) % 6), sx, sy, id);
                } else if (t->biome == B_FUNGAL && h % 9 == 1) {
                    add_spr(fw_spritef("toadstool", (int)(h >> 8 & 3)), sx + ((int)(h >> 11 & 7) - 3) * z / 16, sy - z / 4, id);
                } else if (t->biome == B_CRYSTAL && h % 13 == 1) {
                    add_spr(fw_spritef("shard", (int)(h >> 8 & 3)), sx + ((int)(h >> 11 & 7) - 3) * z / 16, sy - z / 4, id);
                } else if ((t->biome == B_TEMPERATE || t->biome == B_BLOSSOM || t->biome == B_AUTUMN) && h % 29 == 1) {
                    add_spr(fw_spritef("flowers", (int)(h >> 8 & 3)), sx + ((int)(h >> 11 & 7) - 3) * z / 16, sy - z / 4, id);
                }
            }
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

/* ------------------------------------------------------- how things move */

/*
 * The rules move a creature a tile at a time. What is seen travels evenly
 * after it, and hops: the shadow slides over the ground while the body
 * leaves it. Each kind has a gait of its own. All of this belongs to the
 * picture; the rules know nothing of it, and it needs no network.
 */
typedef struct {
    uint32_t id;
    float x, y, speed, phase;    /* tiles, tiles a second, 0 to 1 through a hop */
    float since;                 /* seconds it has stood */
    float drop;                  /* seconds since it was set down from above, or -1 */
    uint32_t frame;              /* last frame it was moved in */
    float face;                  /* -1 left to 1 right: they turn like a card */
    float hit, lunge;            /* seconds since struck, since striking; -1 long ago */
    uint8_t right, moving, wet, foot, away, was_hurt;
} Mover;

typedef struct { float beat, high; uint8_t waddle; } Gait;    /* seconds a hop; art pixels high */
static const Gait kGait[K_COUNT] = {
    [K_FOLK] = { 0.36f, 6, 0 }, [K_SYLVAN] = { 0.48f, 5, 0 }, [K_STOUT] = { 0.30f, 3, 1 }, [K_GRIM] = { 0.23f, 6, 0 },
    [K_ORC] = { 0.40f, 8, 0 }, [K_OGRE] = { 0.78f, 3, 1 }, [K_SKY] = { 0.70f, 14, 0 }, [K_MER] = { 0.42f, 3, 1 },
    [K_SHEEP] = { 0.38f, 3, 0 }, [K_DEER] = { 0.46f, 8, 0 }, [K_WOLF] = { 0.32f, 4, 0 }, [K_BEAR] = { 0.56f, 2, 1 },
    [K_RABBIT] = { 0.34f, 8, 0 }, [K_FOX] = { 0.28f, 4, 0 }, [K_BOAR] = { 0.32f, 3, 0 }, [K_COW] = { 0.56f, 2, 0 },
    [K_CHICKEN] = { 0.20f, 2, 0 }, [K_CAMEL] = { 0.62f, 3, 1 }, [K_PENGUIN] = { 0.30f, 2, 1 }, [K_MONKEY] = { 0.30f, 7, 0 },
    [K_CRAB] = { 0.16f, 1, 0 }, [K_FROG] = { 0.55f, 11, 0 }, [K_HORSE] = { 0.34f, 6, 0 }, [K_GOAT] = { 0.34f, 8, 0 },
    [K_ELK] = { 0.52f, 5, 0 }, [K_LIZARD] = { 0.14f, 1, 0 }, [K_SQUIRREL] = { 0.22f, 6, 0 },
    [K_SKELETON] = { 0.34f, 4, 0 }, [K_ZOMBIE] = { 0.70f, 1, 1 }, [K_DEMON] = { 0.42f, 7, 0 }, [K_RIME] = { 0.60f, 3, 1 },
    [K_TROLL] = { 0.66f, 4, 1 }, [K_GOLEM] = { 0.90f, 3, 1 }, [K_SLIME] = { 0.62f, 9, 0 }, [K_TREANT] = { 0.95f, 3, 1 },
    [K_TITAN] = { 0.85f, 4, 1 }, [K_FORSAKEN] = { 0.6f, 5, 0 }, [K_CARAVAN] = { 0.4f, 1, 0 },
};

#define MOVERS 65536
static Mover gMover[MOVERS];
static double gMoveAt;
static float gStep;               /* seconds since the frame before */
static uint32_t gNewest;          /* the youngest creature seen so far */
static double wall(void);

static uint8_t water_at(const FwWorld *w, float x, float y)
{
    int tx = clampi((int)x, 0, w->w - 1), ty = clampi((int)y, 0, w->h - 1);
    return (uint8_t)(is_wet(fw_ctile(w, tx, ty)->terrain) || (fw_ctile(w, tx, ty)->flags & (TF_RIVER | TF_ROAD)) == TF_RIVER);      /* a river without a bridge is waded */
}

static const FwWorld *gMoveW;

static void move_all(const FwWorld *w, uint32_t frame)
{
    double t = wall();
    (void)frame;
    gStep = gMoveAt > 0 && t > gMoveAt ? (float)(t - gMoveAt) : 0;
    if (gStep > 0.2f) gStep = 0.2f;
    gMoveAt = t;
    if (gMoveW != w || gNewest > w->next_id) gNewest = w->next_id;      /* another world */
    gMoveW = w;
}

/* where a creature is seen, brought up to this frame */
static const Mover *move_of(const FwCreature *k)
{
    const FwWorld *w = gMoveW;
    Mover *m = &gMover[k->id & (MOVERS - 1)];
    const Gait *G = &kGait[k->kind < K_COUNT ? k->kind : 0];
    uint32_t h = hash2((int)k->id, 0, 0x51);
    /* a little apart from each other, so a crowd is not a column */
    float person = FW_IS_PERSON(k->kind) ? 1.0f : FW_IS_ANIMAL(k->kind) ? 2.3f : 0.6f;       /* a herd spreads over its meadow */
    float tx = (float)k->x + 0.5f + ((float)(h & 255) - 128) / 360.0f * person, ty = (float)k->y + 0.5f + ((float)(h >> 8 & 255) - 128) / 460.0f * person;
    float dx, dy, d, want;
    if (m->id == k->id && m->frame == gFrameNow)
        return m;
    if (person > 2 && water_at(w, tx, ty) != water_at(w, (float)k->x + 0.5f, (float)k->y + 0.5f)) tx = (float)k->x + 0.5f, ty = (float)k->y + 0.5f;
    if (person > 2 && fw_in(w, (int)tx, (int)ty)) {
        /* beasts go round a house, not over its roof */
        int b = fw_ctile(w, (int)tx, (int)ty)->building;
        if (b && b != BL_RUIN && b != BL_GARDEN && b != BL_WALL && b != BL_GATE) ty = floorf(ty) + 1.3f, tx += h & 512 ? 0.9f : -0.9f;
    }
    dx = tx - m->x, dy = ty - m->y, d = sqrtf(dx * dx + dy * dy);
    if (m->id != k->id || gFrameNow - m->frame > 90 || d > 9) {
        memset(m, 0, sizeof *m);
        m->id = k->id;
        m->hit = m->lunge = -1;
        m->face = k->dir ? 1 : -1;
        m->x = tx, m->y = ty;
        m->right = k->dir;
        /* set down by a hand from above, unless born here */
        m->drop = k->id >= gNewest && k->age > 0 && !FW_IS_THING(k->kind) ? 0 : -1;
        if (k->id >= gNewest && !k->village && FW_IS_ANIMAL(k->kind)) m->drop = 0;
        m->frame = gFrameNow;
        m->wet = water_at(w, m->x, m->y);
        return m;
    }
    m->frame = gFrameNow;
    if (m->drop >= 0) {
        m->drop += gStep;
        if (m->drop > 0.6f) m->drop = -1;
    }
    if (d > 0.04f) {
        /* an even pace, quicker only when left behind */
        float step;
        want = 1.1f + d * 1.9f;
        m->speed += (want - m->speed) * (gStep * 5 > 1 ? 1 : gStep * 5);
        step = m->speed * gStep;
        if (step > d) step = d;
        m->x += dx / d * step, m->y += dy / d * step;
        if (fabsf(dx) > 0.06f) m->right = dx > 0;
        m->moving = 1;
        m->since = 0;
    } else {
        m->moving = 0;
        m->speed *= 0.8f;
        m->since += gStep;
    }
    /* a hop that has begun is finished */
    if (G->beat > 0 && (m->moving || m->phase > 0)) {
        m->phase += gStep / G->beat;
        if (m->phase >= 1) {
            m->phase = m->moving ? m->phase - 1 : 0;
            m->foot ^= 1;
            /* the heavy raise dust where they land */
            if ((k->kind == K_OGRE || k->kind == K_TROLL || k->kind == K_GOLEM || k->kind == K_TITAN || k->kind == K_BEAR) && !m->wet)
                burst(PT_DUST, m->x, m->y + 0.4f, 3, 0.03f, 0.04f, 18, 0xb8a888);
            if (m->phase > 1) m->phase = 0;
        }
    }
    if (m->hit >= 0 && (m->hit += gStep) > 0.45f) m->hit = -1;
    if (m->lunge >= 0 && (m->lunge += gStep) > 0.3f) m->lunge = -1;
    if (k->hurt == 6 && m->was_hurt < 6) m->hit = 0, m->away = (uint8_t)(h >> 20 & 1);
    m->was_hurt = k->hurt;
    m->wet = water_at(w, m->x, m->y);
    return m;
}

/* a blow lands: the one leans into it, the other reels away from it */
static void strike(uint32_t who, uint32_t whom, int x)
{
    Mover *a = &gMover[who & (MOVERS - 1)], *b = &gMover[whom & (MOVERS - 1)];
    if (a->id && (a->id & 0xffff) == who) {
        a->lunge = 0;
        if (b->id && fabsf(b->x - a->x) > 0.1f) a->right = b->x > a->x;
    }
    if (b->id && (b->id & 0xffff) == whom) b->hit = 0, b->away = b->x > (float)x + 0.5f;
}

/* those who have fallen lie a little while where they fell */
typedef struct { FwCreature c; float x, y, t; uint8_t right; } Fallen;
#define MAX_FALLEN 256
static Fallen gFallen[MAX_FALLEN];
static int gNFallen;

static void fallen(int x, int y, int kind, int job, int village)
{
    Fallen *f = &gFallen[gNFallen++ % MAX_FALLEN];
    memset(f, 0, sizeof *f);
    f->c.kind = (uint8_t)kind, f->c.job = (uint8_t)job, f->c.village = (uint16_t)village, f->c.age = 20;
    f->c.id = (uint32_t)(gNFallen * 977 + x * 31 + y);
    f->x = (float)x + 0.5f, f->y = (float)y + 0.5f;
    f->right = f->c.id & 1;
}

/* everyone has a temperament, and shows it in how they walk and stand:
   for the picture (and the Inspector) only */
enum { TP_PLAIN, TP_BOUNCY, TP_SHUFFLER, TP_PROUD, TP_DREAMER, TP_FIDGET, TP_DANCER, TP_CLOWN, TP_GRUMP, TP_GREETER, TP_COUNT };
static const char *const kTemper[TP_COUNT] = { "steady", "cheerful", "slow and thoughtful", "proud", "a dreamer", "restless", "always dancing", "a joker", "a grumbler", "everyone's friend" };
/* how often, of 16, each people has each */
static const uint8_t kTempers[FW_RACES][TP_COUNT] = {
    { 4, 2, 1, 1, 1, 2, 1, 1, 1, 2 },
    /* Folk */ { 4, 2, 1, 1, 1, 1, 1, 1, 1, 3 }, /* Sylvan */ { 2, 1, 2, 3, 4, 0, 3, 0, 0, 1 }, /* Stout */ { 5, 1, 2, 2, 0, 0, 0, 1, 4, 1 },
    /* Grim */ { 0, 3, 0, 0, 1, 6, 1, 5, 0, 0 }, /* Orc */ { 2, 3, 0, 5, 0, 2, 1, 1, 2, 0 }, /* Ogre */ { 3, 0, 5, 0, 3, 0, 0, 1, 3, 1 },
    /* Sky */ { 1, 3, 0, 3, 4, 1, 3, 0, 0, 1 }, /* Mer */ { 2, 3, 0, 1, 2, 1, 4, 1, 0, 2 },
};

static int temper_of(const FwCreature *k)
{
    int n = (int)(hash2((int)k->id, 11, 0x7e3) & 15), t = 0;
    const uint8_t *q = kTempers[FW_IS_PERSON(k->kind) ? k->kind : 0];
    while (t < TP_COUNT - 1 && n >= q[t]) n -= q[t++];
    return t;
}

typedef struct {
    int frame, lift, sunk, right;
    float tilt, wide, tall, shift;       /* radians to its front; a card's width; height; art pixels to its front */
    int middle;                          /* turns about its middle, not its feet */
    int asleep;
} Pose;
static _Thread_local Pose gPose;
static _Thread_local int gFlip;

static int at_place(const FwCreature *k) { return k->x == k->tx && k->y == k->ty; }

static Pose pose_of(const FwWorld *w, const FwCreature *k, const Mover *m, uint32_t frame)
{
    const Gait *G = &kGait[k->kind < K_COUNT ? k->kind : 0];
    uint32_t h = hash2((int)k->id, 3, 0x9a1);
    float p = m->phase, up = 4 * p * (1 - p);
    double t = gMoveAt + (double)(h & 1023) / 100.0;
    Pose r = { 0, 0, 0, m->right, 0, 1, 1, 0, 0, 0 };
    int tp = temper_of(k);
    float high = G->high, breath = (float)sin(t * (k->kind == K_GRIM ? 4.5 : k->kind == K_OGRE ? 1.3 : 2.4));
    int person = FW_IS_PERSON(k->kind);
    if (m->wet && !FW_FLIES(k->kind) && k->kind != K_SKY && k->kind != K_BOAT && k->kind != K_SKIFF && !FW_SWIMS(k->kind)) {
        /* up to the chest, bobbing */
        r.sunk = k->kind == K_MER ? 5 + (int)(tri((int)(t * 220)) > 128) : 4;
        r.frame = person ? (m->moving ? (int)(t * 3) & 1 : 0) : (int)(t * 3) & 1;
        r.tilt = (float)sin(t * (k->kind == K_MER ? 7 : 4)) * (m->moving ? 0.16f : 0.07f);
        return r;
    }
    if (p > 0) {
        /* a hop, and a lean that goes from side to side with the feet */
        static const float lean[FW_RACES] = { 0.1f, 0.15f, 0.08f, 0.24f, 0.28f, 0.19f, 0.15f, 0.1f, 0.26f };
        float side = person ? lean[k->kind] : G->waddle ? 0.16f : 0.09f, on = 0.07f;
        if (person) {
            if (tp == TP_BOUNCY || k->task == TASK_PLAY) high *= 1.4f;
            else if (tp == TP_SHUFFLER) high *= 0.5f, side *= 1.3f, on = 0.12f;
            else if (tp == TP_PROUD) high *= 0.85f, side *= 0.5f, on = -0.12f;
            else if (tp == TP_GRUMP) high *= 0.65f, on = 0.16f;
            else if (tp == TP_DANCER) side *= 1.6f, high *= 1.15f;
            if (k->mood < 30) high *= 0.6f, on += 0.1f;
            if (k->task == TASK_HAUL) high *= 0.6f, on += 0.1f;
            if (k->task == TASK_ARMY) {
                /* in step */
                p = (float)fmod(gMoveAt / G->beat, 1.0), up = 4 * p * (1 - p);
                side *= 0.6f, on = 0.14f;
            }
        }
        r.tilt = on + (m->foot ? side : -side) * (float)sin(p * 3.14159f);
        r.tall = 1 + 0.07f * (up - 0.35f);                       /* long in the air, short as it lands */
        r.lift = (int)(up * high + 0.5f);
        r.frame = person ? (p > 0.12f && p < 0.86f ? 1 : 2) : p > 0.1f && p < 0.6f;
        /* children turn cartwheels when the mood takes them */
        if (person && k->task == TASK_PLAY && hash2((int)k->id, (int)(t / 1.4), 77) % 4 == 0) {
            r.tilt = (float)fmod(t / 0.7, 1.0) * 6.2832f, r.middle = 1;
            r.lift += 2;
        }
    } else if (person && k->task == TASK_WORK && at_place(k)) {
        /* at its work, in its own rhythm; the lazier pause between strokes */
        float beat = k->kind == K_STOUT ? 0.7f : k->kind == K_OGRE ? 1.5f : k->kind == K_GRIM ? 0.45f : 0.95f;
        float q = (float)fmod(t / beat, 1.0);
        int rests = (int)(t / 4) % 5 == 4 && k->kind != K_STOUT;
        if (k->job == JOB_FARMER || k->job == JOB_WOODCUTTER || k->job == JOB_MINER || k->job == JOB_BUILDER || k->job == JOB_SMITH)
        {
            r.frame = rests ? 0 : q < 0.55f ? 3 : 4;
            /* the whole body goes into it */
            r.tilt = rests ? 0.04f * breath : q < 0.55f ? -0.16f * q / 0.55f : 0.24f * (1 - (q - 0.55f) / 0.45f);
        } else {
            r.tilt = 0.05f * breath;
        }
    } else if (person && k->task == TASK_SOCIAL && at_place(k)) {
        /* talk: they face each other; the one who speaks throws the whole body into it */
        const FwCreature *o = fw_neighbour(w, k);
        int slot = (int)(gMoveAt / 1.9), says = o ? ((slot + (k->id < o->id)) & 1) : (hash2((int)k->id, slot, 5) & 1);
        float s = (float)sin(t * 9), e = (float)fmod(gMoveAt / 1.9, 1.0);
        if (o) r.right = o->x != k->x ? o->x > k->x : (int)(k->id & 1);
        if (says) {
            switch (k->kind) {
            case K_ORC:                                          /* heads together, hard */
                r.tilt = e < 0.35f ? -0.25f * e / 0.35f : e < 0.5f ? 0.45f : 0.1f * s;
                r.shift = e >= 0.35f && e < 0.5f ? 4 : 0;
                break;
            case K_STOUT: r.tilt = 0.08f + 0.1f * (float)sin(t * 6); break;         /* a nodding beard */
            case K_SYLVAN: r.tilt = 0.14f * (float)sin(t * 2.2); break;            /* it is more of a song */
            case K_GRIM: r.tilt = 0.2f * (float)sin(t * 19), r.lift = (int)(3 * fabs(sin(t * 11))); break;
            case K_OGRE: r.tall = 1 + 0.06f * (float)sin(t * 5); break;            /* a belly laugh */
            case K_MER: r.tilt = 0.18f * (float)sin(t * 6), r.shift = 1.5f * (float)sin(t * 6); break;
            default: r.tilt = 0.1f * (float)sin(t * 7);
            }
            if (e > 0.6f && e < 0.85f) r.frame = 1;
        } else {
            r.tilt = 0.05f + 0.04f * (float)sin(t * 3);            /* and the other nods */
        }
        /* a hop now and then, each people its own way */
        float q = (float)fmod(t / (k->kind == K_ORC ? 1.1 : k->kind == K_GRIM ? 0.7 : 2.3), 1.0);
        if (q < 0.22f && k->kind != K_OGRE) {
            r.lift = (int)(4 * (q / 0.22f) * (1 - q / 0.22f) * (k->kind == K_ORC ? 6 : 3));
            r.frame = 1;
        }
        if (!o) r.right = (int)(t / 3.1) & 1;
        /* round the fire in the evening those who dance, dance */
        if (tp == TP_DANCER && gSky.day < 190) {
            r.tilt = 0.26f * (float)sin(t * 6.5), r.lift = (int)(5 * fabs(sin(t * 6.5))), r.frame = 1;
            r.right = (int)(t / 0.97) & 1;
        }
    } else if (person || FW_IS_ANIMAL(k->kind)) {
        /* nobody stands quite still: they breathe, and sway a little */
        r.tall = 1 + 0.035f * breath;
        r.tilt = person ? 0.035f * (float)sin(t * 1.3 + 1) : 0;
        /* a look the other way now and then */
        if (m->since > 1.2f && (int)(t / 1.7) % 4 == 0) r.right = !r.right;
        if (person && m->since > 0.8f) {
            /* and what their temperament has them do while they wait */
            float e = (float)fmod(t / 2.3, 1.0), s = (float)sin(e * 3.14159f);
            int act = hash2((int)k->id, (int)(t / 2.3), 0xac7) % 7;
            if (act < 3) switch (tp) {
            case TP_BOUNCY: r.lift = (int)(5 * fabs(sin(e * 9.42))), r.frame = r.lift > 1; break;            /* hops on the spot */
            case TP_SHUFFLER: r.tilt = 0.22f * s, r.tall = 1 - 0.06f * s; break;                             /* looks at the ground */
            case TP_PROUD: r.tilt = -0.18f * s, r.tall = 1 + 0.08f * s; break;                               /* chest out */
            case TP_DREAMER: r.tilt = -0.26f * s; break;                                                     /* looks at the sky */
            case TP_FIDGET: r.tilt = 0.12f * (float)sin(t * 24) * s, r.right = (int)(t * 5) & 1 ? r.right : !r.right; break;
            case TP_DANCER: r.right = (int)(e * 6) & 1, r.lift = (int)(3 * fabs(sin(e * 18.8))), r.frame = 1; break;   /* pirouettes */
            case TP_CLOWN:                                                                                   /* a somersault */
                if (act == 0) r.tilt = e < 0.4f ? e / 0.4f * 6.2832f : 0, r.lift = e < 0.4f ? (int)(12 * sin(e / 0.4 * 3.14159)) : 0, r.middle = 1;
                else r.tilt = 0.4f * (float)sin(e * 12.6f);
                break;
            case TP_GRUMP: r.lift = e < 0.5f && (int)(e * 16) & 1 ? 2 : 0, r.tilt = 0.1f; break;              /* stamps a foot */
            case TP_GREETER: r.frame = e < 0.7f, r.tilt = 0.14f * (float)sin(t * 10); break;                  /* waves */
            default: r.tall = 1 + 0.09f * s; break;                                                          /* stretches */
            }
        }
        /* grazing animals dip their heads */
        if (!person && m->since > 0.6f && (int)(t / 0.8) % 5 == 1) r.frame = 1;
    }
    if (k->kind == K_SNAIL || k->kind == K_TURTLE) r.frame = m->moving ? (int)(t * 1.5) & 1 : 0;
    if (k->task == TASK_WORK && k->job == JOB_FISHER && person)
        for (int d = 0; d < 2; d++) {
            int nx = k->x + (d ? 1 : -1);
            if (fw_in(w, nx, k->y) && is_wet(fw_ctile(w, nx, k->y)->terrain)) r.right = d;
        }
    /* asleep out of doors: lying down, chest going up and down */
    if (person && k->task == TASK_SLEEP && at_place(k) && m->since > 0.4f) {
        r.tilt = 1.5708f, r.lift = 0, r.frame = 0, r.asleep = 1;
        r.wide = 1 + 0.04f * breath;
    }
    /* a blow given, a blow taken */
    if (m->lunge >= 0) {
        float q = m->lunge / 0.3f, s = (float)sin(q * 3.14159f);
        r.tilt = 0.5f * s, r.shift = 6 * s, r.right = m->right;
        r.frame = person ? 4 : 1;
        r.lift += (int)(2 * s);
    }
    if (m->hit >= 0) {
        float q = m->hit / 0.45f, s = (1 - q) * (1 - q);
        r.tilt = (m->away == r.right ? 0.7f : -0.7f) * s * (1 - 0.5f * (float)sin(q * 12));
        r.shift = (m->away == r.right ? 5 : -5) * s;
        r.lift += (int)(6 * q * (1 - q) * 4 * 0.5f);
    }
    if (m->drop >= 0) {
        float q = m->drop / 0.26f;
        r.tilt = q < 1 ? 0.35f * (float)sin(m->drop * 40) : 0;
        r.tall = q > 1 && q < 1.6f ? 0.78f : 1;
        if (q < 1) r.lift = (int)(56 * (1 - q * q)), r.frame = person ? 1 : 0;
        else if (q < 1.5f) r.frame = person ? 2 : 0;
    }
    (void)frame;
    {
        /* turning round is a card turned over, thin half way */
        Mover *mm = &gMover[k->id & (MOVERS - 1)];
        float to = r.right ? 1 : -1, step = gStep / 0.075f;
        if (mm->id == k->id) {
            if (fabsf(to - mm->face) <= step) mm->face = to;
            else mm->face += to > mm->face ? step : -step;
            r.right = mm->face > 0;
            r.wide *= fabsf(mm->face) < 0.18f ? 0.18f : fabsf(mm->face);
        }
    }
    return r;
}

/* a creature's picture leaned, narrowed and stretched as its pose has it */
static void stamp_pose(Stamp *s, const Pose *p)
{
    static _Thread_local Stamp o;
    float sn = sinf(p->tilt), cs = cosf(p->tilt), px = (float)s->fx, py = (float)s->fy, lx = 1e9f, hx = -1e9f, ly = 1e9f, hy = -1e9f;
    int x0, x1, y0, y1;
    if (fabsf(p->tilt) < 0.02f && fabsf(p->wide - 1) < 0.04f && fabsf(p->tall - 1) < 0.025f)
        return;
    if (p->middle) py = (float)(s->y0 + s->y1) / 2;
    for (int y = s->y0; y <= s->y1; y++) {
        size_t n = (size_t)(s->x1 - s->x0 + 1);
        memcpy(&o.col[y][s->x0], &s->col[y][s->x0], n * 4);
        memcpy(&o.a[y][s->x0], &s->a[y][s->x0], n);
        memcpy(&o.emit[y][s->x0], &s->emit[y][s->x0], n);
        memset(&s->a[y][s->x0], 0, n);
    }
    o.x0 = s->x0, o.x1 = s->x1, o.y0 = s->y0, o.y1 = s->y1;
    /* only where its four corners go */
    for (int k = 0; k < 4; k++) {
        float ux = (float)(k & 1 ? o.x1 : o.x0) - px, uy = ((float)(k & 2 ? o.y1 : o.y0) - py) * p->tall;
        float dx = (ux * cs - uy * sn) * p->wide, dy = ux * sn + uy * cs;
        lx = dx < lx ? dx : lx, hx = dx > hx ? dx : hx, ly = dy < ly ? dy : ly, hy = dy > hy ? dy : hy;
    }
    x0 = clampi((int)floorf(px + lx) - 2, 0, ST_W - 1), x1 = clampi((int)ceilf(px + hx) + 2, 0, ST_W - 1);
    y0 = clampi((int)floorf(py + ly) - 2, 0, ST_H - 1), y1 = clampi((int)ceilf(py + hy) + 2, 0, ST_H - 1);
    s->x0 = ST_W, s->x1 = -1, s->y0 = ST_H, s->y1 = -1;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            /* pictures face right: a lean to the front is clockwise */
            float dx = (float)x - px, dy = (float)y - py;
            float ux = (dx / p->wide) * cs + dy * sn, uy = -(dx / p->wide) * sn + dy * cs;
            int sx = (int)floorf(ux + px + 0.5f), sy = (int)floorf(uy / p->tall + py + 0.5f);
            if (sx < o.x0 || sx > o.x1 || sy < o.y0 || sy > o.y1 || !o.a[sy][sx])
                continue;
            s->col[y][x] = o.col[sy][sx], s->a[y][x] = o.a[sy][sx], s->emit[y][x] = o.emit[sy][sx];
            if (x < s->x0) s->x0 = x;
            if (x > s->x1) s->x1 = x;
            if (y < s->y0) s->y0 = y;
            if (y > s->y1) s->y1 = y;
        }
}

/* below the water line it is not seen */
static void stamp_sink(Stamp *s, int rows)
{
    int cut = s->fy - rows;
    for (int y = cut; y <= s->y1 && y < ST_H; y++)
        if (y >= 0)
            for (int x = s->x0; x <= s->x1; x++) s->a[y][x] = 0;
    /* a ring of light where it breaks the surface */
    if (cut > 0 && cut < ST_H)
        for (int x = s->x0; x <= s->x1; x++)
            if (s->a[cut - 1][x]) s->col[cut - 1][x] = 0xcfeef0, s->a[cut - 1][x] = 200;
    if (s->y1 >= cut) s->y1 = cut - 1;
}

/* small pictures, seven by seven, over people's heads */
enum { EM_NOTE, EM_HEART, EM_FIST, EM_MUG, EM_SICK, EM_FOOD, EM_BANG, EM_STAR, EM_FISH, EM_SUN, EM_SLEEP, EM_COUNT };
static const char *const kEmote[EM_COUNT][7] = {
    { "...kk..", "...kkk.", "...k.k.", "...k...", ".kkk...", ".kkk...", "......." }, { ".rr.rr.", "rrrrrrr", "rrrrrrr", ".rrrrr.", "..rrr..", "...r...", "......." },
    { "..ooo..", ".ooooo.", ".ooooo.", ".oooo..", "..oo...", "..oo...", "......." }, { "wwwww..", "yyyyyk.", "yyyyy.k", "yyyyyk.", "yyyyy..", ".yyy...", "......." },
    { ".ggggg.", "gkggkgg", "ggggggg", "ggkkkgg", ".ggggg.", "..ggg..", "......." }, { "...oo..", "..oooo.", "..oooo.", "..ooo..", ".ww....", "ww.....", "......." },
    { "..rrr..", "..rrr..", "..rrr..", "...r...", ".......", "..rrr..", "..rrr.." }, { "...y...", "...y...", "yyyyyyy", ".yyyyy.", "..yyy..", ".yy.yy.", "......." },
    { ".......", "b..bbb.", "bbbbbkb", "bbbbbbb", "b..bbb.", ".......", "......." }, { "...y...", ".y.y.y.", "..yyy..", "yyyyyyy", "..yyy..", ".y.y.y.", "...y..." },
    { "bbbbb..", "...b...", "..b....", ".b.....", "bbbbb..", ".....bb", "....bb." },
};

static void draw_emote(const Canvas *c, int x, int y, int which, int u)
{
    int s = 11 * u, x0 = x - s / 2, y0 = y - s - 3 * u;
    for (int yy = 0; yy < s; yy++)
        for (int xx = 0; xx < s; xx++) {
            int a = xx / u, b = yy / u, corner = (a == 0 || a == 10) && (b == 0 || b == 10), rim = a == 0 || b == 0 || a == 10 || b == 10;
            if (!corner) blend(c, x0 + xx, y0 + yy, rim ? 0x4a4038 : 0xf8f4ea, 235);
        }
    for (int k = 0; k < 2 * u; k++) fill(c, x - u + k / 2, y0 + s + k, 2 * u - k, 1, 0x4a4038);
    for (int b = 0; b < 7; b++)
        for (int a = 0; a < 7; a++) {
            uint32_t col;
            switch (kEmote[which][b][a]) {
            case 'k': col = 0x2a2430; break;
            case 'r': col = 0xd83a44; break;
            case 'o': col = 0xc07a40; break;
            case 'y': col = 0xeab02a; break;
            case 'w': col = 0xd8d0c0; break;
            case 'g': col = 0x6ab050; break;
            case 'b': col = 0x4a8ad0; break;
            default: continue;
            }
            fill(c, x0 + (a + 2) * u, y0 + (b + 2) * u, u, u, col);
        }
}

/* what someone carries, the line they fish with, and what is on their mind */
static void draw_doings(const FwWorld *w, const Canvas *c, const FwCreature *k, int x, int y, int top, int z, const int *L)
{
    const FwVillage *V = k->village ? &w->vil[k->village - 1] : NULL;
    double t = gMoveAt + (double)(k->id % 977) * 0.37;
    int u = z / 16 < 1 ? 1 : z / 16, em = -1;
    uint32_t turn;
    if (gPose.sunk && z >= 12) {
        /* rings spreading round a swimmer */
        int r = (int)(t * 6) % 9 * u;
        for (int a = 0; a < 24; a++)
            blend(c, x + (int)(cosf((float)a * 0.262f) * (float)(r + 4 * u)), y - 3 * u + (int)(sinf((float)a * 0.262f) * (float)(r + 4 * u) * 0.4f), 0xe0f4f4, 120 - r * 12 / u);
    }
    if (!FW_IS_PERSON(k->kind))
        return;
    if (move_of(k)->drop > 0.24f) {
        /* where they came down */
        int r = (int)((move_of(k)->drop - 0.24f) * 70) * u + 4 * u;
        for (int a = 0; a < 48; a++)
            for (int q = 0; q < 2 * u; q++)
                blend(c, x + (int)(cosf((float)a * 0.131f) * (float)(r + q)), y + (int)(sinf((float)a * 0.131f) * (float)(r + q) * 0.45f), 0xffffff, 230 - r * 5 / u);
    }
    if (z < 12)
        return;
    if (k->task == TASK_HAUL && !gPose.sunk) {
        /* a load over the shoulder, by its trade */
        uint32_t a = 0xc8a878, b = 0x9a7a50;
        int wd = 7, ht = 5;
        switch (k->job) {
        case JOB_WOODCUTTER: a = 0xa8744a, b = 0x6e4a2c, wd = 12, ht = 3; break;
        case JOB_MINER: a = 0xa8a49c, b = 0x6e6a64, wd = 6, ht = 5; break;
        case JOB_FISHER: a = 0x90b8d8, b = 0x5a80a0, wd = 8, ht = 3; break;
        case JOB_HUNTER: a = 0xa86a48, b = 0x70402a, wd = 9, ht = 4; break;
        case JOB_SMITH: a = 0xc0c8d0, b = 0x80888e, wd = 8, ht = 2; break;
        case JOB_FARMER: a = 0xe0bc58, b = 0xa88434, wd = 8, ht = 5; break;
        }
        a = litc(a, L), b = litc(b, L);
        fill(c, x - (wd / 2 + 1) * u, top - (ht - 1) * u, (wd + 2) * u, (ht + 1) * u, litc(0x2a1e14, L));
        fill(c, x - wd / 2 * u, top - (ht - 1) * u + u / 2, wd * u, ht * u - u / 2, b);
        fill(c, x - wd / 2 * u, top - (ht - 1) * u + u / 2, wd * u, ht * u / 2, a);
    }
    if (k->task == TASK_WORK && k->job == JOB_FISHER && at_place(k)) {
        for (int d = 0; d < 4; d++) {
            int nx = k->x + (d == 1) - (d == 0), ny = k->y + (d == 2) - (d == 3);
            if (!fw_in(w, nx, ny) || !is_wet(fw_ctile(w, nx, ny)->terrain))
                continue;
            {
                int hx = x + (gFlip ? -9 : 9) * u, hy = top + 3 * u, bob = (int)(t * 2) & 1;
                int bx = x + (nx - k->x) * z * 5 / 4 + (d > 1 ? (gFlip ? -6 : 6) * u : 0), by = y + (ny - k->y) * z - z / 4 + bob * u;
                line(c, hx, hy, bx, by, 0xe8eef0, 170, 0);
                fill(c, bx - u, by - u, 2 * u, u, 0xe04030);
                fill(c, bx - u, by, 2 * u, u, 0xf8f4ea);
                if ((int)(t * 0.7) % 9 == 0) em = EM_FISH;
            }
            break;
        }
    }
    /* thoughts: seldom, and not all at once */
    turn = hash2((int)k->id, (int)(t / 2.5), 0xe307);
    if (em < 0 && fmod(t, 2.5) < 1.9) {
        if (gPose.asleep) em = turn % 3 == 0 ? EM_SLEEP : -1;
        else if (k->strain) em = turn % 11 == 0 ? EM_SICK : -1;
        else if (k->hurt > 0 || k->task == TASK_ARMY) em = turn % 11 == 0 ? EM_BANG : -1;
        else if (k->task == TASK_SOCIAL && at_place(k) && turn % 6 == 0) {
            static const uint8_t talk[FW_RACES][4] = {
                { EM_NOTE, EM_HEART, EM_MUG, EM_STAR }, { EM_MUG, EM_HEART, EM_NOTE, EM_SUN }, { EM_NOTE, EM_NOTE, EM_STAR, EM_HEART },
                { EM_MUG, EM_MUG, EM_MUG, EM_NOTE }, { EM_FIST, EM_BANG, EM_STAR, EM_FOOD }, { EM_FIST, EM_FIST, EM_FOOD, EM_MUG },
                { EM_FOOD, EM_FOOD, EM_FOOD, EM_HEART }, { EM_NOTE, EM_SUN, EM_SUN, EM_STAR }, { EM_NOTE, EM_FISH, EM_NOTE, EM_HEART } };
            em = talk[k->kind % FW_RACES][turn >> 8 & 3];
        } else if (V && V->res[RES_FOOD] < 10 && turn % 14 == 0) em = EM_FOOD;
        else if (k->task == TASK_PLAY && turn % 13 == 0) em = EM_STAR;
        else if (k->mood > 80 && turn % 60 == 0) em = EM_SUN;
    }
    if (em >= 0) draw_emote(c, x, top - 2 * u, em, z >= 32 ? u * 3 / 4 < 1 ? 1 : u * 3 / 4 : 1);
}

static void collect(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy)
{
    int z = v->zoom;
    gNObj = 0;
    for (int i = 0; i < w->ncr; i++) {
        const FwCreature *k = &w->cr[i];
        int sx, sy;
        if (!k->kind || k->x < 0)
            continue;
        /* indoors, asleep */
        if (k->task == TASK_SLEEP && k->x == k->tx && k->y == k->ty && FW_IS_PERSON(k->kind) && fw_ctile(w, k->x, k->y)->building)
            continue;
        if (z >= 4 && !FW_IS_THING(k->kind)) {
            float fx = k->x + 0.5f, fy = k->y + 0.5f;
            if (k->x >= v->cam_x - 12 && k->y >= v->cam_y - 12 && k->x <= v->cam_x + v->w / z + 12 && k->y <= v->cam_y + v->h / z + 16) {
                const Mover *m = move_of(k);
                fx = m->x, fy = m->y;
            }
            to_screen(v, fx, fy, ox, oy, &sx, &sy);
        } else if (z >= 4 && (k->kind == K_SKIFF || k->kind == K_BOAT || k->kind == K_CARAVAN)) {
            const Mover *m = move_of(k);
            to_screen(v, m->x, m->y, ox, oy, &sx, &sy);
        } else {
            to_screen(v, k->x + 0.5f, k->y + 0.5f, ox, oy, &sx, &sy);
        }
        if (sx < c->x0 - 80 || sy < c->y0 - 40 || sx > c->x1 + 80 || sy > c->y1 + 200)
            continue;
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
    if (z >= FAR_OBJECTS && fw_sheets_init()) {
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
    if (z < FAR_OBJECTS)
        return;
    if (fw_sheets_init()) {
        { collect_hd(w, v, ox, oy); collect_massifs(w, v, ox, oy); }
        return;
    }
}

static uint32_t kingdom_colour(const FwKingdom *K);
/* they topple, lie there, and are gone */
static void draw_fallen(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy, uint32_t frame, int night)
{
    int z = v->zoom, u = z / 16 < 1 ? 1 : z / 16;
    if (z < 8) return;
    for (int i = 0; i < MAX_FALLEN; i++) {
        Fallen *f = &gFallen[i];
        Pose p = { 0, 0, 0, f->right, 0, 1, 1, 0, 0, 0 };
        int sx, sy, L[3], a;
        if (!f->c.kind) continue;
        f->t += gStep;
        if (f->t > 3.2f) {
            f->c.kind = 0;
            continue;
        }
        to_screen(v, f->x, f->y, ox, oy, &sx, &sy);
        if (sx < c->x0 - 40 || sy < c->y0 - 40 || sx > c->x1 + 40 || sy > c->y1 + 40) continue;
        if (!(FW_IS_PERSON(f->c.kind) ? person_sprite(w, &f->c, 0, frame, night, &gSt) : creature_sprite(&f->c, 0, frame, night, &gSt))) continue;
        stamp_shrink(&gSt, z);
        p.tilt = f->t < 0.3f ? -1.5708f * (f->t / 0.3f) * (f->t / 0.3f) : -1.5708f;
        stamp_pose(&gSt, &p);
        light_at((int)(f->x * 256), (int)(f->y * 256), L);
        a = f->t < 2.2f ? 255 : (int)(255 * (3.2f - f->t));
        blit(c, &gSt, sx, sy + z / 4, u, !f->right, L, 0x402020, f->t < 0.25f ? 0 : 60, f->t < 0.2f, a);
    }
}

/* a whirlwind: a leaning funnel, round (lit on its left), banded by what it has
   torn up, its edge ragged; dust boils at its foot and things fly about it */
static void draw_funnel(const Canvas *c, int sx, int sy, int z, int level, const int *L, uint32_t frame)
{
    int u = z >= 32 ? 3 : z >= 14 ? 2 : 1, hgt = (6 + level * 2) * z / u, foot = sy - z / 3;
    disc(c, sx, sy - z / 4, z * (3 + level) / 3, 0x0a0a10, 60, 0);
    for (int yy = 0; yy < hgt; yy++) {
        float up = (float)yy / (float)hgt, sway = sinf(up * 3.4f - (float)frame * 0.05f) * (float)z * (0.25f + up * 0.9f) + up * (float)z * 1.4f;
        float half = (float)z * (0.22f + up * up * (1.1f + (float)level * 0.42f) + up * 0.45f) / (float)u;
        int hw = (int)(half + 0.5f) + ((yy * 7 + (int)frame) % 5 == 0) + 1, a = up > 0.86f ? (int)((1 - up) / 0.14f * 235) : 235;
        for (int xx = -hw; xx <= hw; xx++) {
            float r = (float)xx / (float)(hw ? hw : 1), turn = asinf(r < -1 ? -1 : r > 1 ? 1 : r);
            int band = (int)((sinf(turn * 2 + up * 26 - (float)frame * 0.42f) + 0.6f * sinf(turn * 3 - up * 41 - (float)frame * 0.3f + 1)) * 26);
            int lit = 118 - (int)(r * 62) + band, edge = xx == -hw || xx == hw;
            uint32_t col = edge ? 0x2c2836 : mix(0x4e4a58, 0xe2dcd6, clampi(lit, 0, 256));
            col = litc(col, L);
            for (int q = 0; q < u; q++)
                for (int p = 0; p < u; p++) blend(c, sx + (int)sway + xx * u + p, foot - yy * u - q, col, edge ? a * 3 / 4 : a);
        }
    }
    for (int k = 0; k < 16; k++) {
        /* the skirt of dust, then what it carries */
        uint32_t h = hash2(k, level, 0x70b);
        float a = (float)(h & 255) * 0.0245f - (float)frame * 0.09f, r = (float)z * (0.5f + (float)(h >> 8 & 63) * 0.012f) * (1 + (float)level * 0.2f);
        disc(c, sx + (int)(cosf(a) * r), foot + (int)(sinf(a) * r * 0.35f) - (int)(h >> 14 & 3), z / 5 + 1, litc((h >> 16 & 1) ? 0xb8a88c : 0x94846c, L), 110, 0);
    }
    for (int k = 0; k < 9; k++) {
        uint32_t h = hash2(k, level, 0x70c);
        float up = (float)(((h & 255) + frame * (1 + k % 3)) % 256) / 256.0f, a = (float)(h >> 8 & 255) * 0.0245f - (float)frame * 0.13f;
        float r = (float)z * (0.6f + up * (1.4f + (float)level * 0.5f)), sway = sinf(up * 3.4f - (float)frame * 0.05f) * (float)z * (0.25f + up * 0.9f) + up * (float)z * 1.4f;
        static const uint32_t bits[4] = { 0x5a4028, 0x4a7a3a, 0xb0854a, 0x3a3440 };
        int x = sx + (int)(sway + cosf(a) * r), y = foot - (int)(up * (float)(hgt * u)) + (int)(sinf(a) * r * 0.3f), s = z / 9 + 1;
        fill(c, x - 1, y - 1, s + 2, s + 2, 0x1c1820);
        fill(c, x, y, s, s, litc(bits[h >> 16 & 3], L));
    }
}

/* a stone out of the sky, or a piece of the sun: its shadow gathers where it
   will strike, and it comes down slanting with a train of fire */
static void draw_falling(const Canvas *c, int sx, int sy, int z, const FwCreature *k, const int *L, uint32_t frame)
{
    int sun = k->kind == K_SUNFALL, up = k->carry * z * (sun ? 3 : 2), full = (sun ? 24 : 10) * z * (sun ? 3 : 2), gy = sy - z / 2;
    int mx = sx + up / 2, my = gy - up, r = sun ? z * 3 / 2 + 2 : z * (3 + k->level) / 5 + 2, reach = (sun ? 14 : 3 + k->level) * z;
    int near = full > 0 ? clampi(256 - up * 256 / full, 0, 256) : 0, rim = reach * (384 - near) / 384;
    (void)L;
    for (int j = -rim / 2; j <= rim / 2; j++) {
        int hw = (int)sqrtf((float)(rim * rim - 4 * j * j));
        for (int i = -hw; i <= hw; i++) blend(c, sx + i, gy + j, sun ? 0x401800 : 0x08060c, 30 + near * 80 / 256);
    }
    for (int q = 0; q < 40; q++) {
        /* the train: white at the head, then yellow, orange, soot */
        uint32_t h = hash2(q, (int)(frame / 2), 0x3e7);
        float t = (float)q / 40, wob = ((float)(h & 63) - 32) / 32 * (float)r * (0.25f + t * 0.8f);
        int x = mx + (int)(t * (float)r * 4.5f + wob), y = my - (int)(t * (float)r * 9) + (int)(wob * 0.4f), rad = (int)((float)r * (1.05f - t * 0.8f)) + 1;
        q = q < 39 ? q : 39;
        disc(c, x, y, rad, t < 0.12f ? 0xfff6c8 : t < 0.32f ? 0xffd050 : t < 0.6f ? (h & 64 ? 0xff8a28 : 0xe85018) : (h & 64 ? 0x6a3a34 : 0x3c3038), t < 0.6f ? 190 : (int)(170 - (t - 0.6f) * 360), t < 0.6f);
    }
    for (int j = -r; j <= r; j++)
        for (int i = -r; i <= r; i++) {
            int d = i * i + j * j, e = r * r;
            uint32_t col;
            if (d > e + (int)(hash2(i / 2, j / 2, 0x9a) % (uint32_t)(r * 2 + 1)) - r) continue;
            if (sun) col = d > e * 3 / 4 ? 0xffb030 : d > e / 2 ? 0xffe070 : 0xfffbe0;
            else {
                /* black rock, the fire in its cracks, its leading face white hot */
                int v = i - j, crack = abs(vnoise(i * 900 / r + (int)frame * 6, j * 900 / r, 0x5a) - 128);
                col = d > e * 4 / 5 ? 0x1c1418 : crack < 14 ? 0xffb040 : v < -r / 2 ? 0xff9a3c : v > r / 2 ? 0x37292c : 0x5a4440;
            }
            put(c, mx + i, my + j, col);
        }
}

/* what is worked out once for a thing before several cores draw it, each in
   its own strip of the picture: everything that is kept from frame to frame */
typedef struct {
    const Stamp *s;                 /* its picture, if that is kept */
    const FwSprite *sp;             /* or what a building's is made from */
    uint32_t roof, god, flag;
    Pose pose;
    int up, down;                   /* how far from its foot it may reach */
    uint8_t flip;
} Ready;
static Ready *gReadyObj;
static int gReadyCap;

/* buildings by day, in the size they are shown; the glow of a god's changes */
#define KEPT 256
static struct { const FwSprite *sp; uint32_t flag, used; int num; Stamp *st; } gHouse[KEPT];

static const Stamp *house_kept(const FwSprite *sp, uint32_t flag, uint32_t god, int night, uint32_t frame, int num)
{
    unsigned h = (unsigned)hash2((int)((uintptr_t)sp >> 4), (int)flag, 1) % KEPT;
    if (night > 64) return NULL;
    if (gHouse[h].st && gHouse[h].sp == sp && gHouse[h].flag == flag && gHouse[h].num == num) {
        gHouse[h].used = frame;
        return gHouse[h].st;
    }
    if (gHouse[h].st && gHouse[h].used == frame) return NULL;       /* another stands on its place in this picture */
    for (int y = 0; y < sp->h; y++)
        for (int x = 0; x < sp->w; x++) {
            uint32_t q = sp->px[(size_t)y * (size_t)sp->stride + x];
            if ((q >> 24) >= 128 && (q >> 16 & 255) == 1 && (q & 255) == 1) return NULL;
        }
    if (!gHouse[h].st && !(gHouse[h].st = calloc(1, sizeof(Stamp)))) return NULL;
    gHouse[h].sp = sp, gHouse[h].flag = flag, gHouse[h].num = num, gHouse[h].used = frame;
    sprite_stamp(gHouse[h].st, sp, flag, god, night, frame);
    stamp_shrink(gHouse[h].st, num);
    return gHouse[h].st;
}

static void make_ready(const FwWorld *w, const FwView *v, const Obj *o, Ready *R, uint32_t frame, int night)
{
    int z = v->zoom, u = z / 16 < 1 ? 1 : z / 16, num = z < 16 ? z : 16, flip = 0;
    static int folk;
    memset(R, 0, sizeof *R);
    R->up = R->down = 1 << 20;
    switch (o->type) {
    case OB_SPRITE: R->s = sprite_cached(o->spr); break;
    case OB_BUILDING: {
        int tx = o->idx & 0xffff, ty = o->idx >> 16 & 0x7fff;
        const FwTile *t = fw_ctile(w, tx, ty);
        R->roof = kRoofs[0], R->god = 0xffd040, R->flag = 0xc03030;
        if (t->village) {
            const FwVillage *vl = &w->vil[t->village - 1];
            R->roof = kRoofs[vl->race < FW_RACES ? vl->race : 0];
            if (vl->patron) R->god = fw_god_colour[(vl->patron - 1) % FW_MAX_GODS];
            if (vl->kingdom) {
                const FwKingdom *K = &w->kin[vl->kingdom - 1];
                R->flag = (uint32_t)(K->r << 16 | K->g << 8 | K->b);
                R->roof = mix(R->roof, R->flag, 60);
            }
        }
        R->sp = building_at(w, tx, ty, &flip);
        R->flip = (uint8_t)flip;
        if (R->sp) R->s = house_kept(R->sp, R->flag, R->god, night, frame, num);
        if (R->sp) R->up = R->down = (R->sp->h + 4) * num / 16 * u + 4;
        break;
    }
    case OB_CREATURE: {
        const FwCreature *k = &w->cr[o->idx];
        const Mover *m;
        if (z < 4 || k->kind == K_TORNADO || k->kind == K_METEOR || k->kind == K_SUNFALL) return;
        if (!folk) folk = fw_sprite_tallest("person_");
        m = move_of(k);
        R->pose = pose_of(w, k, m, frame);
        /* strokes throw chips */
        if (z >= 12 && FW_IS_PERSON(k->kind) && R->pose.frame == 4 && (frame + k->id) % 24 == 0 && gNP < MAX_PARTICLES - 100) {
            uint32_t col = k->job == JOB_WOODCUTTER ? 0xc89a60 : k->job == JOB_MINER ? 0xc8c4bc : k->job == JOB_SMITH ? 0xffc050 : 0xa08050;
            burst(k->job == JOB_SMITH ? PT_SPARK : PT_DUST, m->x + (R->pose.right ? 0.5f : -0.5f), m->y + 0.2f, 3, 0.04f, 0.12f, 16, col);
        }
        if (FW_IS_PERSON(k->kind) && !(k->traits & TR_GIANT) && k->id != w->pan.giant) R->up = R->down = ((folk + 8 + abs(R->pose.lift)) * num / 16 + 18) * u + z * 2;
        break;
    }
    }
    if (R->s) R->up = R->down = (R->s->fy - R->s->y0 > R->s->y1 - R->s->fy ? R->s->fy - R->s->y0 : R->s->y1 - R->s->fy) * u + 4;
}

typedef struct {
    const FwWorld *w;
    const FwView *v;
    Canvas c;
    uint32_t frame;
} Strip;

static void draw_strip(const FwWorld *w, const FwView *v, const Canvas *c, uint32_t frame);
static void *strip_main(void *arg)
{
    const Strip *s = arg;
    draw_strip(s->w, s->v, &s->c, s->frame);
    return NULL;
}

static void draw_objects(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy, uint32_t frame, int k)
{
    int z = v->zoom, night = 256 - gSky.day;
    pthread_t th[32];
    Strip strip[32];
    int started[32];
    if (gMaskN < v->w * v->h) {
        gMaskN = v->w * v->h;
        gMask = realloc(gMask, sizeof *gMask * (size_t)gMaskN);
        memset(gMask, 0, sizeof *gMask * (size_t)gMaskN);
        gMaskFrom = 0;
    }
    gFrameNow = frame;
    gZoomNow = z;
    move_all(w, frame);
    draw_fallen(w, v, c, ox, oy, frame, night);
    collect(w, v, c, ox, oy);
    qsort(gObj, (size_t)gNObj, sizeof *gObj, obj_cmp);
    if (gReadyCap < gNObj) {
        free(gReadyObj);
        gReadyCap = gNObj + gNObj / 2;
        gReadyObj = malloc(sizeof *gReadyObj * (size_t)gReadyCap);
        if (!gReadyObj) {
            gReadyCap = 0;
            return;
        }
    }
    for (int n = 0; n < gNObj; n++) make_ready(w, v, &gObj[n], &gReadyObj[n], frame, night);
    /* each core draws all of it, but only in its own strip, as many things to one as to another */
    if (gNObj < 60) k = 1;
    for (int i = 0; i < k; i++) {
        strip[i] = (Strip){ w, v, *c, frame };
        if (i) strip[i].c.y0 = clampi(gObj[gNObj * i / k].y - z / 2, strip[i - 1].c.y0, c->y1), strip[i - 1].c.y1 = strip[i].c.y0;
    }
    for (int i = 0; i < k; i++) {
        started[i] = i < k - 1 && pthread_create(&th[i], NULL, strip_main, &strip[i]) == 0;
        if (!started[i]) strip_main(&strip[i]);
    }
    for (int i = 0; i < k - 1; i++)
        if (started[i]) pthread_join(th[i], NULL);
    gMaskFrom += (uint32_t)gNObj + 1;
}

static void draw_strip(const FwWorld *w, const FwView *v, const Canvas *c, uint32_t frame)
{
    int z = v->zoom, ub = z / 6 < 1 ? 1 : z / 6, night = 256 - gSky.day;
    if (c->y0 >= c->y1) return;
    for (int n = 0; n < gNObj; n++) {
        const Obj *o = &gObj[n];
        const Ready *R = &gReadyObj[n];
        const Stamp *s = &gSt;
        int L[3], tx, ty, u = ub, flip = 0, lift = 0, shift = 0, tint_t = 0, alpha = 255, flash = 0;
        uint32_t tint = 0;
        const FwCreature *k = NULL;
        if (o->y + R->down < c->y0 || o->y - R->up >= c->y1) continue;
        gSerial = gMaskFrom + (uint32_t)n;
        if (o->type == OB_CREATURE) {
            k = &w->cr[o->idx];
            tx = k->x;
            ty = k->y;
        } else {
            tx = o->idx & 0xffff;
            ty = o->idx >> 16 & 0x7fff;
        }
        if (o->type == OB_MASSIF) {
            light_at(tx * 256 + 128, ty * 256 + 128, L);
            spr_snow = gSnow;
            spr_draw(c, o->spr, o->x - o->spr->fx * z / 16, o->y - o->spr->fy * z / 16, z, 16, 0, 0, L, 255);
            spr_snow = 0;
            continue;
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
        if (k && z >= 4 && k->kind != K_TORNADO && k->kind != K_METEOR && k->kind != K_SUNFALL) {
            const Mover *m = move_of(k);
            light_at((int)(m->x * 256), (int)(m->y * 256), L);
        } else {
            light_at(tx * 256 + 128, ty * 256 + 128, L);
        }
        switch (o->type) {
        case OB_SPRITE:
            s = R->s;
            if (!s)
                continue;
            u = z / 16 < 1 ? 1 : z / 16;
            flip = (int)(hash2(o->idx, 0, 0xf11) & 1) && o->spr->w < 32;
            break;
        case OB_BUILDING: {
            const FwTile *t = fw_ctile(w, tx, ty);
            flip = R->flip;
            if (R->sp) {
                if (R->s) s = R->s;
                else {
                    sprite_stamp(&gSt, R->sp, R->flag, R->god, night, frame + (uint32_t)(tx * 7 + ty * 3));
                    stamp_shrink(&gSt, z);
                }
                u = z / 16 < 1 ? 1 : z / 16;
            } else {
                art_building(&gSt, o->var, R->roof, R->god, R->flag, frame + (uint32_t)(tx * 7 + ty * 3), night);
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
                draw_funnel(c, sx, sy, z, k->level, L, frame);
                continue;
            }
            if (k->kind == K_METEOR || k->kind == K_SUNFALL) {
                draw_falling(c, sx, sy, z, k, L, frame);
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
            {
                Pose p = R->pose;
                int got;
                u = z / 16 < 1 ? 1 : z / 16;
                if (k->kind == K_BOAT || k->kind == K_SKIFF) {
                    uint32_t team = 0xc03030;
                    int kg = k->kind == K_SKIFF && k->village ? w->vil[k->village - 1].kingdom : k->kingdom;
                    const FwSprite *sp;
                    if (kg && kg <= FW_MAX_KINGDOMS && w->kin[kg - 1].alive) team = kingdom_colour(&w->kin[kg - 1]);
                    sp = fw_spritef(k->kind == K_BOAT ? (kg && kg <= FW_MAX_KINGDOMS && w->kin[kg - 1].villages >= 4 ? "ship" : "boat") : k->task == TASK_WORK ? "skiff_fish" : "skiff", (int)(frame / 14 + k->id) & 1);
                    if (!sp) continue;
                    sprite_stamp(&gSt, sp, team, 0, night, frame);
                    got = 1;
                    lift = -(tri((int)frame * 9 + (int)k->id * 50) / 128);
                } else if (FW_IS_PERSON(k->kind)) {
                    got = person_sprite(w, k, p.frame, frame, night, &gSt);
                } else {
                    got = creature_sprite(k, p.frame, frame, night, &gSt);
                }
                if (!got)
                    continue;
                if (p.sunk) stamp_sink(&gSt, p.sunk);
                stamp_shrink(&gSt, z);
                if (z >= 8 && k->kind != K_BOAT && k->kind != K_SKIFF && k->kind != K_FISH && k->kind != K_SERPENT && k->kind != K_CARAVAN) {
                    stamp_pose(&gSt, &p);
                    shift = (int)(p.shift * (float)(z < 16 ? z : 16) / 16) * (p.right ? 1 : -1);
                }
                if (k->kind != K_BOAT && k->kind != K_SKIFF) lift = p.lift * (z < 16 ? z : 16) / 16;
                if ((k->traits & TR_GIANT) && !FW_IS_PERSON(k->kind)) u *= 2;
                else if ((k->traits & TR_GIANT) && u >= 2) u += u / 2;
                if (FW_FLIES(k->kind)) lift = (4 + tri((int)frame * 16 + (int)k->id * 40) / 64) * (z < 16 ? z : 16) / 16 + 1;
                if (k->kind == K_WRAITH) alpha = 170;
                if (k->kind == K_FISH || k->kind == K_SERPENT || k->kind == K_SANDWORM) alpha = 210;
                gFlip = !p.right;
                gPose = p;
            }
            flip = gFlip;
            if (k->strain) tint = 0x70c040, tint_t = 24;               /* pale and greenish, but their own clothes */
            if (k->traits & TR_MAD) tint = FW_IS_ANIMAL(k->kind) ? 0x1c0c28 : 0xb040c0, tint_t = FW_IS_ANIMAL(k->kind) ? 170 : 70;
            if (k->flags & CF_DEAD) tint = 0xb8dcff, tint_t = 170, alpha = 150 + tri((int)frame * 4) / 6;   /* the honoured dead */
            if (k->id == w->pan.giant) u *= 3, tint = 0x5a7a40, tint_t = 60;                          /* moss on its shoulders */
            flash = k->hurt > 4 && !k->strain;       /* a blow, not a fever */
            break;
        }
        }
        if (s->x1 < 0)
            continue;
        /* the ground under a hop: the shadow stays, the body leaves it */
        if (o->type == OB_CREATURE && !gPose.sunk && k->kind != K_FISH && k->kind != K_SERPENT && k->kind != K_BOAT && k->kind != K_SKIFF) {
            int half = clampi((s->x1 - s->x0 + 1) * u * 3 / 8, 1, 40), hh = half / 3 + 1;
            for (int yy = -hh; yy <= hh; yy++)
                for (int xx = -half; xx <= half; xx++)
                    if (xx * xx * hh * hh + yy * yy * half * half <= half * half * hh * hh) blend(c, o->x + xx, o->y + yy, 0x101408, 84);
        }
        if (o->type != OB_CREATURE || (k->kind != K_FISH && k->kind != K_SERPENT && !gPose.sunk))
            cast(c, v, s, o->x, o->y, u, flip, lift > 0 ? lift : 0);
        gSnowy = o->type == OB_CREATURE ? 0 : gSnow;
        gGrey = v->overlay != OV_NONE;
        blit(c, s, o->x + shift * u, o->y - lift * u, u, flip, L, tint, tint_t, flash, alpha);
        gSnowy = 0;
        gGrey = 0;
        if (k && z >= 12 && !FW_IS_THING(k->kind) && move_of(k)->lunge >= 0 && move_of(k)->lunge < 0.2f) {
            /* the stroke itself, a white arc before the one who strikes */
            float q = move_of(k)->lunge / 0.2f;
            int dir = flip ? -1 : 1;
            for (int a = 0; a < 14; a++) {
                float an = -1.5f + q * 1.9f - (float)a * 0.09f;
                int ax = o->x + dir * (int)((9 + 7 * cosf(an)) * (float)u), ay = o->y - lift * u - (int)((9 - 11 * sinf(an)) * (float)u);
                for (int yy = 0; yy < 2 * u; yy++)
                    for (int xx = 0; xx < 2 * u; xx++) blend(c, ax + xx, ay + yy, 0xffffff, 235 - a * 15);
            }
        }
        if (k && o->y >= c->y0 && o->y < c->y1) gTop[k->id & 4095].id = k->id, gTop[k->id & 4095].up = lift * u + (s->fy - s->y0) * u;
        if (k && z >= 8 && !FW_IS_THING(k->kind)) draw_doings(w, c, k, o->x, o->y, o->y - lift * u - (s->fy - s->y0) * u, z, L);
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
            /* a swallow-tailed banner in art pixels: outlined, its folds running
               from the pole to the tips and lit as they turn */
            int u = clampi(z / 16, 1, 8), fw = z < 8 ? 6 : 12, fh = z < 8 ? 5 : 8, pole = z < 8 ? 6 + z * 2 : 26 * u;
            int px = sx, top = sy - pole;
            fill(c, px - u, top - u, 3 * u, pole + u, HD_OUTLINE);
            fill(c, px, top, u, pole, 0x9a6a3c);
            fill(c, px - u, top - 2 * u, 3 * u, 2 * u, 0xf0c848);
            for (int xx = 0; xx <= fw; xx++) {
                int ph = (int)frame * 10 - xx * 34;
                int wave = xx * (tri(ph) - 128) / (fw * 80), lit = (tri(ph + 60) - 128) / 6;
                int notch = xx > fw - fh / 2 ? xx - (fw - fh / 2) : 0;       /* the cut between its tails */
                for (int yy = -1; yy <= fh; yy++) {
                    int in = xx < fw && yy >= 0 && yy < fh && !(notch && abs(2 * yy - fh + 1) < 2 * notch - 1);
                    int rim = !in && (yy < 0 || yy >= fh || xx == fw || abs(2 * yy - fh + 1) < 2 * notch + 1);
                    uint32_t col = c1;
                    if (!in && !(rim && (yy < 0 || yy >= fh || abs(2 * yy - fh + 1) >= 2 * notch - 3)))
                        continue;
                    switch (K->flag) {
                    case 1: col = yy < fh / 2 ? c1 : c2; break;
                    case 2: col = xx < fw / 2 ? c1 : c2; break;
                    case 3: col = (xx / 2 + yy / 2) % 2 ? c1 : c2; break;
                    case 4: col = yy / 2 == fh / 4 || xx / 2 == fw / 6 ? c2 : c1; break;
                    case 5: col = abs(xx - fw / 3) + abs(yy - fh / 2) < fh / 2 ? c2 : c1; break;
                    case 6: col = yy / 2 % 2 ? c2 : c1; break;
                    case 7: col = abs(xx * fh - yy * fw) < fw || abs((fw - 1 - xx) * fh - yy * fw) < fw ? c2 : c1; break;
                    }
                    fill(c, px + 2 * u + xx * u, top + (yy + wave) * u, u, u, in ? shade(col, lit) : HD_OUTLINE);
                }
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
        case PT_PILLAR: {
            /* light comes down in a column, widens, and thins away */
            float t = 1.0f - p->life / p->max, open = t < 0.25f ? t * 4 : 1;
            int hw = (int)((float)(p->size + 1) * (float)z * 0.62f * open) + 1, hh = z * 15, k = (int)((t < 0.25f ? 1 : (1 - t) / 0.75f) * 150);
            for (int i = -hw; i <= hw; i++) {
                int e = 256 - abs(i) * 256 / (hw + 1), ray = (int)(hash2(i / (z / 8 + 1), p->size, 0x11e) & 63) + 192, foot = (int)((float)z * 0.35f * sqrtf((float)(e * (512 - e))) / 256);
                for (int j = 0; j < hh + foot; j++)
                    glow(c, sx + i, sy + foot - j, p->col, k * (e > 60 ? 256 : e * 4) / 256 * ray / 256 * (hh + foot - j) / (hh + foot));
            }
            ring(c, sx, sy, hw + (int)(t * (float)z), 1 + z / 8, 0xfff6d0, k);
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
    int ox = 0, oy = 0, fresh = 0;
    if (gShake > 0.5f) {
        ox = (int)((frand() - 0.5f) * gShake);
        oy = (int)((frand() - 0.5f) * gShake);
    }
    if (!gLatOk)
        lattice_init();
    fwr_colours(w);
    {
        /* a few seconds for it to fall, a few to melt */
        static const FwWorld *seen;
        static uint64_t seed;
        static uint32_t at;
        int want = w->era == ERA_FROST ? 256 : 0;
        if (seen != w || seed != w->seed) gSnow = want, seen = w, seed = w->seed;
        else if (frame != at) gSnow += want > gSnow ? 2 : want < gSnow ? -2 : 0;
        at = frame;
    }
    gTellGod = v->god % FW_MAX_GODS;
    compute_sky(w, v);
    compute_light(w, v);
    soften_view(w, v, frame);
    gHdOn = v->zoom >= 5 && v->w / v->zoom < GT_W - 4 && v->h / v->zoom < GT_H - 4;
    if (gHdOn && !gGround) gGround = calloc((size_t)GT_W * GT_H, sizeof *gGround);
    gHdOn = gHdOn && gGround;
    gHdSlow = v->zoom >= 32 ? 4 : v->zoom >= 16 ? 6 : v->zoom >= 8 ? 14 : 30;
    if (gHdOn) {
        gHdWorld = w;
        gParts = k;
        gGroundUntil = now_ms() + (gGroundSeed != w->seed && fw_render_patience < 260 ? 260 : fw_render_patience);      /* a new world: most of it at once */
        if (gGroundSeed != w->seed)
            for (int i = 0; i < GT_W * GT_H; i++) gGround[i].key = 0, gGround[i].x = -1;
        gGroundSeed = w->seed;
        for (int i = 0; i < k; i++) {
            bands[i] = (Band){ w, v, px, stride, i, 0, ox, oy, frame };
            started[i] = i < k - 1 && pthread_create(&th[i], NULL, ground_main, &bands[i]) == 0;
            if (!started[i]) ground_main(&bands[i]);
        }
        for (int i = 0; i < k - 1; i++)
            if (started[i]) pthread_join(th[i], NULL);
    }
    gFarOn = !gHdOn;
    if (!v->backdrop || gFarOn) {
        fresh = gFarSeed != w->seed;
        if (gFarN < w->w * w->h || gFarSeed != w->seed) {
            if (gFarN < w->w * w->h) free(gFar), gFarN = w->w * w->h, gFar = malloc(sizeof *gFar * (size_t)gFarN);
            if (gFar) memset(gFar, 0, sizeof *gFar * (size_t)gFarN);
            else gFarN = 0;
            gFarSeed = w->seed;
            gFarNext = 0;
        }
        gFarOn = gFarOn && gFar != NULL;
        if (!gFarOn && gFar && gFarNext < w->w * w->h) {
            /* zoomed in: the land as seen from afar is painted meanwhile, a few
               thousandths of a second a frame, from here outwards */
            int64_t until = now_ms() + 5;
            int cx = v->cam_x + v->w / v->zoom / 2, cy = v->cam_y + v->h / v->zoom / 2;
            gHdWorld = w;
            gParts = 1;
            for (int n = 0; gFarNext < w->w * w->h; gFarNext++) {
                /* rows and columns taken from the middle to both sides */
                int i = gFarNext % w->w, j = gFarNext / w->w;
                int tx = (cx + (i & 1 ? (i + 1) / 2 : -i / 2) + 2 * w->w) % w->w, ty = (cy + (j & 1 ? (j + 1) / 2 : -j / 2) + 2 * w->h) % w->h;
                FarTile *f = &gFar[ty * w->w + tx];
                if (f->key > ROUGH) continue;
                if ((++n & 7) == 0 && now_ms() > until) break;
                far_bake(w, tx, ty, f, land_key(w, tx, ty));
            }
        }
    }
    if (gFarOn) {
        gHdWorld = w;
        gParts = k;
        gFarUntil = now_ms() + (fresh ? 260 : fw_render_patience);           /* a new world: most of it at once */
        for (int i = 0; i < B_COUNT; i++) far_tree(i);
        for (int i = 0; i < k; i++) {
            bands[i] = (Band){ w, v, px, stride, i, 0, ox, oy, frame };
            started[i] = i < k - 1 && pthread_create(&th[i], NULL, far_main, &bands[i]) == 0;
            if (!started[i]) far_main(&bands[i]);
        }
        for (int i = 0; i < k - 1; i++)
            if (started[i]) pthread_join(th[i], NULL);
    }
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
    draw_objects(w, v, &c, ox, oy, frame, k);
    draw_villages(w, v, &c, ox, oy, frame);
    pv_over_map(w, v, &c, ox, oy, frame);
    draw_names(w, v, &c, ox, oy, frame);
    draw_particles(v, &c, ox, oy);
    pv_pointer(w, v, &c, ox, oy);
    step_particles();

    if (gFlash > 0)
        for (int sy = 0; sy < v->h; sy++)
            for (int sx = 0; sx < v->w; sx++)
                glow(&c, v->x + sx, v->y + sy, 0xffffff, (int)(gFlash * 255));
    if (!v->backdrop) {
        if (v->minimap)
            draw_minimap(w, v, &c, frame);
        if (!v->dated) draw_era(w, v, &c);
        draw_toasts(v, &c);
        pv_hud(w, v, &c, frame);
        if (v->card) tray_card(w, v, &c, v->card - 1, v->card_x, v->card_y, frame);
    }
}

/* ------------------------------------------------------------------ icons */

/* a sprite fitted into a square */
static void icon_sprite(const Canvas *c, const FwSprite *sp, int x, int y, int size, const int *L)
{
    static Stamp st;
    int big, ht;
    (void)L;
    sprite_stamp(&st, sp, 0xc83c32, 0xffd040, 0, 0);
    if (st.x1 < 0) return;
    big = st.x1 - st.x0 + 1 > st.y1 - st.y0 + 1 ? st.x1 - st.x0 + 1 : st.y1 - st.y0 + 1;
    if (big > size) stamp_shrink(&st, size * 16 / big);
    ht = st.y1 - st.y0 + 1;
    blit(c, &st, x + size / 2 - (st.x0 + st.x1 + 1) / 2 + st.fx, y + size / 2 + ht / 2 - (st.y1 - st.fy), 1, 0, NULL, 0, 0, 0, 255);
}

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
    int kind = power >= P_FOLK && power <= P_SQUIRREL ? K_FOLK + (power - P_FOLK) :
               power >= P_SKELETON && power <= P_PHOENIX ? K_SKELETON + (power - P_SKELETON) : 0;
    if (power < 0 || power >= P_COUNT)
        return;
    if (power >= P_SEED_TEMPERATE && power <= P_SEED_CORAL) {
        /* a seed: a disc of the biome's land, with a sprout */
        int b = power - P_SEED_TEMPERATE;
        char nm[32];
        const FwSprite *sp;
        disc(&c, x + 12, y + 17, 9, hd_grass(b, 0), 255, 0);
        disc(&c, x + 12, y + 16, 8, hd_grass(b, 2), 255, 0);
        snprintf(nm, sizeof nm, "tree_%s", kBiomeNames[b % B_COUNT]);
        sp = fw_spritef(nm, 0);
        if (sp) icon_sprite(&c, sp, x, y, 24, NULL);
        return;
    }
    if (kind) {
        static Stamp st;
        FwCreature cr;
        int u, wd, ht;
        if (fw_sheets_init()) {
            /* the same art as on the map */
            memset(&cr, 0, sizeof cr);
            cr.kind = (uint8_t)kind, cr.age = 20, cr.dir = 1, cr.id = 7;
            if (FW_IS_PERSON(kind) ? person_sprite(NULL, &cr, 0, 0, 0, &st) : creature_sprite(&cr, 0, 0, 0, &st)) {
                int big = st.x1 - st.x0 + 1 > st.y1 - st.y0 + 1 ? st.x1 - st.x0 + 1 : st.y1 - st.y0 + 1;
                if (big > 24) stamp_shrink(&st, 24 * 16 / big);
                wd = st.x1 - st.x0 + 1, ht = st.y1 - st.y0 + 1;
                blit(&c, &st, x + 12 - (st.x0 + st.x1 + 1) / 2 + st.fx, y + 12 + ht / 2 - (st.y1 - st.fy), 1, 0, NULL, 0, 0, 0, 255);
                (void)wd;
                return;
            }
        }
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
    if (p <= P_SEED_CORAL) return TAB_LAND;
    if (p == P_PLAGUE || (p >= P_BLESS && p <= P_DISCORD)) return TAB_LIFE;
    if (p <= P_SUNFALL) return TAB_WEATHER;
    if (p == P_WOLF || p == P_BEAR || p == P_FOX || p == P_BOAR || p == P_CRAB || p == P_FISH || p == P_EAGLE ||
        p == P_SQUIRREL)
        return TAB_WILDS;
    if (p <= P_SQUIRREL) return TAB_CREATURES;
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

static int gRows = 4;            /* rows of powers in the tab that is shown */
static int brushes_y(void)
{
    return GRID_Y + gRows * (FW_BUTTON + 2) + 4;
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
    {
        int list[P_COUNT], n = pal->tab == TAB_PANTHEON ? 16 : tab_powers(pal->tab, list);
        gRows = n > 16 ? (n + 3) / 4 : 4;
    }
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
    {
        int list[P_COUNT], n = pal->tab == TAB_PANTHEON ? 16 : tab_powers(pal->tab, list);
        gRows = n > 16 ? (n + 3) / 4 : 4;
    }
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
                               : "Use a family of powers to master it; then Grace (yellow) or Dread (red) evolves it. One of each pair, for good.",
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
                if (!chosen && !free_all) {
                    char cost[8];
                    snprintf(cost, sizeof cost, "%d", fw_evolution_cost[t]);
                    text_c(&c, x + EVO_CARD_W - 11 - fw_text_width(cost), cy + 11, cost, kind == 'g' ? 0x806000 : 0x902020);
                }
            }
    }
    /* what the card under the mouse does */
    fill(&c, 8, FW_EVO_H - 46, FW_EVO_W - 16, 1, 0x888888);
    if (hf >= 0 && hf < FAM_COUNT && ht >= 1 && ht <= 3 && hb >= 0 && hb <= 1) {
        static const char *const why[] = { "", "Needs more mastery: use these powers more.", "Not enough yet.",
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
                  "Peoples lean towards the powers they love: Folk and Merfolk to Life and rain, Sylvans, Orcs and Skyborn to Storm, "
                  "Stoutkin and Ogres to Earth, Grimlings to Fire. Kindness earns Grace; wrath earns Dread.",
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
        else if (k->flags & CF_PROPHET) snprintf(v, sizeof v, "Prophet of %s", look.god && k->creed ? fw_deity_name(w, w->creed[k->creed - 1].god - 1) : "a god");
        else if (k->flags & CF_OUTLAW) snprintf(v, sizeof v, "Outlaw");
        else if (k->flags & CF_MISSION) snprintf(v, sizeof v, "Missionary");
        else if (FW_IS_PERSON(k->kind) && k->age < 6) snprintf(v, sizeof v, "Child");
        else if (k->job) caps(v, sizeof v, fw_job_names[k->job]);
        if (k->flags & CF_HERO) snprintf(v + strlen(v), sizeof v - strlen(v), "%s", v[0] ? ", a hero" : "A hero");
        if (v[0]) text_c(&c, 118, 40, v, 0x000080);
        if (FW_IS_PERSON(k->kind)) {
            caps(v, sizeof v, kTemper[temper_of(k)]);
            snprintf(v + strlen(v), sizeof v - strlen(v), k->kills ? "; level %u, %u kill%s" : "; level %u", k->level, k->kills, k->kills == 1 ? "" : "s");
        } else {
            snprintf(v, sizeof v, "Level %u, %u kill%s", k->level, k->kills, k->kills == 1 ? "" : "s");
        }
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
            snprintf(line, sizeof line, "%s, %u kill%s", I->name, I->kills, I->kills == 1 ? "" : "s");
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
            snprintf(line, sizeof line, "%s%s%s", C->name, C->god ? ", of " : "", C->god ? fw_deity_name(w, C->god - 1) : "");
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
        snprintf(v, sizeof v, "%u %s in %u homes%s", V->pop, fw_race_plural[V->race < FW_RACES ? V->race : 0], V->houses,
                 V->capital ? ", a capital" : "");
        text_c(&c, 42, 25, v, 0x303030);
        /* its buildings, drawn */
        well(&c, 10, 38, FW_INSPECT_W - 20, 54, 0x88b060);
        by = 63;
        for (int b = BL_HUT; b < BL_COUNT; b++) {
            uint32_t gc = V->patron ? fw_god_colour[(V->patron - 1) % FW_MAX_GODS] : 0xffd040;
            uint32_t flag = V->kingdom ? kingdom_colour(&w->kin[V->kingdom - 1]) : 0xc03030;
            const char *nm;
            const FwSprite *sp;
            if (b == BL_RUIN || b == BL_TUMOR || b == BL_WALL || b >= 32 || !(V->buildings >> b & 1) || !(nm = building_sprite(b, V->race)) || !(sp = fw_sprite(nm)))
                continue;
            sprite_stamp(&st, sp, flag, gc, 0, frame);
            stamp_shrink(&st, 9);
            if (bx + (st.x1 - st.x0) + 2 > FW_INSPECT_W - 14) bx = 14, by += 24;
            if (by > 90) break;
            blit(&c, &st, bx + (st.fx - st.x0) + 2, by, 1, 0, NULL, 0, 0, 0, 255);
            bx += st.x1 - st.x0 + 3;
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
            text_c(&c, 226, y, fw_deity_name(w, V->patron - 1), 0x303030);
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
        if (s->index >= 0 && s->index < FW_SAINTS && w->pan.saint[s->index].domain && w->pan.saint[s->index].domain < ST_COUNT) {
            snprintf(v, sizeof v, "%s, %s", w->pan.saint[s->index].name, fw_saint_names[w->pan.saint[s->index].domain]);
            y += row_text(&c, 12, y, "Saint", v, 0x806000);
        }
        if (y < FW_INSPECT_H - 60) text_wrap(&c, 12, y + 4, FW_INSPECT_W - 24, fw_races[V->race % FW_RACES].ways, 0x505050);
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
        snprintf(v, sizeof v, "The %s, %u people in %u town%s", fw_race_plural[K->race < FW_RACES ? K->race : 0], K->pop, K->villages, K->villages == 1 ? "" : "s");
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
    case EV_WORLD_WON: case EV_GODS_PACT: case EV_GODS_BREAK: case EV_GODS_GIFT: case EV_LAST_ACT: case EV_ASCENDING: case EV_MATCH_END:
    case EV_NIGHTFALL: case EV_NIGHT_END: case EV_TRIAL:
    case EV_OMEN: case EV_TAKEN: case EV_SEAL: case EV_REMEMBER: case EV_SAINT: case EV_JOINT: case EV_GIANT_LIES: case EV_WONDER: case EV_WING: case EV_HERALD:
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
    case EV_TAKEN: case EV_HERALD: return 0xa040e0;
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
        if (e->type == EV_PRAYER) {
            /* one's own towns', and not one upon another */
            static double last;
            if (!e->a || e->a > FW_MAX_VILLAGES || w->vil[e->a - 1].patron != gTellGod + 1 || wall() - last < 12) continue;
            last = wall();
        } else if (!worth_telling(e))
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
                uint32_t col = mix(0x46424c, 0x29262e, yy * 256 / ht);
                if (xx == 0 || yy == 0 || xx == wd - 1 || yy == ht - 1) col = 0x141216;
                else if (xx == 1 || yy == 1) col = 0xb48c44;
                else if (xx == wd - 2 || yy == ht - 2) col = 0x6e5428;
                else if (xx < 5) col = gToast[i].col;
                blend(c, x + xx, y + yy, col, a * 236 / 255);
            }
        /* the warning triangle, in the event's colour */
        for (int yy = 0; yy < 12; yy++)
            for (int xx = -yy / 2; xx <= yy / 2; xx++)
                blend(c, x + 16 + xx, y + 6 + yy, yy == 11 || abs(xx) == yy / 2 ? 0x000000 : gToast[i].col, a);
        blend(c, x + 16, y + 10, 0x000000, a);
        blend(c, x + 16, y + 11, 0x000000, a);
        blend(c, x + 16, y + 12, 0x000000, a);
        blend(c, x + 16, y + 15, 0x000000, a);
        snprintf(s, sizeof s, "%.139s", gToast[i].text);
        if (fw_text_width(s) > wd - 36) {
            size_t n = strlen(s);
            while (n > 4 && fw_text_width(s) > wd - 36) s[--n] = 0, memcpy(s + n - 3, "...", 3);
        }
        if (a > 128) text_sh(c, x + 28, y + 9, s, 0xeee4c8);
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
/* the sign each god is known by: with roofs in the kingdom's colour, a
   god's towns are told by this, on a shield before their name and on the
   banner at the hall */
static const char *const kEmblem[D_COUNT][7] = {
    [D_MAREN] = { ".......", "..##...", ".#..#..", "#....#.", "..##..#", ".#..#..", "#....##" },     /* a wave */
    [D_VORR] = { "...##..", "..##...", ".##....", ".#####.", "...##..", "..##...", ".##...." },      /* lightning */
    [D_BRANNOC] = { ".#####.", ".#####.", ".#####.", "...#...", "...#...", "...#...", "...#..." },   /* a hammer */
    [D_YSOLDE] = { "...#...", "..###..", ".##.##.", ".##.##.", ".##.##.", "..#.#..", "...#..." },    /* a leaf */
    [D_KAZMAR] = { "...#...", "..##...", "..###..", ".####..", ".##.##.", ".#...#.", "..###.." },    /* a flame */
    [D_OMBRINE] = { "..###..", ".##....", "##.....", "##.....", "##.....", ".##..#.", "..###.." },   /* a crescent */
    [D_SOLENNE] = { "#..#..#", ".#.#.#.", "..###..", "#######", "..###..", ".#.#.#.", "#..#..#" },   /* a sun */
    [D_PIM] = { "#.....#", "##...##", "#######", "#.###.#", "#######", ".##.##.", "...#..." },       /* a fox */
};

static void emblem(const Canvas *c, int x, int y, const FwWorld *w, int god, int s)
{
    int d = w->pan.god[god].deity;
    uint32_t col = fw_god_colour[god % FW_MAX_GODS];
    if (d <= D_NONE || d >= D_ALL) return;
    for (int yy = -2; yy <= 9; yy++) {
        int in = yy > 5 ? yy - 5 : 0;
        fill(c, x + (in - 3) * s, y + yy * s, (13 - 2 * in) * s, s, 0x2c2018);
        if (yy > -2 && yy < 9) fill(c, x + (in - 2) * s, y + yy * s, (11 - 2 * in) * s, s, shade(col, yy < 2 ? 14 : -22));
    }
    for (int yy = 0; yy < 7; yy++)
        for (int xx = 0; xx < 7; xx++)
            if (kEmblem[d][yy][xx] == '#') fill(c, x + xx * s, y + yy * s, s, s, 0xfffaf0);
}

/* room for a name: what is already written there is not written over */
static struct { int16_t x, y, w, h; } gTaken[192];
static int gNTaken;
static int name_room(int x, int y, int w, int h)
{
    for (int i = 0; i < gNTaken; i++)
        if (x < gTaken[i].x + gTaken[i].w && gTaken[i].x < x + w && y < gTaken[i].y + gTaken[i].h && gTaken[i].y < y + h) return 0;
    return 1;
}
static void name_take(int x, int y, int w, int h)
{
    if (gNTaken < 192) gTaken[gNTaken].x = (int16_t)x, gTaken[gNTaken].y = (int16_t)y, gTaken[gNTaken].w = (int16_t)w, gTaken[gNTaken++].h = (int16_t)h;
}

static void draw_names(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy, uint32_t frame)
{
    int z = v->zoom;
    gNPlate = 0;
    gNTaken = 0;
    if (v->no_names || v->overlay == OV_PLAGUE)
        return;
    if (z >= 3)
        for (int i = 0; i < FW_MAX_VILLAGES; i++) {
            const FwVillage *V = &w->vil[i];
            int sx, sy, tw, x0, y0;
            if (!V->alive || (z < 8 && V->pop < 30 && !V->capital) || (z < 5 && !V->capital))
                continue;
            to_screen(v, V->cx + 0.5f, V->cy + 0.5f, ox, oy, &sx, &sy);
            sy += z >= 12 ? z * 3 : z + 6;          /* below the square, not over it */
            {
                /* a plate of dark stone rimmed with brass: whose (the god's
                   shield, or the kingdom's banner), the name, how many live there */
                char num[8];
                const FwKingdom *K = V->kingdom ? &w->kin[V->kingdom - 1] : NULL;
                int god = V->patron && w->pan.god[V->patron - 1].joined, nw, wide, over = v->card == i + 1, lit = K && v->lit == V->kingdom;
                snprintf(num, sizeof num, "%d", V->pop);
                tw = fw_text_width(V->name), nw = fw_text_width(num);
                wide = 17 + tw + 5 + nw + 7;
                x0 = sx - wide / 2, y0 = sy;
                if (x0 < c->x0 - wide || x0 > c->x1 || y0 < c->y0 - 20 || y0 > c->y1) continue;
                for (int k = 0; k < 3 && !name_room(x0, y0, wide, 15); k++) y0 += 16;
                name_take(x0, y0, wide, 15);
                for (int yy = 0; yy < 15; yy++)
                    for (int xx = 0; xx < wide; xx++) {
                        int rim = xx == 0 || yy == 0 || xx == wide - 1 || yy == 14, num_at = xx >= wide - nw - 8;
                        uint32_t col = rim ? (over || lit ? 0xffe9a0 : V->capital ? 0xe0bc60 : 0x9a7a40) : yy == 1 ? 0x5a5560 : num_at ? 0x242127 : mix(0x46424c, 0x2e2b33, yy * 17);
                        if ((xx == 0 || xx == wide - 1) && (yy == 0 || yy == 14)) continue;
                        blend(c, x0 + xx, y0 + yy, col, rim ? 256 : 235);
                    }
                if (god) emblem(c, x0 + 4, y0 + 4, w, V->patron - 1, 1);
                else if (K) banner(c, x0 + 3, y0 + 4, 11, 8, K, frame);
                text_c(c, x0 + 18, y0 + 5, V->name, 0x141216);
                text_c(c, x0 + 17, y0 + 4, V->name, V->capital ? 0xffdf80 : 0xf2ead2);
                text_c(c, x0 + wide - nw - 4, y0 + 4, num, 0xb8ac90);
                if (gNPlate < MAX_PLATES) gPlate[gNPlate][0] = x0, gPlate[gNPlate][1] = y0, gPlate[gNPlate][2] = wide, gPlate[gNPlate++][3] = i + 1;
            }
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
        if (z >= 4 && !FW_IS_THING(k->kind) && k->x >= v->cam_x - 12 && k->y >= v->cam_y - 12 && k->x <= v->cam_x + v->w / z + 12 && k->y <= v->cam_y + v->h / z + 16) {
            const Mover *m = move_of(k);
            if (k->task == TASK_SLEEP && at_place(k) && !sel) continue;
            to_screen(v, m->x, m->y, ox, oy, &sx, &sy);
        } else {
            to_screen(v, k->x + 0.5f, k->y + 0.5f, ox, oy, &sx, &sy);
        }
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
        {
            int tall = gTop[k->id & 4095].id == k->id ? gTop[k->id & 4095].up : z >= 12 ? 2 * z : 14;
            int wd = fw_text_width(nm), x0 = sx - wd / 2, y0 = sy - tall - 10, k = 0;
            for (; k < 4 && !name_room(x0, y0, wd, 9); k++) y0 -= 9;
            if (k == 4 && !sel) continue;                /* a crowd: not everyone's */
            name_take(x0, y0, wd, 9);
            text_sh(c, x0, y0, nm, col);
        }
    }
}

uint32_t fwr_kingdom_colour(const FwKingdom *K) { return kingdom_colour(K); }
void fwr_emblem(const Canvas *c, int x, int y, const FwWorld *w, int god, int s) { emblem(c, x, y, w, god, s); }
void fwr_banner(const Canvas *c, int x, int y, int fw, int fh, const FwKingdom *K, uint32_t frame) { banner(c, x, y, fw, fh, K, frame); }
int fwr_tab_powers(int tab, int *out) { return tab_powers(tab, out); }

void fwr_person(const Canvas *c, int x, int y, const FwWorld *w, const FwCreature *k, int u, uint32_t frame)
{
    static Stamp st;
    FwCreature still = *k;
    still.dir = 1, still.hurt = 0;
    if (person_sprite(w, &still, 0, frame, 0, &st)) blit(c, &st, x, y, u, 0, NULL, 0, 0, 0, 255);
}

/* the year and the age, over the map */
static void draw_era(const FwWorld *w, const FwView *v, const Canvas *c)
{
    char s[80];
    int tw;
    if (v->w < 560) return;                  /* the panel of tasks is there */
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
    int lx = x + 8, top = 1;
    well(c, x, y + 12, w, h - 12, 0xf8f8f4);
    text_bold(c, x, y, title, 0x000000);
    /* one scale for all of them: eight towns stand higher than one kingdom */
    for (int i = 0; i < count * nser; i++)
        if (vals[i / nser * stride + i % nser] > top) top = vals[i / nser * stride + i % nser];
    for (int sidx = 0; sidx < nser; sidx++) {
        int mx = 1, last = count ? vals[(count - 1) * stride + sidx] : 0, px0 = -1, py0 = -1;
        for (int i = 0; i < count; i++)
            if (vals[i * stride + sidx] > mx) mx = vals[i * stride + sidx];
        for (int i = 0; i < count; i++) {
            int gx = x + 2 + (count > 1 ? i * (w - 4) / (count - 1) : 0);
            int gy = y + h - 3 - vals[i * stride + sidx] * (h - 32) / top;       /* the legend's line stays free */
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
        text_c(&c, 32, ry + 13, fixed ? "Cracks in the firmament, after dark." : "Cracks in the firmament, after dark. Click to change.", 0x505050);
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
