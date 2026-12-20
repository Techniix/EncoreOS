/*
 * Firmament: drawing the world and the powers toolbar into the program's
 * own pixels (32-bit 0x00RRGGBB), which main.c puts in the window with
 * EncoreDrawPixels. All the art is drawn here, by code: EncoreOS's own,
 * MIT (docs/design/firmament.md).
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "render.h"

#include <string.h>

static uint32_t rgb(int r, int g, int b)
{
    r = r < 0 ? 0 : r > 255 ? 255 : r;
    g = g < 0 ? 0 : g > 255 ? 255 : g;
    b = b < 0 ? 0 : b > 255 ? 255 : b;
    return (uint32_t)(r << 16 | g << 8 | b);
}

static uint32_t mix(uint32_t a, uint32_t b, int t)          /* t/256 of b */
{
    int r = (int)((a >> 16) & 255) * (256 - t) + (int)((b >> 16) & 255) * t;
    int g = (int)((a >> 8) & 255) * (256 - t) + (int)((b >> 8) & 255) * t;
    int bl = (int)(a & 255) * (256 - t) + (int)(b & 255) * t;
    return (uint32_t)((r >> 8) << 16 | (g >> 8) << 8 | (bl >> 8));
}

static const uint32_t kTerrain[T_COUNT] = {
    0x1c3f8c, 0x3a74c4, 0xe6d690, 0x5fae47, 0x2f7a32, 0x8a9a5a, 0x8a8178, 0xf2f4f8,
    0xe8521c, 0x5a5550, 0x4a4440, 0xc9a94a,
};

static const uint32_t kPeople[K_COUNT] = {
    0, 0xd23c32, 0x3caa50, 0xc8962a, 0x8246be, 0xf4f4f4, 0x6e6e78,
};

static uint32_t tile_colour(const FwWorld *w, int x, int y, uint32_t frame)
{
    const FwTile *t = &w->tiles[y * FW_W + x];
    uint32_t h = (uint32_t)fw_mix((uint64_t)x << 20 ^ (uint64_t)y ^ 0xabcdef);
    uint32_t c = kTerrain[t->terrain];
    int v = (int)(h & 15) - 8;
    switch (t->terrain) {
    case T_DEEP:
    case T_SHALLOW:
        /* depth, and a slow shimmer */
        c = mix(0x10306e, 0x4a8ad6, t->height * 256 / 90);
        if (((x * 3 + y * 5 + (int)(frame / 4)) & 31) == 0)
            c = mix(c, 0xffffff, 60);
        v = 0;
        break;
    case T_GRASS:
    case T_FOREST:
    case T_HILLS:
        v += (t->height - 120) / 6;
        break;
    case T_LAVA:
        c = mix(0xc8300a, 0xffb020, (int)((h + frame * 9) & 255));
        v = 0;
        break;
    }
    c = rgb((int)((c >> 16) & 255) + v * 3, (int)((c >> 8) & 255) + v * 3, (int)(c & 255) + v * 3);
    if (t->wet && t->terrain != T_DEEP && t->terrain != T_SHALLOW)
        c = mix(c, 0x3a5a90, t->wet / 4);
    if (t->fire) {
        static const uint32_t flame[4] = { 0xff3c00, 0xff8c00, 0xffd23c, 0xc81e00 };
        c = flame[(h + frame) & 3];
    }
    return c;
}

/* a house: a 5x5 picture scaled to the tile */
static const char *const kHouse[5] = {
    "..r..",
    ".rrr.",
    "rrrrr",
    ".wdw.",
    ".wdw.",
};

void fw_render_map(const FwWorld *w, const FwView *v, uint32_t *px, int stride, uint32_t frame)
{
    int z = v->zoom;
    for (int sy = 0; sy < v->h; sy++) {
        uint32_t *row = px + (size_t)(v->y + sy) * (size_t)stride + v->x;
        int ty = v->cam_y + sy / z;
        for (int sx = 0; sx < v->w; sx++) {
            int tx = v->cam_x + sx / z;
            uint32_t c;
            const FwTile *t;
            if (tx < 0 || ty < 0 || tx >= FW_W || ty >= FW_H) {
                row[sx] = 0x0c1e46;
                continue;
            }
            t = &w->tiles[ty * FW_W + tx];
            c = tile_colour(w, tx, ty, frame);
            if (t->house && !t->fire) {
                if (z >= 3) {
                    int ix = (sx % z) * 5 / z, iy = (sy % z) * 5 / z;
                    char k = kHouse[iy][ix];
                    if (k == 'r') c = 0xa8402c;
                    else if (k == 'w') c = 0xe8dcc0;
                    else if (k == 'd') c = 0x5a3a20;
                } else {
                    c = 0xb06a3a;
                }
            }
            if (v->kingdoms && t->village) {
                const FwVillage *vl = &w->vil[t->village - 1];
                if (vl->kingdom) {
                    const FwKingdom *k = &w->kin[vl->kingdom - 1];
                    uint32_t kc = (uint32_t)(k->r << 16 | k->g << 8 | k->b);
                    int edge = 0;
                    for (int d = 0; d < 4 && !edge; d++) {
                        int nx = tx + (d == 0) - (d == 1), ny = ty + (d == 2) - (d == 3);
                        if (nx >= 0 && ny >= 0 && nx < FW_W && ny < FW_H) {
                            int nv = w->tiles[ny * FW_W + nx].village;
                            if (!nv || w->vil[nv - 1].kingdom != vl->kingdom)
                                edge = 1;
                        }
                    }
                    c = mix(c, kc, edge ? 220 : 90);
                }
            }
            row[sx] = c;
        }
    }
    /* creatures, over the land */
    for (int i = 0; i < w->ncr; i++) {
        const FwCreature *c = &w->cr[i];
        int sx, sy;
        if (!c->kind)
            continue;
        sx = (c->x - v->cam_x) * z;
        sy = (c->y - v->cam_y) * z;
        if (sx < 0 || sy < 0 || sx + z > v->w || sy + z > v->h)
            continue;
        if (z < 3) {
            px[(size_t)(v->y + sy) * (size_t)stride + v->x + sx] = kPeople[c->kind];
            continue;
        }
        /* a figure: head and body, in the tile */
        for (int yy = 0; yy < z; yy++)
            for (int xx = 0; xx < z; xx++) {
                int ix = xx * 4 / z, iy = yy * 4 / z;
                uint32_t col;
                if (FW_IS_PERSON(c->kind)) {
                    if (iy == 0 && (ix == 1 || ix == 2)) col = c->kind == K_GRIM ? 0x8caa5a : 0xf0c8a0;
                    else if (iy >= 1 && iy <= 2 && ix >= 1 && ix <= 2) col = kPeople[c->kind];
                    else if (iy == 3 && (ix == 1 || ix == 2)) col = 0x3c2a1e;
                    else continue;
                } else {
                    /* four-legged: a body and a head */
                    if (iy >= 1 && iy <= 2 && ix <= 2) col = kPeople[c->kind];
                    else if (iy == 1 && ix == 3) col = c->kind == K_SHEEP ? 0x3c3c3c : 0x50505a;
                    else if (iy == 3 && (ix == 0 || ix == 2)) col = 0x2a2a2a;
                    else continue;
                }
                px[(size_t)(v->y + sy + yy) * (size_t)stride + v->x + sx + xx] = col;
            }
    }
}

/* ---------------------------------------------------------- the toolbar */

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
                   "..GgggggGgggG", ".GgggggggGggG", "....bb..GgggG", "....bb....b..", "....bb....b..",
                   "..gggggggggg", "............" },
    [P_WATER] = { ".....B......", ".....B......", "....BcB.....", "....BcB.....", "...BccBB....",
                  "...BcccB....", "..BccccBB...", "..BcwcccB...", "..BcwcccB...", "...BcccB....",
                  "....BBB.....", "............" },
    [P_LAVA] = { "............", "...kkkkk....", "..kSSSSSk...", ".kSSoSSSSk..", ".kSoyoSSSk..",
                 "kSSSoSSSSSk.", "kSSSSSSoSSk.", "korrrrrrrok.", "oyrryyrryro.", "rryyrrrryyrr",
                 "orrrrooorrro", "............" },
    [P_RAIN] = { "...llllll...", ".llwwwwwwll.", "lwwwwwwwwwwl", "lwwwwwwwwwwl", ".llllllllll.",
                 "............", "..B...B...B.", ".B...B...B..", "............", "...B...B...B",
                 "..B...B...B.", "............" },
    [P_FIRE] = { ".....r......", "....rr......", "....ror..r..", "...roor.rr..", "..rooorrrr..",
                 "..rooyorror.", ".roooyyooor.", ".rooyyyyoor.", ".rooywwyoor.", "..rooyyoor..",
                 "...rrrrrr...", "............" },
    [P_LIGHTNING] = { "......yyyy..", ".....yyyy...", "....yyyy....", "...yyyy.....", "..yyyyyyyy..",
                      "......yyy...", ".....yyy....", "....yyy.....", "...yy.......", "..yy........",
                      ".y..........", "............" },
    [P_METEOR] = { "y...........", ".yo.........", "..yoo.......", "...yoor.....", "....yoorr...",
                   ".....yokkk..", "......kSSSk.", ".....kSSoSSk", ".....kSoyoSk", ".....kSSoSSk",
                   "......kSSSk.", ".......kkk.." },
    [P_FOLK] = { "............", "....pppp....", "...pkppkp...", "...pppppp...", "....pppp....",
                 "..rrrrrrrr..", ".rrrrrrrrrr.", ".p.rrrrrr.p.", "...rrrrrr...", "...bb..bb...",
                 "...bb..bb...", "..kkk..kkk.." },
    [P_SYLVAN] = { "...g....g...", "...gpppppg..", "...pkppkp...", "...pppppp...", "....pppp....",
                   "..gggggggg..", ".gGggggggGg.", ".p.gggggg.p.", "...gggggg...", "...bb..bb...",
                   "...bb..bb...", "..kkk..kkk.." },
    [P_STOUT] = { "............", "............", "...pppppp...", "..ppkppkpp..", "..pppppppp..",
                  "..bbbbbbbb..", ".yyyyyyyyyy.", "pyyyyyyyyyyp", ".yyyyyyyyyy.", "..bbb..bbb..",
                  "..bbb..bbb..", ".kkkk..kkkk." },
    [P_GRIM] = { "..G......G..", "...GGGGGG...", "...GrGGrG...", "...GGGGGG...", "....GkkG....",
                 "..PPPPPPPP..", ".PPPPPPPPPP.", ".G.PPPPPP.G.", "...PPPPPP...", "...SS..SS...",
                 "...SS..SS...", "..kkk..kkk.." },
    [P_SHEEP] = { "............", "............", "...wwwwww...", "..wwwwwwwwkk", ".wwwwwwwwwkk",
                  ".wwwwwwwwwk.", ".wwwwwwwww..", "..wwwwwwww..", "...k.k.k.k..", "...k.k.k.k..",
                  "............", "............" },
    [P_WOLF] = { "............", ".........S.S", "........SSSS", "........SSkS", ".SSSSSSSSSSS",
                 "SSSSSSSSSS..", "S.SSSSSSSS..", "..SSSSSSSS..", "..S.S..S.S..", "..S.S..S.S..",
                 "..k.k..k.k..", "............" },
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
    default: return 0;
    }
}

/* Platinum: a button 1 px black outline, white and grey bevel */
static void button(uint32_t *px, int stride, int x, int y, int w, int h, int down)
{
    for (int yy = 0; yy < h; yy++)
        for (int xx = 0; xx < w; xx++) {
            uint32_t c;
            if (xx == 0 || yy == 0 || xx == w - 1 || yy == h - 1)
                c = 0x000000;
            else if (down)
                c = (xx == 1 || yy == 1) ? 0x666666 : (xx == w - 2 || yy == h - 2) ? 0xbbbbbb : 0x999999;
            else
                c = (xx == 1 || yy == 1) ? 0xffffff : (xx == w - 2 || yy == h - 2) ? 0x888888 : 0xdddddd;
            px[(size_t)(y + yy) * (size_t)stride + x + xx] = c;
        }
}

void fw_render_toolbar(uint32_t *px, int stride, int height, int power, int brush)
{
    /* the Platinum window background */
    for (int y = 0; y < height; y++)
        for (int x = 0; x < FW_TOOLBAR_W; x++)
            px[(size_t)y * (size_t)stride + x] = x == FW_TOOLBAR_W - 1 ? 0x888888 : 0xdddddd;
    for (int p = 0; p < P_COUNT; p++) {
        int bx, by, down = p == power;
        fw_toolbar_button(p, &bx, &by);
        button(px, stride, bx, by, FW_BUTTON, FW_BUTTON, down);
        for (int y = 0; y < 24; y++)
            for (int x = 0; x < 24; x++) {
                const char *row = kIcons[p][y / 2];
                uint32_t c = (size_t)(x / 2) < strlen(row) ? icon_colour(row[x / 2]) : 0;
                if (c)
                    px[(size_t)(by + 4 + y + down) * (size_t)stride + bx + 4 + x + down] = c;
            }
    }
    /* brush sizes: four squares of growing size */
    for (int b = 0; b < 4; b++) {
        int bx, by, s = 3 + b * 3;
        fw_brush_button(b, &bx, &by);
        if (by + FW_BRUSH > height)
            break;
        button(px, stride, bx, by, FW_BRUSH, FW_BRUSH, b == brush);
        for (int y = 0; y < s; y++)
            for (int x = 0; x < s; x++)
                px[(size_t)(by + (FW_BRUSH - s) / 2 + y) * (size_t)stride + bx + (FW_BRUSH - s) / 2 + x] = 0x202020;
    }
}

void fw_toolbar_button(int power, int *x, int *y)
{
    *x = 4 + (power % 2) * (FW_BUTTON + 2);
    *y = 4 + (power / 2) * (FW_BUTTON + 2);
}

void fw_brush_button(int brush, int *x, int *y)
{
    *x = 4 + (brush % 2) * (FW_BUTTON + 2) + (FW_BUTTON - FW_BRUSH) / 2;
    *y = 4 + (P_COUNT / 2) * (FW_BUTTON + 2) + 6 + (brush / 2) * (FW_BRUSH + 2);
}

int fw_toolbar_hit(int x, int y, int *power, int *brush)
{
    for (int p = 0; p < P_COUNT; p++) {
        int bx, by;
        fw_toolbar_button(p, &bx, &by);
        if (x >= bx && y >= by && x < bx + FW_BUTTON && y < by + FW_BUTTON) {
            *power = p;
            return 1;
        }
    }
    for (int b = 0; b < 4; b++) {
        int bx, by;
        fw_brush_button(b, &bx, &by);
        if (x >= bx && y >= by && x < bx + FW_BRUSH && y < by + FW_BRUSH) {
            *brush = b;
            return 2;
        }
    }
    return 0;
}
