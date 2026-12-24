/*
 * Grace & Dread: the pantheon on the map: wards and rifts, the marks of the
 * world's events, thunderheads, the ward about to be placed; the panel of
 * tasks and standings; the guide of the first world; and the Pantheon tab
 * of the palette. The pages (title, choosing a god, trials ...) are in
 * pages.c.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "renderint.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------- letters */

static const FwSprite *gGlyph[4][95];
static int gGlyphOk;

static void letters(void)
{
    if (gGlyphOk)
        return;
    gGlyphOk = 1;
    fw_sheets_init();
    for (int f = 0; f < 4; f++)
        for (int ch = 0; ch < 95; ch++) {
            char nm[16];
            snprintf(nm, sizeof nm, "f%d_%d", f, ch + 32);
            gGlyph[f][ch] = fw_sprite(nm);
        }
}

static const FwSprite *glyph(int f, int ch)
{
    letters();
    return gGlyph[f][ch < 32 || ch > 126 ? '?' - 32 : ch - 32];
}

int tx_h(int f) { const FwSprite *g = glyph(f, 'x'); return g ? g->h : 9; }

int tx_w(int f, const char *s)
{
    int w = 0;
    for (; *s; s++) {
        const FwSprite *g = glyph(f, (unsigned char)*s);
        w += g ? g->w : 6;
    }
    return w;
}

void tx(const Canvas *c, int f, int x, int y, const char *s, uint32_t col)
{
    for (; *s; s++) {
        const FwSprite *g = glyph(f, (unsigned char)*s);
        if (!g)
            continue;
        for (int yy = 0; yy < g->h; yy++)
            for (int xx = 0; xx < g->w; xx++) {
                int a = (int)(g->px[(size_t)yy * (size_t)g->stride + xx] >> 24);
                if (a) blend(c, x + xx, y + yy, col, a + (a >> 7));
            }
        x += g->w;
    }
}

void tx_mid(const Canvas *c, int f, int x, int y, const char *s, uint32_t col) { tx(c, f, x - tx_w(f, s) / 2, y, s, col); }

int tx_wrap(const Canvas *c, int f, int x, int y, int w, const char *s, uint32_t col)
{
    int y0 = y, h = tx_h(f);
    while (*s) {
        char ln[256];
        int n = 0, last = 0;
        while (s[n] && s[n] != '\n' && n < 255) {
            ln[n] = s[n];
            ln[n + 1] = 0;
            if (tx_w(f, ln) > w)
                break;
            n++;
            if (!s[n] || s[n] == ' ' || s[n] == '\n') last = n;
        }
        if (!last) last = n ? n : 1;
        memcpy(ln, s, (size_t)last);
        ln[last] = 0;
        tx(c, f, x, y, ln, col);
        y += h;
        s += last;
        if (*s == '\n') s++;
        else while (*s == ' ') s++;
    }
    return y - y0;
}

static void tx_sh(const Canvas *c, int f, int x, int y, const char *s, uint32_t col)
{
    tx(c, f, x + 1, y + 1, s, 0x000000);
    tx(c, f, x, y, s, col);
}

/* --------------------------------------------------------------- sprites */

/* a sheet pixel with its special colours resolved */
static uint32_t resolve(uint32_t p, uint32_t team, uint32_t god, int *emit)
{
    int r = (int)(p >> 16 & 255), g = (int)(p >> 8 & 255), b = (int)(p & 255), v = 0;
    uint32_t base = 0;
    *emit = (p >> 24) == 254;
    if (r == 255 && b == 255) base = team, v = g * 256 / 200;
    else if (r == 1 && b == 1) base = god, v = g * 256 / 220, *emit = 1;
    else if (r == 2 && g == 2 && b == 2) return 0x3a4a5e;
    else return p & 0xffffff;
    r = clampi((int)(base >> 16 & 255) * v >> 8, 0, 255);
    g = clampi((int)(base >> 8 & 255) * v >> 8, 0, 255);
    b = clampi((int)(base & 255) * v >> 8, 0, 255);
    if (v > 256) r += (255 - r) * (v - 256) / 128, g += (255 - g) * (v - 256) / 128, b += (255 - b) * (v - 256) / 128;
    return rgb(r, g, b);
}

_Thread_local int spr_snow;

/* the grass at the foot of the mountains, under snow */
static uint32_t whitened(uint32_t c)
{
    int r = (int)(c >> 16 & 255), g = (int)(c >> 8 & 255), b = (int)(c & 255);
    return g > r + 8 && g > b + 8 ? mix(c, 0xe2ebf5, 40 + spr_snow * 170 / 256) : c;
}

void spr_draw(const Canvas *c, const FwSprite *sp, int x, int y, int num, int den, uint32_t team, uint32_t god, const int *L,
              int alpha)
{
    int dw, dh;
    if (!sp || num < 1 || den < 1)
        return;
    dw = (sp->w * num + den - 1) / den;
    dh = (sp->h * num + den - 1) / den;
    for (int yy = 0; yy < dh; yy++) {
        int sy0 = yy * den / num, sy1 = (yy + 1) * den / num;
        if (y + yy < c->y0 || y + yy >= c->y1)
            continue;
        if (sy1 <= sy0) sy1 = sy0 + 1;
        if (sy1 > sp->h) sy1 = sp->h;
        for (int xx = 0; xx < dw; xx++) {
            int sx0 = xx * den / num, sx1 = (xx + 1) * den / num, r = 0, g = 0, b = 0, n = 0, all = 0;
            if (x + xx < c->x0 || x + xx >= c->x1)
                continue;
            if (sx1 <= sx0) sx1 = sx0 + 1;
            if (sx1 > sp->w) sx1 = sp->w;
            for (int v = sy0; v < sy1; v++)
                for (int u = sx0; u < sx1; u++) {
                    uint32_t p = sp->px[(size_t)v * (size_t)sp->stride + u], col;
                    int emit;
                    all++;
                    if ((p >> 24) < 128)
                        continue;
                    col = resolve(p, team, god, &emit);
                    if (spr_snow && !emit) col = whitened(col);
                    if (L && !emit) col = litc(col, L);
                    r += (int)(col >> 16 & 255);
                    g += (int)(col >> 8 & 255);
                    b += (int)(col & 255);
                    n++;
                }
            if (n) blend(c, x + xx, y + yy, rgb(r / n, g / n, b / n), (n * 256 / all) * alpha / 255);
        }
    }
}

static const char *const kWardSprite[WD_COUNT] = {
    NULL, "ward_tide_pool", "ward_maelstrom", "ward_coral", "ward_spire", "ward_wind_gate", "ward_conduit", "ward_stones",
    "ward_bulwark", "ward_drum", "ward_thorns", "ward_elder", "ward_spores", "ward_forge", "ward_sentinel", "ward_bellows",
    "ward_lantern", "ward_veil", "ward_well", "ward_mirror", "ward_flame", "ward_halo", "ward_dice", "ward_pool", "ward_piper",
};
static const uint32_t kRiftColour = 0xa050ff;
/* the second colour of a rift: what the taint makes of the country it tore */
static const uint32_t kSore[RF_COUNT] = { 0xe0cc50, 0xa0d040, 0x90e8ff, 0xd03828, 0x80c860, 0xff8a30 };
static const uint32_t kSoil[RF_COUNT] = { 0x3a3426, 0x20261c, 0x384258, 0x44241c, 0x1c281e, 0x1c1414 };
static const char *const kBlight[RF_COUNT] = { "blight_meadow", "blight_woods", "blight_ice", "blight_desert", "blight_marsh", "blight_burnt" };

/* ---------------------------------------------------------------- wards */

/* very close up the glow would cover half the screen */
static int glows(const FwView *v) { return v->zoom <= 32; }

static void ward_at(const FwView *v, const Canvas *c, int kind, int sx, int sy, uint32_t god, const int *L, int alpha)
{
    const FwSprite *sp = fw_sprite(kWardSprite[kind]);
    int z = v->zoom;
    if (!sp)
        return;
    if (z < 6) {
        /* from afar: a bright diamond in its god's colour */
        int r = z < 3 ? 2 : 3;
        for (int yy = -r - 1; yy <= r + 1; yy++)
            for (int xx = -r - 1; xx <= r + 1; xx++) {
                int d = abs(xx) + abs(yy);
                if (d <= r + 1) blend(c, sx + xx, sy - r + yy, d == r + 1 ? 0x101010 : d < 2 ? 0xffffff : god, alpha);
            }
        return;
    }
    spr_draw(c, sp, sx - sp->fx * z / 16, sy - sp->fy * z / 16, z, 16, 0xc03030, god, L, alpha);
}

void pv_ward(const FwWorld *w, const FwView *v, const Canvas *c, int i, int sx, int sy, const int *L, uint32_t frame)
{
    const FwWard *W = &w->pan.ward[i];
    uint32_t god = fw_god_colour[W->god % FW_MAX_GODS];
    int z = v->zoom, full = fw_wards[W->kind].hp * W->level;
    if (z >= 6 && glows(v)) {
        /* its light on the ground, breathing */
        int r = z + z / 3;
        disc(c, sx, sy - z / 4, r, god, 26 + tri((int)frame * 4 + i * 60) / 10, 1);
    }
    ward_at(v, c, W->kind, sx, sy, god, L, 255);
    if (z >= 8) {
        /* levels: gold studs; hurt: a bar */
        for (int k = 1; k < W->level; k++) disc(c, sx - z / 2 + k * (z / 5 + 2), sy + z / 8, z / 12 + 1, 0xffd040, 255, 0);
        if (W->hp < full) {
            int bw = z * 3 / 2, f = W->hp * bw / (full ? full : 1);
            fill(c, sx - bw / 2 - 1, sy + z / 4, bw + 2, 4, 0x101010);
            fill(c, sx - bw / 2, sy + z / 4 + 1, f, 2, f * 3 > bw * 2 ? 0x50d050 : f * 3 > bw ? 0xe0c040 : 0xe04030);
        }
    }
}

/* ----------------------------------------------------------------- rifts */

/*
 * A rift is a scar in the ground, worked out at sixteen pixels a tile and
 * kept until it changes: the stained soil, plates of black glass with the
 * cracks between them, the chasm, and veins that reach out over the land.
 * What moves is only a number a pixel (Scar.phase): the fire in the chasm
 * and the light running along cracks and veins.
 */
enum { SC_NONE, SC_STILL, SC_FIRE, SC_CRACK, SC_VEIN };
typedef struct {
    uint32_t key;
    int size;                /* pixels a side; the middle is the rift */
    uint32_t *col;           /* colour, and how thick it lies in the top byte */
    uint8_t *kind, *phase;
} Scar;
static Scar gScar[FW_MAX_RIFTS + 1];     /* the last is the title page's */

/* smooth noise along a line and over the plane, 0 to 1 */
static float n1(float x, uint32_t s)
{
    int i = (int)floorf(x);
    float f = x - (float)i, a = (float)(hash2(i, 0, s) & 1023) / 1023.0f, b = (float)(hash2(i + 1, 0, s) & 1023) / 1023.0f;
    f = f * f * (3 - 2 * f);
    return a + (b - a) * f;
}
static float n2(float x, float y, uint32_t s)
{
    int i = (int)floorf(x), j = (int)floorf(y);
    float f = x - (float)i, g = y - (float)j, a, b, c, d;
    a = (float)(hash2(i, j, s) & 1023), b = (float)(hash2(i + 1, j, s) & 1023);
    c = (float)(hash2(i, j + 1, s) & 1023), d = (float)(hash2(i + 1, j + 1, s) & 1023);
    f = f * f * (3 - 2 * f), g = g * g * (3 - 2 * g);
    return ((a + (b - a) * f) * (1 - g) + (c + (d - c) * f) * g) / 1023.0f;
}

static void scar_put(Scar *S, int x, int y, uint32_t c, int a, int kind, int phase)
{
    int k = y * S->size + x;
    if (x < 0 || y < 0 || x >= S->size || y >= S->size || S->kind[k] == SC_FIRE)
        return;
    S->col[k] = (c & 0xffffff) | (uint32_t)a << 24;
    S->kind[k] = (uint8_t)kind;
    S->phase[k] = (uint8_t)phase;
}

/* seed gives it its own shape; reach in tiles; open 0 to 16 */
static const Scar *scar_make(int slot, uint32_t seed, int turn, int flavour, int strength, int reach, int open)
{
    Scar *S = &gScar[slot];
    uint32_t key = (uint32_t)fw_mix(((uint64_t)seed << 24) ^ (uint64_t)(turn << 16 | flavour << 12 | strength << 8 | reach << 3) ^ ((uint64_t)open << 40)) | 1;
    int size = reach * 32 + 32, half = size / 2;
    float th = ((float)(turn & 255) / 255.0f - 0.5f) * 1.5f, cs = cosf(th), sn = sinf(th);
    float len = (float)(24 + 6 * strength) * (0.72f + 0.28f * (float)open / 16.0f), wide = 2.2f + (4.5f + 0.9f * (float)strength) * (float)open / 16.0f;
    float glass = 13.0f + 2.2f * (float)strength;
    if (S->key == key)
        return S;
    if (S->size != size) {
        free(S->col), free(S->kind), free(S->phase);
        S->col = malloc(sizeof *S->col * (size_t)(size * size));
        S->kind = malloc((size_t)(size * size));
        S->phase = malloc((size_t)(size * size));
        S->size = S->col && S->kind && S->phase ? size : 0;
        if (!S->size) return S;
    }
    S->key = key;
    memset(S->kind, SC_NONE, (size_t)(size * size));
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            float ax = (float)(x - half), ay = (float)(y - half) * 1.35f, u = ax * cs + ay * sn, v = -ax * sn + ay * cs;
            float mid = (n1(u / 8.0f, seed) - 0.5f) * 9.0f + (n1(u / 23.0f, seed + 1) - 0.5f) * 14.0f, t = fabsf(u) / len;
            float hw = t < 1 ? wide * (1 - powf(t, 1.8f)) * (0.7f + 0.6f * n1(u / 5.0f, seed + 2)) : 0;
            float d = fabsf(v - mid) - hw, e = t < 1 ? d : sqrtf((fabsf(u) - len) * (fabsf(u) - len) + (v - mid) * (v - mid));
            float r = sqrtf(ax * ax + ay * ay) / ((float)reach * 16.0f);
            if (t < 1 && d < 0) {
                S->kind[y * size + x] = SC_STILL;
                scar_put(S, x, y, 0, 255, SC_FIRE, (int)clampi((int)((v - mid + hw) / (2 * hw + 0.01f) * 255), 0, 255));
                continue;
            }
            if (e < glass * (0.55f + 0.75f * n2((float)x / 9, (float)y / 9, seed + 3))) {
                /* plates of glass: how near the edge of its cell a pixel is */
                float b1 = 1e9f, b2 = 1e9f;
                int cx = x / 9, cy = y / 7;
                uint32_t id = 0;
                for (int j = cy - 1; j <= cy + 1; j++)
                    for (int i = cx - 1; i <= cx + 1; i++) {
                        uint32_t h = hash2(i, j, seed + 4);
                        float px = (float)i * 9 + (float)(h & 7) + 1, py = (float)j * 7 + (float)(h >> 4 & 7), q = (px - (float)x) * (px - (float)x) + (py - (float)y) * (py - (float)y) * 1.6f;
                        if (q < b1) b2 = b1, b1 = q, id = h;
                        else if (q < b2) b2 = q;
                    }
                if (sqrtf(b2) - sqrtf(b1) < 1.1f) scar_put(S, x, y, 0x3a1c6a, 255, SC_CRACK, (int)(e * 9) & 255);
                else scar_put(S, x, y, shade(0x1c1826, (int)(id >> 8 & 15) - 7 + ((float)x - half + ((float)y - half) < 0 ? 5 : 0)), 255, SC_STILL, 0);
                if (e < 1.4f) scar_put(S, x, y, 0x8a48f0, 255, SC_CRACK, 0);
                continue;
            }
            /* stained soil, thinner outward and never even */
            if (slot < FW_MAX_RIFTS) {
                float n = n2((float)x / 14, (float)y / 11, seed + 5) * 0.7f + n2((float)x / 5, (float)y / 5, seed + 6) * 0.3f, k = 1.15f - r - n * 0.75f;
                if (k > 0) scar_put(S, x, y, hash2(x / 2, y / 2, seed) % 23 == 0 ? kSore[flavour % RF_COUNT] : kSoil[flavour % RF_COUNT], clampi((int)(k * 420), 0, 205), SC_STILL, 0);
            }
        }
    /* veins, and veins from those */
    for (int k = 0; k < 9 + strength; k++) {
        uint32_t h = hash2(k, 1, seed + 9);
        float a = (float)k * 6.2832f / (float)(9 + strength) + (float)(h & 63) / 100.0f, x = (float)half + cosf(a) * len * 0.5f, y = (float)half + sinf(a) * 8;
        float far = (float)reach * 16.0f * (0.6f + (float)(h >> 8 & 127) / 300.0f);
        for (int st = 0; st < 2; st++) {
            float px = x, py = y, b = a + (st ? ((h >> 16 & 1) ? 0.8f : -0.8f) : 0);
            int n = (int)(far * (st ? 0.45f : 1.0f));
            for (int i = 0; i < n; i++) {
                b += (n1((float)i / 7.0f, h + (uint32_t)st) - 0.5f) * 0.42f;
                px += cosf(b), py += sinf(b) * 0.75f;
                scar_put(S, (int)px, (int)py, 0x120c1a, 255, SC_VEIN, i * 3 + (int)(h >> 20 & 63));
                if (i < n * 2 / 3) scar_put(S, (int)px, (int)py + 1, 0x1a1026, 200, SC_STILL, 0);
                if (!st && i == n / 3) x = px, y = py;
            }
        }
    }
    return S;
}

/* the fire down in it: v 0 at the far lip, 1 at the near one */
static uint32_t rift_fire(int x, int y, int v, uint32_t frame, int open)
{
    float f = (float)frame * 0.045f, h = (float)v / 255.0f;
    float n = n2((float)x / 5.0f, (float)y / 9.0f + f * 1.6f, 0xf1a) * 0.6f + n2((float)x / 2.6f + f * 0.4f, (float)y / 6.0f + f * 2.6f, 0xf1b) * 0.4f;
    float k = (h * 0.95f + (n - 0.5f) * 1.1f) * (0.45f + 0.55f * (float)open / 16.0f);
    if (k < 0.12f) return hash2(x, y, 7) % 9 ? 0x0c0614 : 0x1c1028;
    if (k < 0.30f) return 0x2c1058;
    if (k < 0.48f) return 0x5a22b0;
    if (k < 0.66f) return 0x8a40ee;
    if (k < 0.82f) return 0xb878ff;
    return 0xe6c8ff;
}

/* a scar with its middle at (cx, cy), num/16 screen pixels to one of its own */
static void scar_draw(const Canvas *c, const Scar *S, int cx, int cy, int num, const int *L, uint32_t frame, int open, uint32_t seed)
{
    int dw = S->size * num / 16, x0 = cx - dw / 2, y0 = cy - dw / 2, beat = 150 + tri((int)frame * 5) * 106 / 255, bl = num / 16 < 1 ? 1 : num / 16;
    if (!S->size)
        return;
    for (int yy = 0; yy < dw; yy += bl) {
        int sy = yy * 16 / num;
        if (y0 + yy + bl <= c->y0 || y0 + yy >= c->y1 || sy >= S->size)
            continue;
        for (int xx = 0; xx < dw; xx += bl) {
            int sx = xx * 16 / num, k, a, w;
            uint32_t col;
            if (x0 + xx + bl <= c->x0 || x0 + xx >= c->x1 || sx >= S->size)
                continue;
            k = sy * S->size + sx;
            if (!S->kind[k])
                continue;
            col = S->col[k] & 0xffffff;
            a = (int)(S->col[k] >> 24);
            a += a >> 7;
            switch (S->kind[k]) {
            case SC_FIRE: col = rift_fire(sx, sy, S->phase[k], frame, open); a = 256; break;
            case SC_CRACK:
                w = tri((int)frame * 7 - S->phase[k] * 4);
                col = mix(L ? litc(col, L) : col, 0x9a58ff, (w * (4 + open) / 20) * beat / 256);
                break;
            case SC_VEIN:
                /* a streak of light that runs outward */
                w = (int)(frame * 2 + 256 - S->phase[k]) & 63;
                if (w < 7) col = mix(col, 0xc890ff, (7 - w) * 36);
                else if (L) col = litc(col, L);
                break;
            default: if (L) col = litc(col, L);
            }
            for (int j = 0; j < bl; j++)
                for (int i = 0; i < bl; i++) blend(c, x0 + xx + i, y0 + yy + j, col, a);
        }
    }
    /* eyes: they open, look, and close */
    for (int i = 0; i < 9; i++) {
        uint32_t h = hash2(i, (int)((frame + (uint32_t)i * 37) / 150), seed + 77);
        int t = (int)((frame + (uint32_t)i * 37) % 150), ex, ey, k, e = clampi(num / 12, 1, 6);
        if ((int)(h % 16) > open + 2 || t > 96 || (t > 44 && t < 48))
            continue;
        ex = S->size / 2 + (int)(h >> 5 & 63) - 32;
        ey = S->size / 2 + (int)(h >> 12 & 31) - 16;
        k = ey * S->size + ex;
        if (ex < 3 || ey < 1 || ex + 4 >= S->size || S->kind[k] != SC_FIRE || S->kind[k + 3] != SC_FIRE || S->phase[k] < 40 || S->phase[k] > 200)
            continue;
        for (int side = 0; side < 2; side++) {
            int px = x0 + (ex + side * 3) * num / 16, py = y0 + ey * num / 16;
            disc(c, px, py, e * 3, 0xff2010, t < 12 ? t * 8 : 96, 1);
            fill(c, px - e / 2, py - e / 3, e + 1, e * 2 / 3 + 1, 0xff6050);
        }
    }
}

static int rift_openness(const FwWorld *w, const FwRift *R)
{
    int t = (int)(w->tick - R->opened);
    if (R->state == RA_OPEN) return clampi(3 + t / 2, 3, 16);
    return R->state == RA_OMEN ? 4 : 2;
}

/* on the ground, under everything that stands on it */
void pv_ground(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy, uint32_t frame)
{
    for (int i = 0; i < FW_MAX_RIFTS; i++) {
        const FwRift *R = &w->pan.rift[i];
        int sx, sy, L[3], far, open;
        uint32_t seed = (uint32_t)R->x * 7919u + (uint32_t)R->y * 104729u;
        if (!R->alive)
            continue;
        to_screen(v, R->x + 0.5f, R->y + 0.5f, ox, oy, &sx, &sy);
        far = (R->taint + 1) * v->zoom;
        if (sx + far < c->x0 || sy + far < c->y0 || sx - far > c->x1 || sy - far > c->y1)
            continue;
        light_at(R->x * 256 + 128, R->y * 256 + 128, L);
        open = rift_openness(w, R);
        scar_draw(c, scar_make(i, seed, R->turn, R->flavour, R->strength, R->taint, open), sx, sy, v->zoom, L, frame, open, seed);
        if (R->state == RA_OPEN) disc(c, sx, sy, v->zoom * 3, kRiftColour, 60 + tri((int)frame * 6) / 6, 1);
    }
}

/* what stands about a rift: fangs along its lips, and what grows there now */
int pv_growth(const FwWorld *w, int n, int *tx16, int *ty16, const FwSprite **sp, int *size)
{
    int i = n / 48, k = n % 48;
    const FwRift *R;
    uint32_t h;
    float th, a, d;
    if (i >= FW_MAX_RIFTS)
        return -1;
    R = &w->pan.rift[i];
    if (!R->alive)
        return 0;
    h = hash2(R->x * 331 + k, R->y, 0x6207);
    th = ((float)R->turn / 255.0f - 0.5f) * 1.5f;
    *size = 16;
    if (k < 8 + R->strength) {
        /* along the crack, on both sides of it */
        float len = (float)(24 + 6 * R->strength), u = ((float)(h & 255) / 127.5f - 1.0f) * len * 0.95f, side = k & 1 ? 1.0f : -1.0f;
        float off = side * (5.0f + (float)R->strength * (R->state == RA_OPEN ? 0.9f : 0.4f) + (float)(h >> 8 & 3));
        *tx16 = R->x * 16 + 8 + (int)(u * cosf(th) - off * sinf(th));
        *ty16 = R->y * 16 + 8 + (int)((u * sinf(th) + off * cosf(th)) / 1.35f);
        *sp = fw_spritef("fang", (int)(h >> 12 & 3));
        /* they have grown when it stands open */
        *size = R->state == RA_OPEN ? 15 + (int)(h >> 14 & 7) : 9 + (int)(h >> 14 & 3);
        return 1;
    }
    if (k >= 10 + R->taint * 3)
        return 0;
    a = (float)(h & 1023) / 163.0f;
    d = ((float)(h >> 10 & 255) / 255.0f * 0.7f + 0.3f) * (float)R->taint * 15.0f;
    *tx16 = R->x * 16 + 8 + (int)(cosf(a) * d);
    *ty16 = R->y * 16 + 8 + (int)(sinf(a) * d * 0.75f);
    *sp = fw_spritef(kBlight[R->flavour % RF_COUNT], (int)(h >> 20 & 1));
    *size = 11 + (int)(h >> 22 & 7);
    {
        int tx = *tx16 / 16, ty = *ty16 / 16;
        const FwTile *t;
        if (!fw_in(w, tx, ty)) return 0;
        t = fw_ctile(w, tx, ty);
        if (t->building || t->terrain == T_DEEP || t->terrain == T_SHALLOW || (t->flags & TF_ROAD)) return 0;
    }
    return 1;
}

/* the storm that turns over an open rift, black lightning, and those who
   walk about it and are only seen */
static void rift_above(const FwWorld *w, const FwView *v, const Canvas *c, int i, int ox, int oy, uint32_t frame)
{
    const FwRift *R = &w->pan.rift[i];
    int z = v->zoom, sx, sy, open = R->state == RA_OPEN, dark = open ? 256 : R->state == RA_OMEN ? 150 : 0;
    to_screen(v, R->x + 0.5f, R->y + 0.5f, ox, oy, &sx, &sy);
    if (sx < c->x0 - 300 || sy < c->y0 - 300 || sx > c->x1 + 300 || sy > c->y1 + 300)
        return;
    if (dark) {
        /* a storm that turns above and behind it: arms of cloud with ragged
           edges, open in the middle, its underside lit by what is below */
        int step = z >= 32 ? 3 : z >= 16 ? 2 : 1, cy = sy - z * 5, rx = z * 8, ry = z * 7 / 2;
        for (int y = cy - ry; y <= cy + ry; y += step)
            for (int x = sx - rx; x <= sx + rx; x += step) {
                float dx = (float)(x - sx) / (float)rx, dy = (float)(y - cy) / (float)ry, d2 = dx * dx + dy * dy, d, a, n;
                int t, lit;
                uint32_t col;
                if (d2 >= 1 || x < c->x0 - step || y < c->y0 - step || x >= c->x1 || y >= c->y1) continue;
                d = sqrtf(d2);
                a = atan2f(dy, dx) - (float)frame * 0.012f + d * 3.2f;
                n = 0.5f + 0.28f * sinf(a * 3 + (float)i) + 0.14f * sinf(a * 5 - d * 5 + (float)frame * 0.02f + (float)i * 2) + 0.12f * sinf((dx * 13 + dy * 9) + (float)frame * 0.013f) + 0.06f * sinf(dx * 31 - dy * 23);
                n *= (1 - d2) * 1.5f;
                if (d < 0.30f) n *= d / 0.30f;                                  /* its eye */
                t = (int)((n - 0.22f) * 520);
                if (t <= 0) continue;
                t = (t > 206 ? 206 : t) * dark / 256;
                lit = (int)((1 - d) * 150 + dy * 70);
                col = mix(0x140e22, open ? 0x8a4cd8 : 0x40305c, lit < 0 ? 0 : lit > 170 ? 170 : lit);
                for (int q = 0; q < step; q++)
                    for (int p = 0; p < step; p++) blend(c, x + p, y + q, col, t);
            }
    }
    if (open && hash2((int)(frame / 4), i, 0xb01) % 11 == 0) {
        int x = sx + (int)(hash2((int)(frame / 4), 1, 0xb02) % (uint32_t)(z * 6 + 1)) - z * 3, y = sy - z * 4;
        for (int k = 0; k < 7; k++) {
            int x2 = x + (int)(hash2((int)(frame / 4), k, 0xb03) % (uint32_t)(z + 1)) - z / 2, y2 = y + z * 4 / 7 + 1;
            line(c, x - 1, y, x2 - 1, y2, 0xa060ff, 256, 1);
            line(c, x + 1, y, x2 + 1, y2, 0xa060ff, 256, 1);
            line(c, x, y, x2, y2, 0x000000, 256, 0);
            x = x2, y = y2;
        }
    }
    if (z >= 8 && (open || fw_is_night(w)))
        for (int k = 0; k < 3; k++) {
            /* cowled, going round and round, never by the same way back */
            float t = (float)frame * 0.006f + (float)(k * 21 + i * 5), px = sinf(t) + 0.5f * sinf(t * 1.7f + (float)k), py = cosf(t * 0.8f) + 0.5f * sinf(t * 1.3f + 2);
            int x = sx + (int)(px * (float)z * 3.4f), y = sy + (int)(py * (float)z * 2.2f), a = 60 + tri((int)frame * 2 + k * 170) / 3, u = z / 8;
            for (int yy = 0; yy < 13; yy++) {
                int hw = yy < 3 ? yy + 1 : yy < 10 ? 3 : 3 - (yy + (int)(frame / 6)) % 2;
                for (int xx = -hw * u; xx <= hw * u; xx++)
                    for (int q = 0; q < u; q++) blend(c, x + xx, y - (13 - yy) * u + q, yy < 5 && abs(xx) < u + 1 ? 0x05030a : 0x3a2a5a, a);
            }
        }
    if (R->state == RA_ASLEEP)
        return;
    /* the way they will walk, or are walking, and what they are */
    if (R->town && w->vil[R->town - 1].alive) {
        int tx, ty, n;
        to_screen(v, w->vil[R->town - 1].cx + 0.5f, w->vil[R->town - 1].cy + 0.5f, ox, oy, &tx, &ty);
        n = (int)sqrtf((float)((tx - sx) * (tx - sx) + (ty - sy) * (ty - sy))) / 14;
        for (int k = 1; k < n; k++) {
            float f = ((float)k + (float)(frame % 24) / 24.0f) / (float)n;
            int x = sx + (int)((float)(tx - sx) * f), y = sy + (int)((float)(ty - sy) * f);
            disc(c, x, y, 5, 0xa050ff, 70, 1);
            disc(c, x, y, 2, 0xd8a8ff, 220, 0);
        }
    }
    {
        int kinds[5], nk = 0, wd, x, y = sy - z * 5 - 56;
        char s[32];
        for (int k = 0; k < FW_RIFT_KINDS + 1; k++) {
            int kd = k < FW_RIFT_KINDS ? R->kinds[k] : R->boss, had = !kd;
            for (int q = 0; q < nk; q++) had |= kinds[q] == kd;
            if (!had) kinds[nk++] = kd;
        }
        snprintf(s, sizeof s, "%u to come", R->left);
        wd = nk * 27 + 9 > tx_w(1, s) + 14 ? nk * 27 + 9 : tx_w(1, s) + 14;
        x = sx - wd / 2;
        if (R->left && nk && y > c->y0 - 60) {
            if (y < c->y0 + 24) y = c->y0 + 24;
            for (int yy = 0; yy < 46; yy++)
                for (int xx = 0; xx < wd; xx++) blend(c, x + xx, y + yy, xx == 0 || yy == 0 || xx == wd - 1 || yy == 45 ? 0xa060ff : 0x140c20, 220);
            for (int k = 0; k < 6; k++) fill(c, sx - 5 + k, y + 46 + k, 11 - 2 * k, 1, 0x3a2060);
            tx_mid(c, 1, sx, y + 2, s, 0xe8d0ff);
            for (int k = 0; k < nk; k++) {
                /* the icon's own clip is only its square, so it is drawn when that is on the map */
                int ix = x + 6 + k * 27, iy = y + 18;
                if (ix >= c->x0 && iy >= c->y0 && ix + 24 < c->x1 && iy + 24 < c->y1) fw_draw_icon(c->px, c->stride, ix, iy, P_SKELETON + kinds[k] - K_SKELETON);
            }
        }
    }
    if (R->seal) {
        /* how far it has been closed; the notch is as far as people can hold it alone */
        int bw = z * 4 < 48 ? 48 : z * 4, x = sx - bw / 2, y = sy + z * 2 + 4;
        fill(c, x - 1, y, bw + 2, 7, 0x101010);
        fill(c, x, y + 1, clampi(R->seal * bw / (R->need ? R->need : 1), 0, bw), 5, 0xfff0b0);
        fill(c, x + bw * 3 / 4, y - 1, 1, 9, 0xa060ff);
    }
}

/* ------------------------------------------------------- over the ground */

static void range_ring(const Canvas *c, const FwView *v, int tx, int ty, int range, uint32_t col, int ox, int oy)
{
    /* the rules measure in squares: so does the outline, its corners cut */
    int x0, y0, x1, y1;
    to_screen(v, (float)(tx - range), (float)(ty - range), ox, oy, &x0, &y0);
    to_screen(v, (float)(tx + range + 1), (float)(ty + range + 1), ox, oy, &x1, &y1);
    for (int x = x0; x <= x1; x++)
        if ((x / 4) & 1) blend(c, x, y0, col, 210), blend(c, x, y1, col, 210);
    for (int y = y0; y <= y1; y++)
        if ((y / 4) & 1) blend(c, x0, y, col, 210), blend(c, x1, y, col, 210);
    for (int y = clampi(y0, c->y0, c->y1); y < clampi(y1, c->y0, c->y1); y++)
        for (int x = clampi(x0, c->x0, c->x1); x < clampi(x1, c->x0, c->x1); x++) blend(c, x, y, col, 26);
}

/* which combinations would a ward of this kind make with that one? */
static int combos_of(int a, int b)
{
    static const uint8_t k[CB_COUNT][2] = { { TG_STORM, TG_WATER }, { TG_FIRE, TG_STORM }, { TG_FIRE, TG_WATER }, { TG_LIFE, TG_WATER },
                                            { TG_FIRE, TG_EARTH }, { TG_LIGHT, TG_SHADE }, { TG_LIFE, TG_EARTH }, { TG_LIFE, TG_SHADE },
                                            { TG_CHANCE, 255 } };
    int ta = fw_wards[a].tag, tb = fw_wards[b].tag, m = 0;
    for (int i = 0; i < CB_COUNT; i++)
        if (((ta & k[i][0]) && (tb & k[i][1])) || ((tb & k[i][0]) && (ta & k[i][1]))) m |= 1 << i;
    return m;
}

static void label(const FwView *v, const Canvas *c, int x, int y, int nl, char ln[][96])
{
    int wd = 0, h = tx_h(0), ht;
    for (int i = 0; i < nl; i++) {
        int k = tx_w(i ? 0 : 1, ln[i]);
        if (k > wd) wd = k;
    }
    wd += 12;
    ht = nl * h + 8;
    if (x + wd > v->x + v->w - 4) x = v->x + v->w - 4 - wd;
    if (y + ht > v->y + v->h - 4) y = v->y + v->h - 4 - ht;
    if (v->minimap) {
        /* the small map would cover it: to the left of it, then */
        int mx, my, mw, mh;
        fw_minimap_rect(v, &mx, &my, &mw, &mh);
        if (x + wd > mx - 4 && y + ht > my - 4) x = mx - 6 - wd;
        if (x < v->x + 4) x = v->x + 4;
    }
    if (y < v->y + 4) y = v->y + 4;
    for (int yy = 0; yy < ht; yy++)
        for (int xx = 0; xx < wd; xx++) blend(c, x + xx, y + yy, xx == 0 || yy == 0 || xx == wd - 1 || yy == ht - 1 ? 0xf0e0b0 : 0x14121c, 225);
    for (int i = 0; i < nl; i++) tx(c, i ? 0 : 1, x + 6, y + 4 + i * h, ln[i], i ? 0xe8e4d8 : 0xffe08a);
}

void pv_over_map(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy, uint32_t frame)
{
    int z = v->zoom, sx, sy;
    const FwWorldEvent *E = &w->pan.event;
    /* thunderheads: a dark cloud, its shadow under it */
    for (int g = 0; g < FW_MAX_GODS; g++) {
        const FwPanGod *P = &w->pan.god[g];
        int left;
        if (P->storm_until <= w->tick)
            continue;
        left = (int)(P->storm_until - w->tick);
        to_screen(v, P->storm_x + 0.5f, P->storm_y + 0.5f, ox, oy, &sx, &sy);
        for (int k = 0; k < 26; k++) {
            uint32_t h = hash2(k, g, 0xc10d);
            float a = (float)(h & 1023) / 163.0f + (float)frame * 0.004f * (float)(1 + (h >> 11) % 3);
            float r = (float)z * (1.0f + (float)(h >> 14 & 255) / 255.0f * 6.0f);
            int x = sx + (int)(cosf(a) * r), y = sy + (int)(sinf(a) * r * 0.6f), rad = z + (int)(h >> 22 & 7) * z / 6 + 2;
            disc(c, x, y, rad, 0x05060c, left < 40 ? left / 3 : 16, 0);
            disc(c, x, y - z * 6, rad, (h & 4) ? 0x4a4c62 : 0x34364a, left < 40 ? left * 2 : 84, 0);
        }
        if (hash2((int)frame / 3, g, 0xf1a) % 9 == 0) disc(c, sx, sy - z * 6, z * 5, 0xd0d8ff, 60, 1);
    }
    for (int i = 0; i < FW_MAX_RIFTS; i++)
        if (w->pan.rift[i].alive) rift_above(w, v, c, i, ox, oy, frame);
    /* the place of an event */
    if (E->kind && E->kind != WE_ECLIPSE && E->kind != WE_FESTIVAL) {
        int bob = tri((int)frame * 6) / 50;
        to_screen(v, E->x + 0.5f, E->y + 0.5f, ox, oy, &sx, &sy);
        ring(c, sx, sy, z * 2 + 4 + (int)(frame % 30) / 3, 1, 0xffe890, 150);
        spr_draw(c, fw_spritef("mark", E->kind - 1), sx - 18, sy - 44 - z - bob, 3, 2, 0, 0xffffff, NULL, 255);
    }
    if (E->kind == WE_FESTIVAL && z >= 3)
        for (int i = 0; i < FW_MAX_VILLAGES; i++) {
            /* bunting and lanterns over the towns */
            static const uint32_t col[4] = { 0xe04050, 0xf0c040, 0x50a0e8, 0x60c060 };
            const FwVillage *V = &w->vil[i];
            if (!V->alive)
                continue;
            to_screen(v, V->cx + 0.5f, V->cy + 0.5f, ox, oy, &sx, &sy);
            for (int k = -3; k <= 3; k++) {
                int x = sx + k * z, y = sy - z * 3 + (9 - k * k) * z / 24 + tri((int)frame * 5 + k * 70) / 100;
                disc(c, x, y, z / 6 + 1, col[(k + 7 + i) & 3], 230, 0);
                disc(c, x, y, z / 2 + 2, col[(k + 7 + i) & 3], 50, 1);
            }
        }
    /* an eclipse darkens everything */
    if (E->kind == WE_ECLIPSE) {
        int in = (int)(w->tick - E->starts), out = (int)(E->ends > w->tick ? E->ends - w->tick : 0);
        int a = in < 60 ? in : out < 60 ? out : 60;
        for (int y = c->y0; y < c->y1; y++) {
            uint32_t *p = &c->px[(size_t)y * (size_t)c->stride + c->x0];
            for (int x = c->x0; x < c->x1; x++, p++) *p = mix(*p, 0x1a0a30, a * 2);
        }
    }
}

/* what the mouse has to say, over names and all */
void pv_pointer(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy)
{
    int z = v->zoom, sx, sy;
    /* a ward about to be placed, or the one under the mouse */
    if (v->ghost && fw_in(w, v->gx, v->gy)) {
        int here = fw_ward_at(w, v->gx, v->gy);
        char ln[8][96];
        int nl = 0;
        if (v->ghost > WD_NONE && v->ghost < WD_COUNT && !here) {
            const FwWardKind *K = &fw_wards[v->ghost];
            int why = fw_may_ward(w, v->god, v->ghost, v->gx, v->gy), m = 0, help = 0;
            range_ring(c, v, v->gx, v->gy, K->range, why ? 0xf05040 : 0xa0ffb0, ox, oy);
            to_screen(v, v->gx + 0.5f, v->gy + 1.0f, ox, oy, &sx, &sy);
            for (int i = 0; i < FW_MAX_WARDS; i++) {
                const FwWard *W = &w->pan.ward[i];
                int x, y, cb;
                if (!W->alive || abs(W->x - v->gx) > FW_WARD_NEAR || abs(W->y - v->gy) > FW_WARD_NEAR || !fw_pact(w, W->god, v->god))
                    continue;
                cb = combos_of(v->ghost, W->kind);
                help |= v->ghost == WD_CONDUIT || v->ghost == WD_BELLOWS || W->kind == WD_CONDUIT || W->kind == WD_BELLOWS;
                m |= cb;
                to_screen(v, W->x + 0.5f, W->y + 0.5f, ox, oy, &x, &y);
                line(c, sx, sy - z / 2, x, y, cb ? 0xffe070 : 0x8090a0, cb ? 220 : 120, 1);
            }
            ward_at(v, c, v->ghost, sx, sy - 1, fw_god_colour[v->god % FW_MAX_GODS], NULL, why ? 120 : 200);
            snprintf(ln[nl++], 96, "%s%s%s", K->name, why ? ": " : "", why ? fw_ward_why[why] : "");
            if (w->mode >= FW_ASCENSION) snprintf(ln[nl++], 96, "%d Grace", K->cost);
            for (int i = 0; i < CB_COUNT && nl < 7; i++)
                if (m >> i & 1) snprintf(ln[nl++], 96, "Combines: %s", fw_combo_names[i]);
            if (help && nl < 8) snprintf(ln[nl++], 96, "Its neighbours strike harder");
            label(v, c, sx + z + 10, sy - 10, nl, ln);
        } else if (here) {
            const FwWard *W = &w->pan.ward[here - 1];
            const FwWardKind *K = &fw_wards[W->kind];
            range_ring(c, v, W->x, W->y, fw_ward_range(w, here - 1), 0xa0d0ff, ox, oy);
            to_screen(v, W->x + 0.5f, W->y + 1.0f, ox, oy, &sx, &sy);
            snprintf(ln[nl++], 96, "%s, level %d", K->name, W->level);
            snprintf(ln[nl++], 96, "%s", K->help);
            snprintf(ln[nl++], 96, "Of %s. %u of %d whole. %u felled", fw_deity_name(w, W->god), W->hp, K->hp * W->level, W->kills);
            for (int i = 0; i < CB_COUNT && nl < 7; i++)
                if (W->combos >> i & 1) snprintf(ln[nl++], 96, "%s: %s", fw_combo_names[i], strchr(fw_combo_help[i], ':') + 2);
            if (v->ghost == PP_UP && nl < 8) snprintf(ln[nl++], 96, W->level < 3 ? "Click to strengthen it" : "It is as strong as it gets");
            if (v->ghost == PP_SELL && nl < 8) snprintf(ln[nl++], 96, "Click to take it down");
            label(v, c, sx + z + 10, sy - 10, nl, ln);
        }
    }
}

void pv_minimap(const FwWorld *w, const Canvas *c, int x, int y, int mw, int mh, uint32_t frame)
{
    for (int i = 0; i < FW_MAX_WARDS; i++)
        if (w->pan.ward[i].alive)
            put(c, x + w->pan.ward[i].x * mw / w->w, y + w->pan.ward[i].y * mh / w->h, fw_god_colour[w->pan.ward[i].god % FW_MAX_GODS]);
    for (int i = 0; i < FW_MAX_RIFTS; i++)
        if (w->pan.rift[i].alive) {
            int px = x + w->pan.rift[i].x * mw / w->w, py = y + w->pan.rift[i].y * mh / w->h;
            int awake = w->pan.rift[i].state != RA_ASLEEP;
            disc(c, px, py, 1 + awake * (1 + (int)(frame / 8 & 1)), awake ? 0xb050ff : 0x401870, 255, 0);
            if (awake) disc(c, px, py, 1, 0xffffff, 255, 0);
        }
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        if (w->vil[v].alive && w->vil[v].prayer) disc(c, x + w->vil[v].cx * mw / w->w, y + w->vil[v].cy * mh / w->h, 1 + (int)(frame / 10 & 1), 0xfff4b0, 220, 1);
    for (int i = 0; i < FW_MAX_SEALS; i++)
        if (w->pan.seal[i].alive && !w->pan.seal[i].spent) disc(c, x + w->pan.seal[i].x * mw / w->w, y + w->pan.seal[i].y * mh / w->h, 1, 0xffd890, 255, 0);
    if (w->pan.event.kind && w->pan.event.kind != WE_ECLIPSE && w->pan.event.kind != WE_FESTIVAL)
        disc(c, x + w->pan.event.x * mw / w->w, y + w->pan.event.y * mh / w->h, 2, frame / 12 & 1 ? 0xffe060 : 0xffffff, 255, 0);
}

/* ------------------------------------------------------- the Pantheon tab */

int pv_tab(const FwWorld *w, int god, int deity, int *out)
{
    int n = 0, d = w->pan.god[god % FW_MAX_GODS].deity;
    if (!d)
        return 0;
    if (d == D_ALL) {
        for (int k = D_MAREN; k < D_ALL; k++) out[n++] = PP_DEITY + k;
        d = deity > D_NONE && deity < D_ALL ? deity : D_MAREN;
    }
    out[n++] = PP_SIGN + d;
    for (int k = 0; k < 3; k++) out[n++] = PP_WARD + (d - 1) * 3 + 1 + k;
    out[n++] = PP_UP;
    out[n++] = PP_SELL;
    if (w->pan.god[god % FW_MAX_GODS].deity != D_ALL) out[n++] = PP_WONDER;
    if (w->mode < FW_ASCENSION && w->pan.god[god % FW_MAX_GODS].deity != D_ALL) out[n++] = PP_CRACK;
    /* what the old seals have given */
    for (int k = 0; k < RM_COUNT && n < 16; k++)
        if (w->mode < FW_ASCENSION ? w->pan.god[god % FW_MAX_GODS].deity != D_ALL || k < 2 : w->pan.god[god % FW_MAX_GODS].remember[k] > 0) out[n++] = PP_REMEMBER + k;
    return n;
}

int pv_rest(const FwWorld *w, int god, int power, int *total)
{
    const FwPanGod *P = &w->pan.god[god % FW_MAX_GODS];
    *total = 1;
    if (power > PP_SIGN && power < PP_SIGN + D_ALL) {
        *total = w->mode >= FW_ASCENSION ? 900 : 100;
        if (P->storm_until > w->tick && power == PP_SIGN + D_VORR)
            return 0;                       /* the cloud can be moved */
        return P->sign_ready > w->tick ? (int)(P->sign_ready - w->tick) : 0;
    }
    if (power > PP_WARD && power < PP_WARD + WD_COUNT && w->mode >= FW_ASCENSION) {
        int cost = fw_wards[power - PP_WARD].cost;
        if (P->relics >> RL_ANVIL & 1) cost = cost * 3 / 4;
        *total = cost;
        return w->god[god % FW_MAX_GODS].grace < cost ? cost - clampi(w->god[god % FW_MAX_GODS].grace, 0, cost) : 0;
    }
    return 0;
}

const char *fw_pal_name(const FwWorld *w, int god, int p)
{
    (void)w, (void)god;
    if (p < PP_FIRST) return p >= 0 && p < P_COUNT ? fw_power_names[p] : "";
    if (p > PP_SIGN && p < PP_SIGN + D_ALL) return fw_deities[p - PP_SIGN].sign;
    if (p > PP_WARD && p < PP_WARD + WD_COUNT) return fw_wards[p - PP_WARD].name;
    if (p == PP_UP) return "Strengthen";
    if (p == PP_SELL) return "Take Down";
    if (p == PP_CRACK) return "Tear a Rift";
    if (p == PP_WONDER) return "Great Work";
    if (p >= PP_REMEMBER && p < PP_REMEMBER + RM_COUNT) return fw_remember_names[p - PP_REMEMBER];
    if (p > PP_DEITY && p <= PP_DEITY + D_ALL) return fw_deities[p - PP_DEITY].name;
    return "";
}

void fw_pal_help(const FwWorld *w, int god, int p, char *out, int cap)
{
    int limited = w->mode >= FW_ASCENSION, total, rest = pv_rest(w, god, p, &total);
    out[0] = 0;
    if (p > PP_SIGN && p < PP_SIGN + D_ALL)
        snprintf(out, (size_t)cap, "%s%s", fw_deities[p - PP_SIGN].sign_text, rest ? " (Resting.)" : "");
    else if (p > PP_WARD && p < PP_WARD + WD_COUNT) {
        if (limited) snprintf(out, (size_t)cap, "%s Costs %d Grace.", fw_wards[p - PP_WARD].help, total);
        else snprintf(out, (size_t)cap, "%s", fw_wards[p - PP_WARD].help);
    } else if (p == PP_UP) snprintf(out, (size_t)cap, "Makes a ward stronger, twice. %s", limited ? "It costs what the ward did, and then twice that, in Grace or in Dread." : "");
    else if (p == PP_WONDER) {
        int n = snprintf(out, (size_t)cap, "The %s, in a town of yours with twenty people, or eight Ogres. It takes a minute and a half, and everyone will know. "
                         "Glory when it stands, and every day to whoever holds the town.", fw_wonder_name(w->pan.god[god % FW_MAX_GODS].deity));
        if (limited && n < cap) snprintf(out + n, (size_t)(cap - n), " Costs %d Grace, or Dread.", fw_wonder_cost(w, god % FW_MAX_GODS));
    } else if (p == PP_SELL) snprintf(out, (size_t)cap, "Takes one of your wards down%s", limited ? ", for part of its Grace." : ".");
    else if (p >= PP_REMEMBER && p < PP_REMEMBER + RM_COUNT) {
        int have = w->pan.god[god % FW_MAX_GODS].remember[p - PP_REMEMBER];
        if (limited) snprintf(out, (size_t)cap, "%s You can call on it %d time%s.", fw_remember_help[p - PP_REMEMBER], have, have == 1 ? "" : "s");
        else snprintf(out, (size_t)cap, "%s", fw_remember_help[p - PP_REMEMBER]);
    } else if (p == PP_CRACK) snprintf(out, (size_t)cap, "Opens a rift where you click, whatever the hour. See what your wards make of it.");
    else if (p > PP_DEITY && p <= PP_DEITY + D_ALL) snprintf(out, (size_t)cap, "%s, %s. Choose this god's powers and wards.", fw_deities[p - PP_DEITY].name, fw_deities[p - PP_DEITY].title);
}

void pv_icon(const FwWorld *w, const FwView *v, uint32_t *px, int stride, int x, int y, int p, uint32_t frame)
{
    Canvas c = { px, stride, x, y, x + 24, y + 24 };
    uint32_t god = fw_god_colour[v->god % FW_MAX_GODS];
    (void)w;
    if (p > PP_DEITY && p <= PP_DEITY + D_ALL) {
        spr_draw(&c, fw_spritef("god", p - PP_DEITY), x, y, 1, 2, 0, god, NULL, 255);
    } else if (p > PP_SIGN && p < PP_SIGN + D_ALL) {
        /* the god's face in a turning sun */
        for (int k = 0; k < 8; k++) {
            float a = (float)k * 0.7854f + (float)frame * 0.02f;
            line(&c, x + 12, y + 12, x + 12 + (int)(cosf(a) * 13), y + 12 + (int)(sinf(a) * 13), 0xf0b020, 256, 0);
        }
        disc(&c, x + 12, y + 12, 10, 0x302010, 256, 0);
        {
            const FwSprite *sp = fw_spritef("god", p - PP_SIGN);
            Canvas in = c;
            for (int yy = 2; sp && yy < 22; yy++) {
                int half = (int)sqrtf((float)(81 - (yy - 12) * (yy - 12) < 0 ? 0 : 81 - (yy - 12) * (yy - 12)));
                in.x0 = x + 12 - half, in.x1 = x + 12 + half + 1, in.y0 = y + yy, in.y1 = y + yy + 1;
                spr_draw(&in, sp, x, y, 1, 2, 0, god, NULL, 255);
            }
        }
    } else if (p > PP_WARD && p < PP_WARD + WD_COUNT) {
        const FwSprite *sp = fw_sprite(kWardSprite[p - PP_WARD]);
        int big = sp ? (sp->w > sp->h ? sp->w : sp->h) : 1;
        if (sp) spr_draw(&c, sp, x + 12 - sp->w * 12 / big, y + 12 - sp->h * 12 / big, 24, big, 0, god, NULL, 255);
    } else if (p >= PP_REMEMBER && p < PP_REMEMBER + RM_COUNT) {
        int have = w->pan.god[v->god % FW_MAX_GODS].remember[p - PP_REMEMBER];
        char s[4];
        spr_draw(&c, fw_spritef("memory", p - PP_REMEMBER), x, y, 1, 1, 0, 0, NULL, 255);
        if (have > 1) snprintf(s, sizeof s, "%d", have % 10), text_sh(&c, x + 18, y + 16, s, 0xffffff);
    } else if (p == PP_WONDER) {
        const FwSprite *sp = fw_sprite("wonder");
        if (sp) spr_draw(&c, sp, x + 12 - sp->w * 12 / sp->h, y, 24, sp->h, 0, god, NULL, 255);
    } else if (p == PP_CRACK) {
        const FwSprite *sp = fw_spritef("rift", (int)(frame / 8 % 4));
        if (sp) spr_draw(&c, sp, x, y + 12 - sp->h * 12 / sp->w, 24, sp->w, 0, 0xc060ff, NULL, 255);
    } else if (p == PP_UP || p == PP_SELL) {
        uint32_t col = p == PP_UP ? 0x30a040 : 0xb03828;
        for (int k = 0; k < 9; k++) {
            int yy = p == PP_UP ? y + 3 + k : y + 20 - k;
            fill(&c, x + 12 - k, yy, 2 * k + 1, 1, col);
        }
        fill(&c, x + 9, p == PP_UP ? y + 12 : y + 4, 7, 8, col);
        for (int yy = 0; yy < 24; yy++)
            for (int xx = 0; xx < 12; xx++)
                if (c.px[(size_t)(y + yy) * (size_t)stride + x + xx] == col) put(&c, x + xx, y + yy, shade(col, 34));
    }
}

/* ------------------------------------------------ the panel over the map */

#define HUD_W 236

/* where the panel and its parts are; h 0: not shown */
static int hud_rows(const FwWorld *w, int g, char out[][100], uint32_t *col, int *head)
{
    const FwPanGod *P = &w->pan.god[g];
    int n = 0, need = 0;
    uint32_t left = fw_time_left(w);
    *head = 0;
    if (!P->joined)
        return 0;
    if (w->mode == FW_NIGHT)
        if (w->pan.night) snprintf(out[n], 100, "The Long Night: night %u of %u", w->pan.night, w->pan.length / 1200);
        else snprintf(out[n], 100, "The Long Night: %u nights", w->pan.length / 1200);
    else if (w->mode == FW_TRIAL && w->pan.trial) {
        int have = fw_trial_have(w, &need);
        snprintf(out[n], 100, "%s: %d of %d", fw_trials[w->pan.trial - 1].name, have, need);
    } else if (w->mode == FW_ASCENSION)
        snprintf(out[n], 100, "%s%s%d Glory", fw_last_act(w) ? "The last act: " : "", "", P->glory);
    else
        snprintf(out[n], 100, "%d Glory", P->glory);
    col[n++] = 0xffe08a;
    *head = n;
    if (left && w->mode != FW_NIGHT) {
        snprintf(out[n], 100, "%u:%02u left", left / 600, left / 10 % 60);
        col[n++] = left < 600 ? 0xff9070 : 0xd8d4c8;
    }
    if (w->mode == FW_TRIAL && w->pan.trial) {
        snprintf(out[n], 100, "%s", fw_trials[w->pan.trial - 1].text);
        col[n++] = 0xe8e4d8;
        snprintf(out[n], 100, "%.99s", fw_trials[w->pan.trial - 1].teaches);
        col[n++] = 0xb8b4a8;
    }
    if (w->pan.rifts != RS_OFF && w->mode >= FW_ASCENSION && !fw_is_night(w)) {
        int day = (int)(w->tick % FW_DAY), s = (700 - day + FW_DAY) % FW_DAY / 10;
        snprintf(out[n], 100, "Night falls in %d:%02d", s / 60, s % 60);
        col[n++] = s < 20 ? 0xc890ff : 0xb0a8d0;
    }
    for (int k = 0; k < FW_TASKS; k++) {
        char t[80];
        const FwTask *T = &P->task[k];
        int have;
        if (!T->kind)
            continue;
        fw_task_text(w, T, t, sizeof t);
        have = fw_task_have(w, g, T);
        if (T->need > 1) snprintf(out[n], 100, "%s (%d/%d)  +%u", t, clampi(have, 0, T->need), T->need, T->glory);
        else snprintf(out[n], 100, "%s  +%u", t, T->glory);
        col[n++] = 0xf4f0e4;
    }
    if (w->pan.event.kind) {
        snprintf(out[n], 100, "%s: your part so far %u", fw_wevent_names[w->pan.event.kind], w->pan.event.favour[g]);
        col[n++] = 0xffd070;
    }
    return n;
}

static const char *const kCoach[FW_COACH_STEPS][2] = {
    { "Make a people", "Open the Peoples tab, choose the Folk, and click on grass. A handful of them will look for a good place and found a town." },
    { "Move about", "The arrow keys move the map, and so does dragging with Command held down. + and - zoom. Look at your people up close." },
    { "Let it rain", "Open the Sky tab, choose Rain and draw it over the town. Kindness that people see earns Grace, and their faith." },
    { "Raise a ward", "Open the Pantheon tab. The three wards of your god stand there; set one beside the town." },
    { "And another beside it", "Wards within four tiles of each other can combine. Choose the Conduit and move it close to the first: when the label at the mouse says Combines, click." },
    { "What does not belong", "A rift is opening. The trail shows which way they will walk. Lightning is in your hand: strike the rift, again and again, until it shuts. If you lose sight of it, click the violet mark at the edge." },
    { "Your signature", "The face in the sun, in the Pantheon tab, is your god's own power. Use it wherever you like." },
    { "That is all there is to it", "Prayers show as light above a town: answer them. Press I and click anyone to read about them. The rest is yours to find." },
};

int fw_coach_done(const FwWorld *w, int god, int step)
{
    const uint32_t *n = w->pan.god[god].count;
    int towns = 0;
    for (int v = 0; v < FW_MAX_VILLAGES; v++) towns += w->vil[v].alive;
    switch (step) {
    case 0: return towns > 0;
    case 2: return n[CN_KIND] + n[CN_ANSWERS] > 0;
    case 3: return n[CN_WARDS] > 0;
    case 4: return n[CN_COMBOS] > 0 || n[CN_WARDS] > 2;
    case 5: return w->pan.sealed + w->pan.let_through > 0;
    case 6: return w->pan.god[god].sign_ready > 0;
    }
    return 0;                                /* the others go on by a click */
}

/* what a match, a night or a trial is about, and what to do first */
static void card_text(const FwWorld *w, int g, char *head, int hcap, char *text, int cap)
{
    const char *town = "your town";
    int day = (int)(w->tick % FW_DAY), dusk = (700 - day + FW_DAY) % FW_DAY / 10, ward = w->pan.god[g].deity && w->pan.god[g].deity < D_ALL ? (w->pan.god[g].deity - 1) * 3 + 1 : 1;
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        if (w->vil[v].alive && w->vil[v].patron == g + 1) { town = w->vil[v].name; break; }
    if (w->mode == FW_NIGHT) {
        snprintf(head, (size_t)hcap, "The Long Night");
        snprintf(text, (size_t)cap, "%u nights, each worse than the last. Night falls in %d:%02d. Set two wards beside %s now: %s first (Pantheon tab), another within four tiles. "
                 "When a rift opens, strike it with any power until it shuts.", w->pan.length / 1200, dusk / 60, dusk % 60, town, fw_wards[ward].name);
    } else if (w->mode == FW_TRIAL && w->pan.trial) {
        const FwTrial *T = &fw_trials[w->pan.trial - 1];
        snprintf(head, (size_t)hcap, "%s", T->name);
        snprintf(text, (size_t)cap, "%s %s", T->text, T->teaches);
    } else if (w->mode == FW_ASCENSION) {
        snprintf(head, (size_t)hcap, "The Pantheon");
        snprintf(text, (size_t)cap, "%s is yours. The most Glory wins when time runs out: the panel at the top left lists three tasks that pay it. "
                 "Be kind where people see it (Rain is always at hand), answer prayers, and set a ward by your town before dark.", town);
    } else {
        snprintf(head, (size_t)hcap, "Free Play");
        snprintf(text, (size_t)cap, "Nothing is locked and no one wins. To begin, choose a people in the Peoples tab and click on grass; put a few down, far apart, "
                 "and watch what they make of each other. World Laws, in the Gods menu, says what may happen by itself.");
    }
}

static int gPanelX, gPanelY, gPanelW, gPanelH, gLaterX, gLaterY, gLaterW;
static int gSkipX, gSkipY, gSkipW, gSkipH, gEdgeN;
static struct { int x, y, tx, ty; } gEdge[FW_MAX_RIFTS + 4];
static int gHudX, gHudY, gHudH;
static struct { int x, y, w, h, id, god; } gBtn[16];
static int gNBtn;

static void hud_button(const Canvas *c, int x, int y, int w, const char *s, int id, int god)
{
    if (gNBtn == (int)(sizeof gBtn / sizeof gBtn[0]))
        return;
    if (s) {
        button(c, x, y, w, 17, 0);
        tx_mid(c, 0, x + w / 2, y + 2, s, 0x000000);
    }
    gBtn[gNBtn].x = x, gBtn[gNBtn].y = y, gBtn[gNBtn].w = w, gBtn[gNBtn].h = 17, gBtn[gNBtn].id = id, gBtn[gNBtn++].god = god;
}

/* an arrow at the edge of the view towards something out of sight */
static void edge_mark(const FwView *v, const Canvas *c, int tx, int ty, uint32_t col, const FwSprite *sp, uint32_t frame)
{
    float cx = (float)v->x + (float)v->w / 2, cy = (float)v->y + (float)v->h / 2;
    int sx, sy;
    float dx, dy, k;
    to_screen(v, tx + 0.5f, ty + 0.5f, 0, 0, &sx, &sy);
    if (sx >= v->x + 10 && sy >= v->y + 10 && sx < v->x + v->w - 10 && sy < v->y + v->h - 10)
        return;
    dx = (float)sx - cx, dy = (float)sy - cy;
    k = fminf(((float)v->w / 2 - 30) / (fabsf(dx) + 0.01f), ((float)v->h / 2 - 30) / (fabsf(dy) + 0.01f));
    sx = (int)(cx + dx * k), sy = (int)(cy + dy * k);
    disc(c, sx, sy, 17, 0x100818, 190, 0);
    ring(c, sx, sy, 16 + (int)(frame / 10 & 1), 1, col, 256);
    if (sp) spr_draw(c, sp, sx - sp->w * 24 / sp->h / 2, sy - 12, 24, sp->h, 0, col, NULL, 255);
    {
        float a = atan2f(dy, dx);
        for (int i = 0; i < 7; i++) disc(c, sx + (int)(cosf(a) * (float)(20 + i)), sy + (int)(sinf(a) * (float)(20 + i)), (7 - i) / 2, col, 255, 0);
    }
    if (gEdgeN < (int)(sizeof gEdge / sizeof gEdge[0])) gEdge[gEdgeN].x = sx, gEdge[gEdgeN].y = sy, gEdge[gEdgeN].tx = tx, gEdge[gEdgeN++].ty = ty;
}

void pv_hud(const FwWorld *w, const FwView *v, const Canvas *c, uint32_t frame)
{
    static char row[12][100];
    uint32_t col[12];
    int g = v->god % FW_MAX_GODS, head, n = hud_rows(w, g, row, col, &head), h = tx_h(0), y, order[8], np, relic;
    gEdgeN = 0;
    gNBtn = 0;
    gHudH = 0;
    gSkipW = 0;
    for (int i = 0; i < FW_MAX_RIFTS; i++)
        if (w->pan.rift[i].alive && w->pan.rift[i].state != RA_ASLEEP)
            edge_mark(v, c, w->pan.rift[i].x, w->pan.rift[i].y, kRiftColour, fw_spritef("rift", (int)(frame / 8 % 4)), frame);
    if (w->pan.event.kind && w->pan.event.kind != WE_FESTIVAL && w->pan.event.kind != WE_ECLIPSE)
        edge_mark(v, c, w->pan.event.x, w->pan.event.y, 0xffe070, fw_spritef("mark", w->pan.event.kind - 1), frame);
    {
        /* the two nearest of one's own towns that pray, when they are out of sight */
        int cx = v->cam_x + v->w / v->zoom / 2, cy = v->cam_y + v->h / v->zoom / 2, took = -1;
        for (int k = 0; k < 2; k++) {
            int best = -1, bd = 0;
            for (int i = 0; i < FW_MAX_VILLAGES; i++) {
                int d = abs(w->vil[i].cx - cx) + abs(w->vil[i].cy - cy);
                if (w->vil[i].alive && w->vil[i].prayer && w->vil[i].patron == g + 1 && i != took && (best < 0 || d < bd)) best = i, bd = d;
            }
            if (best < 0) break;
            took = best;
            edge_mark(v, c, w->vil[best].cx, w->vil[best].cy, 0xfff0a0, NULL, frame);
            if (gEdgeN && gEdge[gEdgeN - 1].tx == w->vil[best].cx && gEdge[gEdgeN - 1].ty == w->vil[best].cy) {
                static const uint8_t cure[PR_COUNT] = { P_RAIN, P_RAIN, P_HEAL, P_LIGHTNING, P_BLESS };
                fw_draw_icon(c->px, c->stride, gEdge[gEdgeN - 1].x - 12, gEdge[gEdgeN - 1].y - 12, cure[w->vil[best].prayer % PR_COUNT]);
            }
        }
    }
    if (n && v->w > 420) {
        const FwSprite *face = fw_spritef("god", w->pan.god[g].deity ? w->pan.god[g].deity : D_ALL);
        int ht = 44, lines[12];
        gHudX = v->x + 8, gHudY = v->y + 8;
        if (!v->no_hud) {
            ht = 34;
            for (int i = head; i < n; i++) {
                /* how many lines the row will take */
                int wd = tx_w(0, row[i]);
                lines[i] = (wd + HUD_W - 21) / (HUD_W - 20);
                if (lines[i] > 1) lines[i] += wd > (HUD_W - 40) * lines[i];
                ht += lines[i] * h + 3;
            }
            ht += 6;
            if (ht < 44) ht = 44;
        }
        for (int yy = 0; yy < ht; yy++)
            for (int xx = 0; xx < HUD_W; xx++) {
                int e = xx == 0 || yy == 0 || xx == HUD_W - 1 || yy == ht - 1;
                blend(c, gHudX + xx, gHudY + yy, e ? 0x000000 : 0x1a1622, e ? 200 : 176);
            }
        spr_draw(c, face, gHudX + 5, gHudY + 5, 34, 48, 0, 0xffffff, NULL, 255);
        tx_sh(c, 1, gHudX + 44, gHudY + 6, fw_deity_name(w, g), fw_god_colour[g]);
        tx_sh(c, 1, gHudX + 44, gHudY + 21, row[0], col[0]);
        /* relics, small, at the right */
        relic = -1;
        for (int r = 0, k = 0; r < RL_COUNT; r++)
            if (w->pan.god[g].relics >> r & 1) {
                int x = gHudX + HUD_W - 20 - 16 * k++;
                spr_draw(c, fw_spritef("relic", r), x, gHudY + 3, 1, 1, 0, 0, NULL, 255);
                if (v->mouse_x >= x && v->mouse_x < x + 16 && v->mouse_y >= gHudY + 3 && v->mouse_y < gHudY + 19) relic = r;
            }
        if (!v->no_hud) {
            y = gHudY + 42;
            for (int i = head; i < n; i++) {
                disc(c, gHudX + 9, y + 6, 2, col[i], 255, 0);
                y += tx_wrap(c, 0, gHudX + 16, y, HUD_W - 22, row[i], col[i]) + 3;
            }
            ht = y - gHudY + 3 > ht ? y - gHudY + 3 : ht;
        }
        if (relic >= 0) {
            /* what the thing under the mouse is, and does */
            char s[120];
            int wd;
            snprintf(s, sizeof s, "%s. %s", fw_relic_names[relic], fw_relic_help[relic]);
            wd = tx_w(0, s) + 12;
            for (int yy = 0; yy < 18; yy++)
                for (int xx = 0; xx < wd; xx++) blend(c, gHudX + 40 + xx, gHudY + 40 + yy, 0x100c18, 235);
            tx(c, 0, gHudX + 46, gHudY + 42, s, 0xffe08a);
        }
        gHudH = ht;
        /* the others, in a match */
        np = fw_standings(w, order);
        if (np > 1 && !v->no_hud) {
            int x0 = v->x + v->w - 158, y0 = v->y + 8, hh = np * 17 + 6, top = w->pan.god[order[0]].glory;
            for (int yy = 0; yy < hh; yy++)
                for (int xx = 0; xx < 150; xx++) blend(c, x0 + xx, y0 + yy, 0x1a1622, 176);
            for (int k = 0; k < np; k++) {
                int o = order[k], yy = y0 + 3 + k * 17, f = top > 0 ? w->pan.god[o].glory * 148 / top : 0;
                char s[24];
                for (int q = 0; q < 14; q++)
                    for (int xx = 0; xx < f; xx++) blend(c, x0 + 1 + xx, yy + q, fw_god_colour[o], 60);
                spr_draw(c, fw_spritef("god", w->pan.god[o].deity), x0 + 3, yy, 14, 48, 0, 0xffffff, NULL, 255);
                tx(c, o == g ? 1 : 0, x0 + 21, yy, fw_deity_name(w, o), 0xf4f0e4);
                if (o != g && fw_pact(w, g, o)) tx(c, 0, x0 + 78, yy, "pact", 0x80e090);
                else if (o != g && w->pan.pact[o][g]) tx(c, 0, x0 + 78, yy, "offers", 0xffe070);
                snprintf(s, sizeof s, "%d", w->pan.god[o].glory);
                tx(c, 1, x0 + 145 - tx_w(1, s), yy, s, 0xffe08a);
                if (o != g) hud_button(c, x0, yy - 1, 150, NULL, 4, o);
            }
            /* the card of one of them: what there is between you */
            if (v->hud_god > 0 && v->hud_god <= FW_MAX_GODS && v->hud_god - 1 != g && w->pan.god[v->hud_god - 1].joined) {
                int o = v->hud_god - 1, yy = y0 + hh + 4, two = w->mode == FW_ASCENSION, lv = w->pan.god[o].ai, bx = x0;
                const FwPanGod *O = &w->pan.god[o];
                char s[64];
                int ch = 44 + (two ? 40 : 0) + (lv && v->host ? 20 : 0);
                static const char *const lvn[4] = { "", "easy-going", "able", "relentless" };
                for (int q = 0; q < ch; q++)
                    for (int xx = 0; xx < 150; xx++) blend(c, x0 + xx, yy + q, 0x1a1622, 200);
                snprintf(s, sizeof s, "%s, %s", fw_deities[O->deity].name, fw_deities[O->deity].title);
                tx(c, 1, x0 + 6, yy + 3, s, fw_god_colour[o]);
                snprintf(s, sizeof s, "%u towns; %s", w->god[o].followers, lv ? "the computer" : "a person");
                tx(c, 0, x0 + 6, yy + 16, s, 0xd8d4c8);
                yy += 32;
                if (two) {
                    int with = fw_pact(w, g, o), offered = w->pan.pact[o][g] != 0, mine = w->pan.pact[g][o] != 0;
                    if (with) hud_button(c, bx + 4, yy, 142, "Break the pact", HB_BREAK, o);
                    else if (mine) hud_button(c, bx + 4, yy, 142, "Take the offer back", HB_BREAK, o);
                    else hud_button(c, bx + 4, yy, 142, offered ? "Accept their pact" : "Offer a pact", HB_PACT, o);
                    hud_button(c, bx + 4, yy + 20, 142, "Give 50 Grace", HB_GIFT, o);
                    yy += 40;
                }
                if (lv && v->host) {
                    snprintf(s, sizeof s, "Plays: %s", lvn[lv & 3]);
                    hud_button(c, bx + 4, yy, 142, s, HB_LEVEL, o);
                    yy += 20;
                }
            }
        }
    }
    if (v->typing) {
        int wd = 440, x0 = v->x + (v->w - wd) / 2, y0 = v->y + v->h - 40;
        const char *s = v->typing;
        for (int yy = 0; yy < 24; yy++)
            for (int xx = 0; xx < wd; xx++) blend(c, x0 + xx, y0 + yy, yy == 0 || xx == 0 || yy == 23 || xx == wd - 1 ? 0xf0e0b0 : 0x14121c, 230);
        while (tx_w(0, s) > wd - 60 && *s) s++;
        tx(c, 1, x0 + 8, y0 + 5, "Say:", 0xffe08a);
        tx(c, 0, x0 + 40, y0 + 5, s, 0xffffff);
        if (frame / 12 % 2 == 0) fill(c, x0 + 41 + tx_w(0, s), y0 + 5, 1, 14, 0xffffff);
    }
    gPanelW = 0;
    gLaterW = 0;
    /* the guide, or the card at the start */
    if ((v->coach > 0 && v->coach <= FW_COACH_STEPS) || v->brief) {
        char head_[80], text_[400];
        int brief = v->brief;
        const char *title, *text;
        int st = v->coach - 1, wd = 380, tall = brief ? 108 : 92, x0 = v->x + (v->w - wd) / 2, y0 = v->y + v->h - tall - 16;
        const char *b = brief ? "Begin" : st == 1 ? "Go on" : st == FW_COACH_STEPS - 1 ? "Done" : NULL;
        if (brief) card_text(w, g, head_, sizeof head_, text_, sizeof text_), title = head_, text = text_;
        else title = kCoach[st][0], text = kCoach[st][1];
        gPanelX = x0, gPanelY = y0, gPanelW = wd, gPanelH = tall;
        for (int yy = 0; yy < tall; yy++)
            for (int xx = 0; xx < wd; xx++) {
                int e = xx < 2 || yy < 2 || xx >= wd - 2 || yy >= tall - 2;
                blend(c, x0 + xx, y0 + yy, e ? 0xc8a860 : 0x221c14, e ? 256 : 232);
            }
        tx(c, 2, x0 + 14, y0 + 7, title, 0xffe08a);
        tx_wrap(c, 0, x0 + 14, y0 + 30, wd - 28, text, 0xf4ecd8);
        for (int k = 0; k < FW_COACH_STEPS && !brief; k++) disc(c, x0 + 18 + k * 12, y0 + 80, 3, k <= st ? 0xffd050 : 0x605038, 255, 0);
        if (b) {
            gSkipW = tx_w(1, b) + 18, gSkipH = 18, gSkipX = x0 + wd - gSkipW - 10, gSkipY = y0 + tall - 23;
            button(c, gSkipX, gSkipY, gSkipW, gSkipH, 0);
            tx(c, 1, gSkipX + 9, gSkipY + 2, b, 0x000000);
        }
        if (!brief && st < FW_COACH_STEPS - 1) {
            /* far from the button that goes on, and plainer */
            static const char skip[] = "Skip the guide";
            gLaterW = tx_w(0, skip) + 8, gLaterX = x0 + 122, gLaterY = y0 + 73;
            tx(c, 0, gLaterX + 4, gLaterY, skip, 0xa89878);
            fill(c, gLaterX + 4, gLaterY + 13, gLaterW - 8, 1, 0x685c48);
        }
    }
    if (v->notice) {
        int wd = tx_w(1, v->notice) + 28, x0 = v->x + (v->w - wd) / 2, y0 = v->y + 74;
        for (int yy = 0; yy < 24; yy++)
            for (int xx = 0; xx < wd; xx++) blend(c, x0 + xx, y0 + yy, yy == 0 || xx == 0 || yy == 23 || xx == wd - 1 ? 0xf0e0b0 : 0x14121c, 230);
        tx_mid(c, 1, v->x + v->w / 2, y0 + 5, v->notice, 0xffe08a);
    }
    /* how it ended */
    if (w->pan.over || w->winner) {
        char s[80];
        if (w->mode == FW_NIGHT) snprintf(s, sizeof s, w->pan.over == 1 ? "Dawn" : "The night has won");
        else if (w->mode == FW_TRIAL) snprintf(s, sizeof s, w->pan.over == 1 ? "Trial passed" : "Trial failed");
        else snprintf(s, sizeof s, "%s stands first", w->winner ? fw_deity_name(w, w->winner - 1) : "No one");
        tx_mid(c, 3, v->x + v->w / 2 + 2, v->y + 42, s, 0x000000);
        tx_mid(c, 3, v->x + v->w / 2, v->y + 40, s, 0xffe08a);
    }
}

int fw_hud_hit(const FwWorld *w, const FwView *v, int px, int py, int *tx_, int *ty_)
{
    (void)w, (void)v;
    if (gSkipW && px >= gSkipX && py >= gSkipY && px < gSkipX + gSkipW && py < gSkipY + gSkipH)
        return 3;
    if (gLaterW && px >= gLaterX && py >= gLaterY - 2 && px < gLaterX + gLaterW && py < gLaterY + 16)
        return 5;
    if (gPanelW && px >= gPanelX && py >= gPanelY && px < gPanelX + gPanelW && py < gPanelY + gPanelH)
        return 6;
    for (int i = gNBtn - 1; i >= 0; i--)
        if (px >= gBtn[i].x && py >= gBtn[i].y && px < gBtn[i].x + gBtn[i].w && py < gBtn[i].y + gBtn[i].h) {
            *tx_ = gBtn[i].god;
            return gBtn[i].id;
        }
    if (gHudH && px >= gHudX && py >= gHudY && px < gHudX + HUD_W && py < gHudY + gHudH)
        return 2;
    for (int i = 0; i < gEdgeN; i++)
        if (abs(gEdge[i].x - px) < 18 && abs(gEdge[i].y - py) < 18) {
            *tx_ = gEdge[i].tx;
            *ty_ = gEdge[i].ty;
            return 1;
        }
    return 0;
}
