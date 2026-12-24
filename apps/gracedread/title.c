/*
 * Grace & Dread: the title. A world that is really there, grown beforehand
 * (stage.world), lies under a sky of its own; behind its far mountains the
 * sun comes up as the theme begins, and the day goes round while nobody
 * chooses. Over it the name, eight lights for the eight gods, and the menu.
 *
 * It is drawn small and enlarged by whole numbers, so that it looks the
 * same on every screen.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "renderint.h"
#include "title.h"
#include "pantheon.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* where on the stage the view is centred: between the town and the falls */
#define STAGE_X 187
#define STAGE_Y 169

static struct { int x, y, w, h, id; } gHot[16];
static int gNHot, gScale = 1;

static void hot(int x, int y, int w, int h, int id)
{
    if (gNHot < 16) gHot[gNHot].x = x, gHot[gNHot].y = y, gHot[gNHot].w = w, gHot[gNHot].h = h, gHot[gNHot++].id = id;
}

int fw_title_hit(int x, int y)
{
    x /= gScale, y /= gScale;
    for (int i = 0; i < gNHot; i++)
        if (x >= gHot[i].x && y >= gHot[i].y && x < gHot[i].x + gHot[i].w && y < gHot[i].y + gHot[i].h) return gHot[i].id;
    return 0;
}

/* ------------------------------------------------------------ the hours */

typedef struct { int at; uint32_t top, mid, low, cloud, shade, haze; int light[3]; int stars; } Hour;

/* the tick of the day (night is 700 to 1100), the sky from its height down to
   the mountains, the clouds' bright and dark sides, the far land's colour,
   the light on the mountains, and how many stars there are */
static const Hour kHour[] = {
    {    0, 0x3f6fc0, 0x8fb4e0, 0xffd9a0, 0xfff4e0, 0xc8a8b8, 0xf0c8a0, { 280, 250, 226 },   0 },
    {   90, 0x3478d0, 0x7cb8ec, 0xd8ecf0, 0xffffff, 0xb4c8e0, 0xbcd4e4, { 262, 258, 250 },   0 },
    {  480, 0x3070cc, 0x78b4ec, 0xd4ecf4, 0xffffff, 0xb0c4e0, 0xb8d2e6, { 260, 256, 252 },   0 },
    {  600, 0x3c5cae, 0xa08cc0, 0xffc078, 0xffe8c0, 0xb07890, 0xe8b088, { 282, 230, 200 },   0 },
    {  680, 0x2c2c70, 0x9c4c80, 0xff7c48, 0xffa070, 0x6c3868, 0xa85c70, { 250, 170, 170 },  60 },
    {  760, 0x0c1030, 0x24245c, 0x5c3c78, 0x5c4c84, 0x201c44, 0x302c58, { 120, 118, 176 }, 256 },
    {  900, 0x060a22, 0x121a44, 0x2a2c60, 0x3c4474, 0x141838, 0x202650, { 100, 108, 170 }, 256 },
    { 1050, 0x0a1030, 0x222458, 0x54386c, 0x5c4c84, 0x201c44, 0x342e5c, { 118, 114, 172 }, 240 },
    { 1120, 0x242c70, 0x8c4c88, 0xff8c5c, 0xffa884, 0x6a3c70, 0xb06478, { 220, 160, 170 },  90 },
    { 1165, 0x3450a0, 0xb888b0, 0xffbc80, 0xffdcb4, 0xa87498, 0xe8a088, { 276, 216, 196 },   0 },
    { 1200, 0x3f6fc0, 0x8fb4e0, 0xffd9a0, 0xfff4e0, 0xc8a8b8, 0xf0c8a0, { 280, 250, 226 },   0 },
};

static Hour hour_at(float t)
{
    const int n = (int)(sizeof kHour / sizeof kHour[0]);
    Hour h;
    int k = 0, q;
    while (k < n - 2 && t >= (float)kHour[k + 1].at) k++;
    q = clampi((int)((t - (float)kHour[k].at) * 256 / (float)(kHour[k + 1].at - kHour[k].at)), 0, 256);
#define BETWEEN(f) h.f = mix(kHour[k].f, kHour[k + 1].f, q)
    BETWEEN(top), BETWEEN(mid), BETWEEN(low), BETWEEN(cloud), BETWEEN(shade), BETWEEN(haze);
#undef BETWEEN
    for (int i = 0; i < 3; i++) h.light[i] = kHour[k].light[i] + (kHour[k + 1].light[i] - kHour[k].light[i]) * q / 256;
    h.stars = kHour[k].stars + (kHour[k + 1].stars - kHour[k].stars) * q / 256;
    h.at = (int)t;
    return h;
}

/* ----------------------------------------------------------------- the sky */

static int smooth(int x, int y, uint32_t s)     /* noise 0..255, a lattice point every 256 */
{
    int ix = x >> 8, iy = y >> 8, fx = x & 255, fy = y & 255, a, b;
    fx = fx * fx * (768 - 2 * fx) >> 16, fy = fy * fy * (768 - 2 * fy) >> 16;
    a = (int)(hash2(ix, iy, s) & 255) * (256 - fx) + (int)(hash2(ix + 1, iy, s) & 255) * fx;
    b = (int)(hash2(ix, iy + 1, s) & 255) * (256 - fx) + (int)(hash2(ix + 1, iy + 1, s) & 255) * fx;
    return ((a >> 8) * (256 - fy) + (b >> 8) * fy) >> 8;
}

/* the ordered pattern that lets few colours pass into each other */
static inline int dither(int x, int y)
{
    static const uint8_t m[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    return m[(y & 3) * 4 + (x & 3)];
}

static void sky(const Canvas *c, const Hour *H, int w, int horizon, double secs, float sx, float sy, int sun, float mx, float my, int moon)
{
    for (int y = 0; y < horizon; y++) {
        for (int x = 0; x < w; x++) {
            /* bands of colour, their edges dithered */
            int q = y * 40 * 16 / horizon + dither(x, y), t = (q >> 4) * 256 / 40;
            uint32_t col = t < 140 ? mix(H->top, H->mid, t * 256 / 140) : mix(H->mid, H->low, (t - 140) * 256 / 116);
            uint32_t s = hash2(x, y, 0x57a2);
            if (H->stars && s % 260 == 0) {
                int tw = tri((int)(secs * 90) + (int)(s >> 12)) / 2 + 128;
                col = add(col, s & 0x100000 ? 0xffe8c0 : 0xd0e0ff, tw * H->stars >> 8);
            }
            if (sun) {
                float dx = (float)x - sx, dy = ((float)y - sy) * 1.15f, d2 = dx * dx + dy * dy;
                if (d2 < 260 * 260) {
                    float d = sqrtf(d2), near = 1 - d / 260;
                    int ray = 0;
                    if (d > 26 && sy > 0) {
                        /* rays, turning slowly */
                        float a = atan2f(dy, dx) * 9 / 3.14159f + (float)secs * 0.05f;
                        ray = (int)(fabsf(a - floorf(a) - 0.5f) * 2 * 60 * near);
                    }
                    col = add(col, 0xffb060, (int)(near * near * 150) + ray + dither(x, y) / 2);
                }
            }
            put(c, x, y, col);
        }
    }
    if (H->stars) /* the milky way, thin */
        for (int y = 0; y < horizon * 3 / 4; y++)
            for (int x = 0; x < w; x++) {
                int d = abs(x - w / 4 - y * 2), n;
                if (d > 90) continue;
                n = smooth(x * 9, y * 9, 0x99) - 90 - d;
                if (n > 0 && (n >> 3) > dither(x, y)) blend(c, x, y, 0x8c94d8, 46 * H->stars >> 8);
            }
    if (moon) { /* the moon that belongs to the rifts: ashen and cracked */
        int R = 21, X = (int)mx, Y = (int)my;
        for (int yy = -60; yy <= 60; yy++)
            for (int xx = -60; xx <= 60; xx++) {
                int d2 = xx * xx + yy * yy;
                if (d2 < 3600 && Y + yy < horizon) glow(c, X + xx, Y + yy, 0x7060c0, (3600 - d2) * 70 / 3600);
            }
        for (int yy = -R; yy <= R; yy++)
            for (int xx = -R; xx <= R; xx++) {
                int d2 = xx * xx + yy * yy, s;
                if (d2 > R * R || Y + yy >= horizon) continue;
                s = 196 - (xx + yy) * 2 - (d2 > (R - 2) * (R - 2) ? 26 : 0);
                if (smooth(xx * 48 + 4000, yy * 48 + 4000, 0x3007) > 150) s -= 30;
                put(c, X + xx, Y + yy, rgb(s + 6, s, s + 18));
            }
        for (int k = 0, x = X - 6, y = Y - R + 1; k < 9; k++) {
            int x2 = x + (int)(hash2(k, 1, 0x3008) % 7) - 2, y2 = y + 4;
            line(c, x, y, x2, y2, 0x281838, 256, 0);
            line(c, x, y, x2, y2, 0x9050e0, 120 + tri((int)(secs * 120) + k * 40) / 3, 1);
            if (k % 3 == 1) line(c, x2, y2, x2 + (k & 1 ? 6 : -5), y2 + 3, 0x3a2450, 256, 0);
            x = x2, y = y2;
        }
    }
    if (sun) {
        int X = (int)sx, Y = (int)sy;
        for (int yy = -19; yy <= 19; yy++)
            for (int xx = -19; xx <= 19; xx++) {
                int d2 = xx * xx + yy * yy;
                if (d2 <= 19 * 19 && Y + yy < horizon) put(c, X + xx, Y + yy, d2 < 15 * 15 ? 0xffffff : 0xfff8dc);
            }
    }
    /* clouds, in two heights, lit from where the sun is */
    for (int l = 0; l < 2; l++) {
        int top = l ? horizon * 34 / 100 : horizon * 4 / 100, tall = horizon * (l ? 60 : 44) / 100, drift = (int)(secs * (l ? 1.5 : 3.4) * 16);
        for (int y = 0; y < tall && top + y < horizon; y++) {
            int in = y * 255 / tall, thin = abs(in - 150) * (l ? 60 : 96) / 100;
            for (int x = 0; x < w; x++) {
                int u = (x * 16 + drift + l * 9000), n = (smooth(u / (l ? 5 : 4), y * (l ? 16 : 11), 0xc10d + (uint32_t)l) * 5 + smooth(u * 2 / 3, y * 34, 0xc20d) * 2 + smooth(u * 2, y * 90, 0xc30d)) >> 3;
                int d = n - thin - (l ? 104 : 128) + (dither(x, top + y) - 8) / 3, under, lit;
                if (d < 0) continue;
                /* thicker below: its dark side */
                under = (smooth(u / (l ? 5 : 4), (y - 5) * (l ? 16 : 11), 0xc10d + (uint32_t)l) * 5 + smooth(u * 2 / 3, (y - 5) * 34, 0xc20d) * 2 + smooth(u * 2, (y - 5) * 90, 0xc30d)) >> 3;
                lit = clampi((n - under) * 9 + 150, 0, 256) / 43 * 43;
                blend(c, x, top + y, mix(H->shade, H->cloud, lit), d < 6 ? 110 : d < 14 ? 180 : 226);
            }
        }
    }
}

/* ----------------------------------------------------------- the mountains */

/* two ranges, set up once for a width; pixels 0xAARRGGBB */
#define RANGE_H 150
static struct { int w; uint32_t *px[2]; } gRange;

static void ranges(int w)
{
    if (gRange.w == w) return;
    free(gRange.px[0]), free(gRange.px[1]);
    for (int l = 0; l < 2; l++) {
        uint32_t *p = gRange.px[l] = calloc((size_t)w * RANGE_H, 4);
        if (!p) continue;
        for (int pass = 0; pass < 3; pass++)
            for (int x = -60, k = 0; x < w + 60; k++) {
                uint32_t h = hash2(k, l * 7 + pass, 0x4a17);
                int big = pass == 0, num = l ? 16 : big ? 13 : 11, den = 16;
                const FwSprite *s = fw_spritef("range", big ? (int)(h % 5) : pass == 1 ? 4 + (int)(h % 3) : 6 + (int)(h % 4));
                /* the near range opens in the middle, where the sun comes up */
                int gap = l && big && abs(x - w * 72 / 100) < w / 8;
                /* they stand on a line that rises and falls */
                int foot = RANGE_H - 3 - (pass == 0 ? 16 : pass == 1 ? 7 : 0) - (int)(h >> 12 & 7) - smooth(x * 5, l * 512, 0x4a18) * 12 / 256;
                if (!s) return;
                if (!gap) {
                    int dw = s->w * num / den, dh = s->h * num / den, x0 = x - s->fx * num / den, y0 = foot - s->fy * num / den;
                    for (int yy = 0; yy < dh; yy++)
                        for (int xx = 0; xx < dw; xx++) {
                            uint32_t c = s->px[(size_t)(yy * den / num) * (size_t)s->stride + (size_t)(xx * den / num)];
                            if ((c >> 24) >= 128 && x0 + xx >= 0 && x0 + xx < w && y0 + yy >= 0 && y0 + yy < RANGE_H) p[(size_t)(y0 + yy) * (size_t)w + (size_t)(x0 + xx)] = c | 0xff000000u;
                        }
                }
                x += (big ? 92 : pass == 1 ? 74 : 52) * num / den + (int)(h >> 20) % 40;
            }
    }
    gRange.w = w;
}

static void mountains(const Canvas *c, const Hour *H, int w, int l, int foot)
{
    const uint32_t *p = gRange.px[l];
    if (!p) return;
    for (int y = 0; y < RANGE_H; y++)
        for (int x = 0; x < w; x++) {
            uint32_t s = p[(size_t)y * (size_t)w + (size_t)x];
            int air;
            if (!s) continue;
            /* the further away and the lower, the more air there is before it */
            air = (l ? 40 : 140) + y * (l ? 100 : 80) / RANGE_H + dither(x, y) / 2;
            put(c, x, foot - RANGE_H + y, mix(litc(s & 0xffffff, H->light), H->haze, air));
        }
}

/* --------------------------------------------------------- name and lights */

/* where the ampersand stands: right and left of the middle (art/tools/letters.py) */
#define AMP 10

/* the rift: where Grace and Dread meet, the sky has cracked. It opens as the
   name comes, from the top of the sky down to behind the mountains, and
   light comes through; the sky on one side of it is a little warmer, on the
   other a little stranger */
static void rift(const Canvas *c, int w, int horizon, double secs, int stars)
{
    double open = (secs - 0.7) / 1.6;
    int mid = w / 2 + AMP, x = mid * 16, reach;
    if (open <= 0) return;
    if (open > 1) open = 1;
    open = open * (2 - open);
    reach = (int)(horizon * open);
    for (int y = 0; y < horizon; y++)
        for (int xx = 0; xx < w; xx++) {
            int d = xx - mid, k = clampi(abs(d) / 6, 0, 34) + dither(xx, y) / 3;
            blend(c, xx, y, d < 0 ? 0xffc470 : 0x4c1c98, (int)(k * (d < 0 ? 0.8 : 1.5) * open));
        }
    for (int y = 0; y < reach; y++) {
        /* a crooked way down, the same every time; it narrows towards its ends */
        int turn = (int)(hash2(y / 11, 3, 0x21f7) % 27) - 13, near = y < horizon - y ? y : horizon - y;
        int beat = tri((int)(secs * 60) + y * 5) / 2, half, warm = 230 + beat / 10, cx;
        x += turn;
        x += (mid * 16 - x) / 40;                              /* it never strays far */
        cx = x / 16;
        half = clampi(1 + near / 34, 1, 4);
        for (int d = -46; d <= 46; d++) {
            int far = abs(d), g = (46 - far) * (46 - far) * (52 + stars / 6 + beat / 5) / (46 * 46);
            glow(c, cx + d, y, d < 0 ? 0xffc060 : 0x9050ff, g + dither(cx + d, y) / 3);
        }
        for (int d = -half; d <= half; d++)
            blend(c, cx + d, y, d < 0 ? 0xfff0c8 : d > 0 ? 0xd8c0ff : 0xffffff, abs(d) == half ? warm / 2 : warm);
        /* smaller cracks run out from it */
        if (y > 12 && y < horizon - 24 && hash2(y, 9, 0x21f8) % 19 == 0) {
            int side = hash2(y, 10, 0x21f8) & 1 ? 1 : -1, bx = cx, by = y, n = 3 + (int)(hash2(y, 11, 0x21f8) % 4);
            for (int k = 0; k < n; k++) {
                int nx = bx + side * (4 + (int)(hash2(y, k, 0x21f9) % 7)), nyy = by + 3 + (int)(hash2(y, k, 0x21fa) % 5);
                line(c, bx, by, nx, nyy, side < 0 ? 0xffe0a0 : 0xc8a8ff, (150 + beat / 3) * (n - k) / n, 1);
                bx = nx, by = nyy;
            }
        }
    }
    /* motes that rise out of it, gold to one side and violet to the other */
    for (int k = 0; k < 26 && open >= 1; k++) {
        double life = fmod(secs * 0.11 + (hash2(k, 1, 0x21fb) & 1023) / 1024.0, 1);
        int side = k & 1 ? 1 : -1, mx = mid + side * (int)(6 + life * (30 + (int)(hash2(k, 2, 0x21fb) % 90))) , my = horizon - (int)(hash2(k, 3, 0x21fb) % (uint32_t)(horizon * 2 / 3 + 1)) - (int)(life * 40);
        int a = (int)(life < 0.2 ? life * 1200 : (1 - life) * 300);
        glow(c, mx, my, side < 0 ? 0xffd880 : 0xb890ff, a), glow(c, mx + 1, my, side < 0 ? 0xffd880 : 0xb890ff, a / 3), glow(c, mx, my + 1, side < 0 ? 0xffd880 : 0xb890ff, a / 3);
    }
}

static void name(const Canvas *c, int w, int y, double secs, int day)
{
    const FwSprite *s = fw_sprite("title_name");
    double seen = (secs - 0.9) / 2.2;
    int x0, sweep = (int)(fmod(secs, 11) * 420) - 500;
    if (!s || seen <= 0) return;
    x0 = (w - s->w) / 2;
    if (seen > 1) seen = 1;
    /* something dark behind it, so that it stands out before a bright sky */
    for (int yy = -26; yy < s->h + 40; yy++)
        for (int xx = -60; xx < s->w + 60; xx++) {
            int dx = xx < 30 ? 30 - xx : xx > s->w - 30 ? xx - s->w + 30 : 0, dy = yy < 26 ? 26 - yy : yy > s->h - 12 ? yy - s->h + 12 : 0;
            int d = 70 - (int)sqrtf((float)(dx * dx * 3 / 5 + dy * dy * 2));
            if (d > 0) blend(c, x0 + xx, y + yy, 0x0c0a24, (int)(d * (day ? 1.25 : 1.0) * seen));
        }
    for (int yy = 0; yy < s->h; yy++)
        for (int xx = 0; xx < s->w; xx++) {
            uint32_t p = s->px[(size_t)yy * (size_t)s->stride + (size_t)xx];
            int g;
            if ((p >> 24) < 128) continue;
            p &= 0xffffff;
            /* it comes out of the light, grain by grain, from the middle */
            if (seen < 1) {
                int at = (int)(hash2(xx / 2, yy / 2, 0x7171) % 100) + abs(xx - s->w / 2) * 90 / s->w, now = (int)(seen * 160);
                if (at > now) continue;
                if (at > now - 12) p = 0xfffbe8;
            }
            g = 30 - abs(xx + yy - sweep);
            if (g > 0) p = add(p, 0xfff4d0, g * 7);
            put(c, x0 + xx, y + yy, p);
        }
}

/* eight lights over the name, each in the colour of its god, joined as a
   constellation is */
static void eight(const Canvas *c, int w, int y, double secs, int stars)
{
    int px = 0, py = 0;
    double seen = secs - 2.4;
    for (int k = 0; k < 8; k++) {
        const FwDeity *D = &fw_deities[D_MAREN + k];
        static const int8_t up[8] = { 0, 14, 7, 21, 17, 26, 10, 3 };
        int x = w / 2 - 245 + k * 70, yy = y - up[k] / 2 - 4, on = clampi((int)((seen - k * 0.16) * 400), 0, 256), pulse = tri((int)(secs * 70) + k * 97) / 4;
        uint32_t col = mix(rgb(D->r, D->g, D->b), 0xffffff, 70);
        if (on <= 0) return;
        if (k) line(c, px, py, x, yy, 0xd8d0ff, (34 + stars / 6) * on >> 8, 0);
        for (int j = -7; j <= 7; j++)
            for (int i = -7; i <= 7; i++) {
                int d2 = i * i + j * j;
                if (d2 < 50) glow(c, x + i, yy + j, col, (50 - d2) * (3 + pulse / 24) * on >> 8);
            }
        for (int j = 1; j < 5; j++) {
            int t = (240 - j * 46) * on >> 8;
            blend(c, x + j, yy, col, t), blend(c, x - j, yy, col, t), blend(c, x, yy + j, col, t), blend(c, x, yy - j, col, t);
        }
        for (int j = 0; j < 9; j++) blend(c, x + j % 3 - 1, yy + j / 3 - 1, j == 4 ? 0xffffff : mix(col, 0xffffff, 120), j == 4 || j & 1 ? on : on / 2);
        px = x, py = yy;
    }
}

static void spaced(const Canvas *c, int font, int x, int y, const char *s, uint32_t col, int gap)
{
    char one[2] = { 0 };
    for (; *s; s++) {
        one[0] = *s;
        for (int k = 0; k < 4; k++) tx(c, font, x + (k == 0) - (k == 1), y + (k == 2) * 1 - (k == 3), one, 0x140a18);
        tx(c, font, x, y, one, col);
        x += tx_w(font, one) + gap;
    }
}

/* ---------------------------------------------------------------- the menu */

static void outlined(const Canvas *c, int font, int x, int y, const char *s, uint32_t col)
{
    for (int k = 0; k < 9; k++) if (k != 4) tx(c, font, x + k % 3 - 1, y + k / 3 - 1, s, 0x100818);
    tx(c, font, x + 1, y + 2, s, 0x100818);
    tx(c, font, x, y, s, col);
}

static void menu(const Canvas *c, const FwPages *p, int w, int h, double secs)
{
    static const struct { const char *name, *what; int id; } m[] = {
        { "Continue", "Back to the world you left.", PB_CONTINUE },
        { "First World", "Shown the way by the hand. Ten minutes.", PB_GUIDE },
        { "Pantheon", "A match between gods, people or the computer's, for the most Glory.", PB_MATCH },
        { "The Long Night", "Ten nights, each worse. Bring a town through to dawn, alone or together.", PB_NIGHT },
        { "Free Play", "Every power, nothing locked, no one winning. One god or all of them.", PB_FREE },
        { "Trials", "Twelve set challenges.", PB_TRIALS },
        { "Join a Game", "One that someone else is hosting.", PB_JOIN },
    };
    static const struct { const char *name, *what; int id; } foot[] = {
        { "Open a World", "One you saved.", PB_OPEN }, { "Deeds", "What you have done so far.", PB_DEEDS }, { "How to Play", "The whole of it, in a few pages.", PB_HELP },
    };
    int from = p->can_continue ? 0 : 1, n = 7 - from, step = h >= 420 ? 25 : 22, y = h - 46 - n * step, seen = clampi((int)((secs - 0.5) * 300), 0, 256), x;
    const char *what = NULL;
    /* the land grows dark on this side */
    for (int yy = y - 46; yy < h; yy++)
        for (int xx = 0; xx < 380 && xx < w; xx++) {
            int t = 240 * (380 - xx) / 380, up = yy - (y - 46);
            if (up < 60) t = t * up / 60;
            blend(c, xx, yy, 0x0a0818, (t + dither(xx, yy) / 2) * seen >> 8);
        }
    /* and along the foot, where the small words stand */
    for (int yy = 0; yy < 52; yy++)
        for (int xx = 0; xx < w; xx++) blend(c, xx, h - 1 - yy, 0x0a0818, ((yy < 30 ? 190 : (52 - yy) * 190 / 22) + dither(xx, yy) / 3) * seen >> 8);
    for (int i = 0; i < n; i++) {
        int k = i + from, on = p->hover == m[k].id, in = clampi((int)((secs - 0.6 - i * 0.07) * 700), 0, 256), dx = (256 - in) / 9 + (p->down == m[k].id && on ? 1 : 0);
        int yy = y + i * step;
        if (in <= 0) continue;
        hot(18, yy - 2, 224, step, m[k].id);
        if (on) {
            what = m[k].what;
            for (int xx = 0; xx < 236; xx++)
                for (int q = 0; q < step - 2; q++) blend(c, 20 + xx, yy - 1 + q, 0x7a4a20, (236 - xx) * 150 / 236);
            for (int xx = 0; xx < 220; xx++) blend(c, 20 + xx, yy - 1, 0xffd878, (220 - xx) * 230 / 220), blend(c, 20 + xx, yy + step - 4, 0xffd878, (220 - xx) * 230 / 220);
            for (int q = -4; q <= 4; q++)
                for (int r = -(4 - abs(q)); r <= 4 - abs(q); r++) put(c, 28 + r, yy + step / 2 - 2 + q, abs(q) + abs(r) == 4 ? 0x5a2c10 : q + r < 0 ? 0xfff4c8 : 0xf0b848);
        }
        outlined(c, 2, 40 + dx, yy + (step - 20) / 2, m[k].name, on ? 0xffffff : 0xf4e6c6);
    }
    x = w - 20;
    for (int i = 2; i >= 0; i--) {
        int on = p->hover == foot[i].id, tw = tx_w(1, foot[i].name);
        x -= tw;
        if (on) what = foot[i].what;
        if (secs > 0.9) {
            outlined(c, 1, x, h - 24, foot[i].name, on ? 0xffffff : 0xf0dcb4);
            if (on) for (int xx = 0; xx < tw; xx++) put(c, x + xx, h - 10, 0xffd878);
            hot(x - 8, h - 30, tw + 16, 26, foot[i].id);
        }
        x -= 26;
    }
    if (what) outlined(c, 0, 22, h - 23, what, 0xffe6ac);
}

/* ----------------------------------------------------------------- all of it */

static FwView gSeen;

int fw_title_view(FwView *v)
{
    *v = gSeen;
    return gSeen.zoom > 0;
}

static int day_of(int stars) { return stars > 100 ? 0 : 46; }

void fw_title_draw(const FwWorld *stage, const FwPages *p, int choose, uint32_t *px, int stride, int W, int H, int threads, double secs, uint32_t frame)
{
    static uint32_t *low;
    static int lw, lh;
    int s = (H + 160) / 480, w, h, horizon, ny, day;
    float t, up;
    Canvas C, *c = &C;
    FwView v;
    Hour now;
    if (s > W / 620) s = W / 620;
    if (s < 1) s = 1;
    w = W / s, h = H / s;
    if (!low || w != lw || h != lh) {
        free(low);
        low = malloc((size_t)w * (size_t)h * 4), lw = w, lh = h;
        if (!low) return;
    }
    gScale = s, gNHot = 0;
    C = (Canvas){ low, w, 0, 0, w, h };
    t = (float)(stage->tick % FW_DAY);
    now = hour_at(t);
    horizon = h * 42 / 100;
    ranges(w);
    /* the land */
    memset(&v, 0, sizeof v);
    v.y = horizon, v.w = w, v.h = h - horizon, v.zoom = 16, v.threads = threads, v.no_hud = 1, v.no_names = 1, v.backdrop = 1;
    v.cam_x = clampi(STAGE_X - w * 54 / 100 / 16, 0, stage->w - w / 16 - 1);
    v.cam_y = clampi(STAGE_Y - v.h * 40 / 100 / 16, 0, stage->h - v.h / 16 - 1);
    fw_render_map(stage, &v, low, w, frame);
    gSeen = v;
    /* its far end fades into the air */
    for (int y = 0; y < 96 && horizon + y < h; y++)
        for (int x = 0; x < w; x++) blend(c, x, horizon + y, now.haze, (96 - y) * (96 - y) * 190 / 9216 + dither(x, y) / 2);
    /* the sun goes from behind the mountains, over the name, to the other side */
    up = (t < 700 ? t + 90 : t - 1110) / 780;                    /* 0 rising, 1 setting */
    {
        int sun = up > -0.04f && up < 1.04f;
        float a = up * 3.14159f, sx = (float)w * (0.72f + 0.25f * up), sy = (float)horizon - 30 - sinf(a) * (float)horizon * 0.70f;
        float mu = (t - 690) / 430, mx = (float)w * (0.05f + 0.12f * mu), my = (float)horizon * 0.62f - sinf(mu * 3.14159f) * (float)horizon * 0.40f;
        C.y1 = horizon + 30;
        sky(c, &now, w, horizon, secs, sx, sy, sun, mx, my, t > 720 && t < 1130);
        rift(c, w, horizon, secs, now.stars);
        mountains(c, &now, w, 0, horizon + 2);
        mountains(c, &now, w, 1, horizon + 16);
        C.y1 = h;
        /* mist in the valleys between the two, drifting */
        for (int y = -34; y < 40; y++)
            for (int x = 0; x < w; x++) {
                int n = smooth(x * 5 + (int)(secs * 60), y * 22 + 9000, 0x3157) + smooth(x * 13 - (int)(secs * 40), y * 40, 0x3158) / 3;
                int thin = y < 4 ? (4 - y) * 5 : (y - 4) * 5, k = (n - 60 - thin) / 14 * 14 + dither(x, horizon + y);
                if (k > 0) blend(c, x, horizon + 10 + y, mix(now.haze, 0xffffff, day_of(now.stars)), k > 190 ? 190 : k);
            }
    }
    day = now.stars < 40;
    ny = h * 9 / 100 + 4;
    if (w >= 600) {
        name(c, w, ny, secs, day);
        eight(c, w, ny - 2, secs, now.stars);
        if (secs > 2.6) {
            const char *sub = "THE EIGHTFOLD SKY";
            int sw = 16 * 5, k = clampi((int)((secs - 2.6) * 300), 0, 256), yy = ny + 86;
            for (const char *q = sub; *q; q++) { char one[2] = { *q, 0 }; sw += tx_w(1, one); }
            if (k > 128) spaced(c, 1, (w - sw) / 2, yy, sub, 0xffe4a8, 5);
            for (int xx = 0; xx < 90 * k / 256; xx++) {
                int f = (90 - xx) * 230 / 90;
                blend(c, w / 2 - sw / 2 - 12 - xx, yy + 7, 0xffd070, f), blend(c, w / 2 + sw / 2 + 12 + xx, yy + 7, 0xffd070, f);
                blend(c, w / 2 - sw / 2 - 12 - xx, yy + 8, 0x140a18, f / 2), blend(c, w / 2 + sw / 2 + 12 + xx, yy + 8, 0x140a18, f / 2);
            }
        }
    }
    if (choose) menu(c, p, w, h, secs);
    /* out of the dark */
    if (secs < 1.6) {
        int d = 256 - clampi((int)(secs * 160), 0, 256);
        for (int i = 0; i < w * h; i++) low[i] = mix(low[i], 0x04040c, d);
    }
    for (int y = 0; y < H; y++) {
        uint32_t *to = px + (size_t)y * (size_t)stride;
        const uint32_t *from = low + (size_t)(y / s < h ? y / s : h - 1) * (size_t)w;
        if (y % s && y / s < h) {
            memcpy(to, to - stride, (size_t)W * 4);
            continue;
        }
        for (int x = 0; x < W; x++) to[x] = from[x / s < w ? x / s : w - 1];
    }
}
