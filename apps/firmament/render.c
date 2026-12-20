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

/* ---------------------------------------------------------------- sprites */

typedef struct {
    const char *rows[12];
    int w, h;
} Sprite;

/* letters are colours: see sprite_colour (per kind) */
static const Sprite kPerson[2] = {
    { { "..hhh..", ".hsssh.", "..sks..", ".ccccc.", "s.ccc.s", "..ccc..", "..l.l..", ".ll.ll." }, 7, 8 },
    { { "..hhh..", ".hsssh.", "..sks..", ".ccccc.", ".sccc.s", "..ccc..", "...ll..", "..ll..." }, 7, 8 },
};
static const Sprite kSylvanS[2] = {
    { { "..hhh..", "shsssh.", "..sks..", ".ccccc.", "s.ccc.s", "..ccc..", "..l.l..", ".ll.ll." }, 7, 8 },
    { { "..hhh..", "shsssh.", "..sks..", ".ccccc.", ".sccc.s", "..ccc..", "...ll..", "..ll..." }, 7, 8 },
};
static const Sprite kStoutS[2] = {
    { { ".......", "..aaa..", ".hsssh.", ".hhhhh.", "sccccs.", ".ccccc.", ".l...l.", "ll...ll" }, 7, 8 },
    { { ".......", "..aaa..", ".hsssh.", ".hhhhh.", ".ccccs.", "sccccc.", "..l.l..", ".ll.ll." }, 7, 8 },
};
static const Sprite kGrimS[2] = {
    { { "..hhh..", ".sssss.", ".sksks.", ".swsws.", "sccccc.", "s.ccc.s", "..l.l..", ".ll.ll." }, 7, 8 },
    { { "..hhh..", ".sssss.", ".sksks.", ".swsws.", ".ccccc.", "s.ccc..", "...ll..", "..ll..." }, 7, 8 },
};
static const Sprite kSheep[2] = {
    { { "........", "........", "..wwwww.", ".wwwwwwk", ".wwwwwwk", "..wwwww.", "..k..k..", "........" }, 8, 8 },
    { { "........", "........", "..wwwww.", ".wwwwwwk", ".wwwwwwk", "..wwwww.", "...k..k.", "........" }, 8, 8 },
};
static const Sprite kDeer[2] = {
    { { "......a.", ".....aa.", "......bb", ".bbbbbbk", "bbbbbbb.", ".bbbbb..", ".b...b..", ".b...b.." }, 8, 8 },
    { { "......a.", ".....aa.", "......bb", ".bbbbbbk", "bbbbbbb.", ".bbbbb..", "..b.b...", "..b.b..." }, 8, 8 },
};
static const Sprite kWolf[2] = {
    { { "........", "......gg", ".....ggk", "gggggggw", ".gggggg.", ".ggggg..", ".g...g..", ".g...g.." }, 8, 8 },
    { { "........", "......gg", ".....ggk", "gggggggw", ".gggggg.", ".ggggg..", "..g.g...", "..g.g..." }, 8, 8 },
};
static const Sprite kBear[2] = {
    { { "........", ".....bb.", "....bbbb", ".bbbbbbk", "bbbbbbbb", "bbbbbbb.", ".bb..bb.", ".bb..bb." }, 8, 8 },
    { { "........", ".....bb.", "....bbbb", ".bbbbbbk", "bbbbbbbb", "bbbbbbb.", "..bbbb..", "..b..b.." }, 8, 8 },
};
static const Sprite kSkeleton[2] = {
    { { "..www..", ".wkwkw.", "..www..", "...w...", ".wwwww.", "w.www.w", "..w.w..", ".w...w." }, 7, 8 },
    { { "..www..", ".wkwkw.", "..www..", "...w...", ".wwwww.", ".wwww.w", "...ww..", "..w.w.." }, 7, 8 },
};
static const Sprite kZombie[2] = {
    { { "..hhh..", ".sssss.", ".sksrs.", "..sss..", "ssccc..", "..cccss", "..l.l..", ".ll.l.." }, 7, 8 },
    { { "..hhh..", ".sssss.", ".srsks.", "..sss..", "ssccc..", "..cccss", "...ll..", "..l.l.." }, 7, 8 },
};
static const Sprite kDemon[2] = {
    { { "a.....a", ".a.r.a.", "..rrr..", ".ryryr.", "rrrrrrr", "r.rrr.r", "..r.r..", ".kk.kk." }, 7, 8 },
    { { "a.....a", ".a.r.a.", "..rrr..", ".ryryr.", ".rrrrrr", "rrrrr.r", "...rr..", "..kk.k." }, 7, 8 },
};
static const Sprite kRime[2] = {
    { { "..c.c..", ".ccccc.", ".cwcwc.", "ccccccc", "c.ccc.c", "c.ccc.c", "..c.c..", ".cc.cc." }, 7, 8 },
    { { "..c.c..", ".ccccc.", ".cwcwc.", "ccccccc", ".cccc.c", "c.ccc..", "...cc..", "..cc.c." }, 7, 8 },
};
static const Sprite kDragon[2] = {
    { { "aa......aa..", ".aaa..aaa...", "..aaaaaa....", "...gggggg.gg", "..ggggggggyk", ".gggggggg...",
        "g..g..g.....", "............" }, 12, 8 },
    { { "............", "............", "...gggggg.gg", "..ggggggggyk", ".gaaaaaag...", "gaa.aa..aa..",
        "aa.......a..", "............" }, 12, 8 },
};
static const Sprite kVisitor[2] = {
    { { "....cccc....", "...cwwwwc...", ".ssssssssss.", "ssyssyssysss", ".ssssssssss.", "............" }, 12, 6 },
    { { "....cccc....", "...cwwwwc...", ".ssssssssss.", "sssysssyssys", ".ssssssssss.", "............" }, 12, 6 },
};
static const Sprite kTitan[2] = {
    { { "..sss..", ".syyys.", ".sssss.", "sssssss", "s.sss.s", "s.sss.s", "..s.s..", ".ss.ss." }, 7, 8 },
    { { "..sss..", ".syyys.", ".sssss.", "sssssss", ".ssss.s", "s.sss..", "...ss..", "..ss.s." }, 7, 8 },
};
static const Sprite kBoat[2] = {
    { { "...w....", "...ww...", "...www..", "...w....", "bbbbbbbb", ".bbbbbb.", "........" }, 8, 7 },
    { { "...w....", "...ww...", "...www..", "...w....", "bbbbbbbb", ".bbbbbb.", "........" }, 8, 7 },
};

/* a people's colours: skin, hair, clothes */
static const uint32_t kRaceSkin[5] = { 0, 0xf0c8a0, 0xf4d8b8, 0xe0b090, 0x7aa050 };
static const uint32_t kRaceHair[5] = { 0, 0x6a4020, 0xe8d070, 0xa04020, 0x202020 };
static const uint32_t kRaceCloth[5] = { 0, 0xc83c32, 0x3caa50, 0xc8962a, 0x8246be };

static const Sprite *sprite_of(int kind, int frame)
{
    frame &= 1;
    switch (kind) {
    case K_FOLK: return &kPerson[frame];
    case K_SYLVAN: return &kSylvanS[frame];
    case K_STOUT: return &kStoutS[frame];
    case K_GRIM: return &kGrimS[frame];
    case K_SHEEP: return &kSheep[frame];
    case K_DEER: return &kDeer[frame];
    case K_WOLF: return &kWolf[frame];
    case K_BEAR: return &kBear[frame];
    case K_SKELETON: return &kSkeleton[frame];
    case K_ZOMBIE: return &kZombie[frame];
    case K_DEMON: return &kDemon[frame];
    case K_RIME: return &kRime[frame];
    case K_DRAGON: return &kDragon[frame];
    case K_VISITOR: return &kVisitor[frame];
    case K_TITAN: return &kTitan[frame];
    case K_BOAT: return &kBoat[frame];
    }
    /* until each has its own picture (stage 3) */
    if (FW_IS_ANIMAL(kind)) return &kSheep[frame];
    if (FW_IS_GREAT(kind)) return &kDragon[frame];
    if (FW_IS_MONSTER(kind)) return &kDemon[frame];
    if (kind == K_CARAVAN) return &kBoat[frame];
    return NULL;
}

static uint32_t sprite_colour(int kind, int race, uint32_t cloth, char k)
{
    switch (k) {
    case 'k': return 0x141414;
    case 'w': return kind == K_SKELETON ? 0xe8e4d0 : 0xf4f4f4;
    case 'r': return kind == K_DEMON ? 0xc0201c : 0xb02020;
    case 'y': return kind == K_TITAN ? 0xffd040 : 0xf8e040;
    case 'a': return kind == K_DEMON ? 0x302020 : kind == K_DRAGON ? 0x8a2020 : kind == K_STOUT ? 0x909098 : 0xb08a50;
    case 'b': return kind == K_BOAT ? 0x7a4a24 : kind == K_BEAR ? 0x6a4428 : 0xa06a38;
    case 'g': return kind == K_DRAGON ? 0x3a8a3a : 0x80808a;
    case 'c': return kind == K_RIME ? 0xa0d8f0 : kind == K_VISITOR ? 0x80e0ff : kind == K_ZOMBIE ? 0x506a40 : cloth;
    case 's':
        if (kind == K_ZOMBIE) return 0x8aa070;
        if (kind == K_TITAN) return 0x8a8a90;
        if (kind == K_VISITOR) return 0xa8b0b8;
        return kRaceSkin[race];
    case 'h': return kind == K_ZOMBIE ? 0x3a3020 : kRaceHair[race];
    case 'l': return 0x3c2a1e;
    }
    return 0;
}

/* a sprite, its feet at (fx, fy), u pixels a sprite pixel; flip faces it left */
static void draw_sprite(const Canvas *c, const Sprite *s, int fx, int fy, int u, int flip, int kind, int race,
                        uint32_t cloth, int flash, uint32_t tint, int tint_t)
{
    int ox = fx - s->w * u / 2, oy = fy - s->h * u;
    for (int r = 0; r < s->h; r++) {
        const char *row = s->rows[r];
        int len = (int)strlen(row);
        for (int i = 0; i < len; i++) {
            char k = row[flip ? len - 1 - i : i];
            uint32_t col;
            if (k == '.')
                continue;
            col = sprite_colour(kind, race, cloth, k);
            if (tint_t) col = mix(col, tint, tint_t);
            if (flash) col = mix(col, 0xffffff, 170);
            for (int yy = 0; yy < u; yy++)
                for (int xx = 0; xx < u; xx++)
                    put(c, ox + i * u + xx, oy + r * u + yy, col);
        }
    }
}

/* ------------------------------------------------------------- particles */

enum { PT_SPARK, PT_SMOKE, PT_BLOOD, PT_DUST, PT_DROP, PT_ACID, PT_MOTE, PT_EMBER, PT_RING, PT_BOLT, PT_BEAM,
       PT_CLOUD, PT_PRAYER };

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

static uint32_t tile_colour(const FwWorld *w, int x, int y, int lx, int ly, int z, uint32_t frame)
{
    const FwTile *t = fw_ctile(w, x, y);
    uint32_t h = hash2(x, y, 0xabc);
    uint32_t c = kTerrain[t->terrain];
    int v = (int)(h & 7) - 4;
    switch (t->terrain) {
    case T_DEEP: case T_SHALLOW: {
        /* depth, rolling light, and foam on the shore */
        int wave = tri((x * 37 + y * 23) + (int)frame * 6 + (lx + ly) * 8);
        c = mix(0x0c2458, 0x3a78c4, clampi((t->height - 20) * 256 / 70, 0, 256));
        c = add(c, 0x203a60, wave / 8);
        if (t->terrain == T_SHALLOW && tri((int)frame * 5 + (int)(h & 255)) > 150)
            for (int d = 0; d < 4; d++) {
                int nx = x + (d == 0) - (d == 1), ny = y + (d == 2) - (d == 3);
                if (fw_in(w, nx, ny)) {
                    int tt = fw_ctile(w, nx, ny)->terrain;
                    if (tt != T_DEEP && tt != T_SHALLOW && tt != T_ICE) {
                        c = mix(c, 0xe8f4ff, 60);
                        break;
                    }
                }
            }
        v = 0;
        break;
    }
    case T_LAVA:
        c = mix(0xb02808, 0xffc030, tri((int)(h & 511) + (int)frame * 12 + (lx - ly) * 20));
        v = 0;
        break;
    case T_FOREST:
        /* trees: a dark crown in the tile */
        if (z >= 3) {
            int cx = z / 2 + (int)(h % 3) - 1, cy = z / 2;
            int d2 = (lx - cx) * (lx - cx) + (ly - cy) * (ly - cy);
            c = d2 <= z * z / 5 ? (ly < cy ? 0x3a8a3a : 0x225a24) : 0x4a9a3a;
            if (ly >= z - 1 && lx == cx) c = 0x5a3a20;
        }
        break;
    case T_FARM:
        if (z >= 3 && ((ly + (int)(h & 1)) & 1)) c = 0xb08a30;
        break;
    case T_SNOW: case T_ICE:
        if (z >= 3 && ((lx * 7 + ly * 3 + (int)h) % 11) == 0) c = 0xffffff;
        break;
    case T_SWAMP:
        if (z >= 3 && ((lx + ly * 2 + (int)h) % 5) == 0) c = 0x2a4a5a;
        break;
    }
    c = biome_tint(c, t->terrain, t->biome);
    /* relief: light from the north-west */
    if (t->terrain != T_DEEP && t->terrain != T_SHALLOW && t->terrain != T_LAVA && x > 0 && y > 0) {
        int dh = (int)t->height - (int)fw_ctile(w, x - 1, y - 1)->height;
        v += clampi(dh * 2, -12, 12);
    }
    c = shade(c, v);
    if ((t->flags & TF_ROAD) && z >= 2 && (z < 3 || (lx > 0 && ly > 0 && lx < z - 1 && ly < z - 1)))
        c = mix(c, 0x7a5a36, z < 3 ? 120 : 190);
    if (z >= 4 && (t->flags & (TF_ORE | TF_GOLD)) && lx == (int)(h % (uint32_t)z) && ly == (int)((h >> 4) % (uint32_t)z))
        c = t->flags & TF_GOLD ? 0xffd700 : 0xb0b8c8;
    if (t->wet && t->terrain != T_DEEP && t->terrain != T_SHALLOW)
        c = mix(c, 0x2a4a80, t->wet / 5);
    if (t->acid)
        c = mix(c, 0x80d020, t->acid / 4);
    if (t->fire) {
        int f = tri((int)(h & 511) + (int)frame * 40 + ly * 60);
        c = mix(0xd02000, 0xffe060, f);
        if (z >= 3 && ly < z / 3) c = mix(c, 0xff8000, 120);
    }
    /* cloud shadows drifting by: smooth noise, moving east */
    {
        int px = (x * z + lx) * 16 / z + (int)frame * 2, py = (y * z + ly) * 16 / z;
        int gx = px >> 9, gy = py >> 9, fx = px & 511, fy = py & 511;
        int a = (int)(hash2(gx, gy, 77) & 255), b = (int)(hash2(gx + 1, gy, 77) & 255);
        int cc = (int)(hash2(gx, gy + 1, 77) & 255), d = (int)(hash2(gx + 1, gy + 1, 77) & 255);
        int top = a + (b - a) * fx / 512, bot = cc + (d - cc) * fx / 512, n = top + (bot - top) * fy / 512;
        if (n > 170)
            c = shade(c, -(n - 170) / 4);
    }
    return c;
}

/* buildings, 8x8 */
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
    case 'g': return (frame / 8) & 1 ? 0xffe080 : 0xf0c860;   /* lit windows */
    case 's': return 0xa0a0a8;
    case 'k': return 0x3a3430;
    case 'p': return 0x6a2a7a;
    case 'P': return 0x9a3aa8;
    case 'm': return mix(0xd060e0, 0xff90ff, tri((int)frame * 20));
    case 'b': return 0x7a4a24;
    case 'o': return (frame / 4) & 1 ? 0xff9020 : 0xffd040;     /* the forge */
    case 'y': return mix(god, 0xffffff, tri((int)frame * 10) / 3);
    }
    return 0;
}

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
    int z = v->zoom;
    for (int sy = b->y0; sy < b->y1; sy++) {
        uint32_t *row = b->px + (size_t)(v->y + sy) * (size_t)b->stride + v->x;
        int wy = sy + b->oy, ty = v->cam_y + fdiv(wy, z), ly = wy - fdiv(wy, z) * z;
        for (int sx = 0; sx < v->w; sx++) {
            int wx = sx + b->ox, tx = v->cam_x + fdiv(wx, z), lx = wx - fdiv(wx, z) * z;
            uint32_t c;
            const FwTile *t;
            if (!fw_in(w, tx, ty)) {
                row[sx] = add(0x0a1a3e, 0x1a2a50, tri(sx + sy + (int)b->frame) / 8);
                continue;
            }
            t = fw_ctile(w, tx, ty);
            c = tile_colour(w, tx, ty, lx, ly, z, b->frame);
            if (t->building && !t->fire) {
                if (z >= 4) {
                    char k = kBuild[t->building][ly * 8 / z][lx * 8 / z];
                    if (k != '.') {
                        uint32_t roof = 0xa8402c, gc = 0xffd040;
                        if (t->village) {
                            static const uint32_t roofs[5] = { 0xa8402c, 0xa8402c, 0x4a8a3a, 0x8a6a3a, 0x5a4a6a };
                            const FwVillage *vl = &w->vil[t->village - 1];
                            roof = roofs[vl->race < 5 ? vl->race : 0];
                            if (vl->patron) gc = fw_god_colour[(vl->patron - 1) % FW_MAX_GODS];
                        }
                        c = build_colour(k, roof, gc, b->frame + (uint32_t)(tx * 3));
                    }
                } else {
                    static const uint32_t dots[BL_COUNT] = { 0, 0xb06a3a, 0xc07a4a, 0xd8c090, 0xa0a0a8, 0x4a4440,
                                                             0x9a3aa8, 0xffd040, 0xffe080, 0xfff0b0, 0xc09050, 0x505050,
                                                             0x8a6a3a, 0x606060, 0x8a3030, 0xd0a040, 0x7a4a24, 0xb0a0c0,
                                                             0x909098 };
                    c = dots[t->building < BL_COUNT ? t->building : 0];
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

static void draw_creatures(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy, uint32_t frame)
{
    int z = v->zoom, u = z >= 6 ? 2 : 1;
    for (int i = 0; i < w->ncr; i++) {
        const FwCreature *k = &w->cr[i];
        int sx, sy, race = FW_IS_PERSON(k->kind) ? k->kind : 0;
        uint32_t cloth = race ? kRaceCloth[race] : 0, tint = 0;
        int tint_t = 0;
        if (!k->kind || k->x < 0)
            continue;
        to_screen(v, k->x + 0.5f, k->y + 0.5f, ox, oy, &sx, &sy);
        if (sx < c->x0 - 60 || sy < c->y0 - 60 || sx > c->x1 + 60 || sy > c->y1 + 200)
            continue;
        if (race && k->village) {
            const FwVillage *vl = &w->vil[k->village - 1];
            if (vl->kingdom) {
                const FwKingdom *K = &w->kin[vl->kingdom - 1];
                cloth = (uint32_t)(K->r << 16 | K->g << 8 | K->b);
            }
        }
        if (v->overlay == OV_PLAGUE) {
            if (k->strain)
                disc(c, sx, sy, z < 3 ? 1 : 2, strain_colour(k->strain), 255, 1);
            continue;
        }
        if (k->strain) tint = 0x70c040, tint_t = 90;
        if (k->traits & TR_MAD) tint = 0xb040c0, tint_t = 70;
        if (k->kind == K_TORNADO) {
            /* a funnel, spinning, wider at the top; it grows over the sea */
            int hgt = (6 + k->level * 2) * z;
            for (int yy = 0; yy < hgt; yy++) {
                int wdt = z / 2 + yy * (2 + k->level) * z / (2 * hgt) + 1;
                int sway = (int)(sinf((float)(yy + (int)frame * 3) * 0.25f) * (float)z * 0.6f);
                for (int xx = -wdt; xx <= wdt; xx++) {
                    int stripe = tri((xx * 40) + (int)frame * 30 + yy * 12);
                    blend(c, sx + xx + sway, sy - yy, stripe > 128 ? 0xd8d8e0 : 0x8a8a9a, 150);
                }
            }
            continue;
        }
        if (k->kind == K_METEOR || k->kind == K_SUNFALL) {
            /* falling from the north-east; it lands when carry reaches 0 */
            int up = k->carry * z * (k->kind == K_SUNFALL ? 3 : 2);
            int mx = sx + up / 2, my = sy - up, r = k->kind == K_SUNFALL ? 2 + z : 1 + z / 2;
            for (int s = 0; s < 14; s++)
                disc(c, mx + s * z / 2, my - s * z, r - s / 5 > 0 ? r - s / 5 : 1,
                     k->kind == K_SUNFALL ? 0xfff0a0 : 0xff8030, 220 - s * 14, 1);
            disc(c, mx, my, r, 0xffffff, 255, 1);
            if ((frame / 4) & 1)
                ring(c, sx, sy, (k->kind == K_SUNFALL ? 14 : 3 + k->level) * z, 0, 0xff4020, 140);
            continue;
        }
        if (z < 4) {
            /* too small for a figure: a mark */
            uint32_t col = race ? cloth : FW_IS_MONSTER(k->kind) ? 0xe02020 : k->kind == K_BOAT ? 0x7a4a24 : 0xe8e8e8;
            int s = k->kind >= K_DRAGON ? 2 : 1;
            fill(c, sx - s / 2, sy - s / 2, s + (z > 2), s + (z > 2), col);
            continue;
        }
        {
            const Sprite *sp = sprite_of(k->kind, k->step >> 1);
            int uu = u, lift = 0, bob = 0;
            if (!sp)
                continue;
            if (k->kind == K_TITAN || k->kind == K_DRAGON || (k->traits & TR_GIANT)) uu = u * 2;
            if (k->kind == K_TITAN) uu = u * 3;
            if (FW_FLIES(k->kind)) lift = (4 + tri((int)frame * 16 + (int)k->id * 40) / 64) * u;
            if (k->kind == K_BOAT) bob = tri((int)frame * 20 + (int)k->id * 50) / 128;
            if (lift) disc(c, sx, sy + z / 2, 2 * uu, 0x000000, 90, 0);    /* a shadow under fliers */
            if (k->kind == K_VISITOR && (frame / 3) % 3 == 0)
                for (int yy = 0; yy < lift; yy++)
                    for (int xx = -yy / 3; xx <= yy / 3; xx++)
                        glow(c, sx + xx, sy - lift + yy + z / 2, 0x40ff80, 60);
            draw_sprite(c, sp, sx, sy + z / 2 - lift + bob, uu, !k->dir, k->kind, race, cloth, k->hurt > 3, tint, tint_t);
            if (k->flags & CF_PROPHET)
                disc(c, sx, sy + z / 2 - sp->h * uu / 2 - lift, 4 * uu + 2, 0xfff0a0, 70 + tri((int)frame * 12) / 4, 1);
            if (k->traits & TR_BLESSED)
                for (int xx = -2 * uu; xx <= 2 * uu; xx++)
                    glow(c, sx + xx, sy + z / 2 - sp->h * uu - 2 - lift, 0xffe060, 120 + tri((int)frame * 20) / 4);
            if (k->level >= 6 && race)
                fill(c, sx - uu, sy + z / 2 - sp->h * uu - 1 - lift, 2 * uu + 1, 1, 0xffd700);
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
            line(c, sx, sy, sx - 1, sy - 3, p->col, 180, 0);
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
        }
    }

    draw_villages(w, v, &c, ox, oy, frame);
    draw_creatures(w, v, &c, ox, oy, frame);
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
    if (kind && sprite_of(kind, 0)) {
        const Sprite *s = sprite_of(kind, 0);
        int k = kind, u = s->w > 8 ? 2 : 3;
        draw_sprite(&c, s, x + 12, y + 12 + s->h * u / 2, u, 0, k, FW_IS_PERSON(k) ? k : 0,
                    FW_IS_PERSON(k) ? kRaceCloth[k] : 0, 0, 0, 0);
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
